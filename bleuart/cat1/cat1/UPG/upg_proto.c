/**
 * @file upg_proto.c
 * @brief 升级协议状态机（GY/T 407-2024 E.1.1 命令集，E.3 下载流程）
 *
 * P1：双向认证、读取 rel0/usr1/usr2、升级标志、写指令配置。
 * P2：键值写入链路（0x12 启动写 / 0x14 下行数据 / 0x18 回执 / FA 14 00 00 接收完毕 /
 *     0x13 终止 + CRC16 双向比对），数据经 upg_store 落 A/B 覆盖层。
 *
 * 约定：GATT 回调里只解析参数与置标志，**耗时的 Flash 操作（0x12 擦扇区/压实、
 * 0x13 提交）都在任务上下文**（upg_proto_poll → poll_write）。唯一例外是 0x14
 * 下行数据包：**收到当次就落盘并回 0x18**（见 store_downlink_pkt）——安卓 APP 会在
 * 一个 BLE 事件批里连发多包、不等回执，若等任务轮询才推进包序，同批第 2 包起全被判
 * 包序错（2026-12-17 实测）。
 * 全部状态放在借来的会话工作区（upg_ws_t.st），不占静态 RAM。
 */
#include "upg_proto.h"
#include "upg_session.h"
#include "upg_auth.h"
#include "upg_meta.h"
#include "upg_store.h"
#include "ble_key_file.h"   /* 联调期 blestb 映射打印（BLEDL_DEBUG_LOG） */
#include "ble_upg_svc.h"
#include "ble_gap.h"
#include "gmem.h"
#include "co_printf.h"
#include "flash_layout.h"   /* CTRL_TARGET_* — 控制目标取值定义 */
#include <string.h>

/* task_keyscan.c 提供：控制目标保存后立即生效。
 * 此处单独声明而不 include task_keyscan.h，避免把 ir_learn 类型依赖带进协议层
 * （主机测试只编译 upg_proto.c 时也会因缺 ir_learn.h 而失败）。 */
void task_keyscan_set_ctrl_target(uint8_t target);

/* task_keyscan.c 提供：下载失败后用红灯闪出错误码（客户现场无串口时的唯一反馈）。 */
void task_keyscan_show_upg_error(uint8_t code);

/* task_keyscan.c 提供：本次上电刚提交完 irtv，临时让按键走电视红外（重启即回默认机顶盒）。 */
void task_keyscan_note_irtv_download(void);

/* 最近一次写失败的码；0 = 无。新一轮写入开始时清零。 */
static uint8_t s_err_code;

#define UPG_CMD_HOST     0xF9u
#define UPG_CMD_RC       0xFAu

#define UPG_OP_READ_START   0x11u
#define UPG_OP_WRITE_START  0x12u
#define UPG_OP_ABORT_IO     0x13u
#define UPG_OP_WRITE_DATA   0x14u
#define UPG_OP_GET_FLAG     0x15u
#define UPG_OP_SET_FLAG     0x16u
#define UPG_OP_DOWN_ACK     0x18u
#define UPG_OP_AUTH_HOST    0x20u
#define UPG_OP_AUTH_RC      0x21u
#define UPG_OP_WRITE_CFG    0x22u

/* wr_abort 复用为写流程收尾状态（工作区有编译期 size 断言，不新增字段） */
#define UPG_WR_ABORT_COMMIT 1u   /**< 已收到带 CRC 的终止请求，待提交或回滚 */
#define UPG_WR_ABORT_CLOSE  2u   /**< 本轮读写流程已结束，待关闭会话 */

#define UPG_RES_OK          0x00u
#define UPG_RES_BUSY        0xF0u
#define UPG_RES_NO_DATA     0xF2u

/**
 * 联调期抓包开关：把收到的每一帧按十六进制打到串口。
 * 用途：用「通用遥控」APP 走真实下载流程时，截取真实的 irtv/irstb 文件内容，
 *       同时看清 APP 的完整交互（是否认证、0x22 配置、终止方向等）。
 * **量产必须改回 0**（与其它调试开关一起登记在 docs/暂时改动文档.md）。
 * 注意：打开后每帧多花几毫秒串口时间，若 APP 等回执超时可能拖慢下载。
 */
#include "log_level.h"
#ifndef UPG_DEBUG_DUMP
/* 每收一包 0x14 就在 GATT 写回调里打 ~364 字符（115200 下约 32ms），
 * 会跨过多个 10ms 连接事件，实测是回执丢失的放大器。
 * 降到 LOG_ON(3)：默认 LOG_VERBOSE=2 即关闭，需要抓包时再把 LOG_VERBOSE 提到 3。 */
#define UPG_DEBUG_DUMP  LOG_ON(3)
#endif

/**
 * 1=每收一帧打一行 `[UPG ] rx op=0x.. len=..`（约 28 字符）。
 * 一包一行，完整键值下载约 146 行、累计约 0.5 秒串口时间（115200 逐字符忙等）。
 * 0=关闭；联调核对 APP 交互顺序时临时改 1。
 * 与 UPG_DEBUG_DUMP 独立：后者打整帧 hex，开销大得多。
 * 2026-12-15 临时 =1：安卓 APP 订阅后只发了一帧（没有 read/write），需要看它的 op。
 */
#ifndef UPG_PKT_LOG
#define UPG_PKT_LOG  1u
#endif

#if UPG_DEBUG_DUMP
/** @brief 十六进制打印；每行 32 字节，行首是帧内偏移 */
static void upg_dump(const uint8_t *p, uint16_t n)
{
    uint16_t off = 0u;

    while (off < n) {
        uint16_t line = (uint16_t)((((uint16_t)(n - off)) > 32u) ? 32u : (uint16_t)(n - off));
        uint16_t i;

        co_printf("[UPG ] %04X:", (unsigned)off);
        for (i = 0u; i < line; ++i) {
            co_printf(" %02X", (unsigned)p[off + i]);
        }
        co_printf("\r\n");
        off = (uint16_t)(off + line);
    }
}
#endif

void upg_proto_init(void)
{
    /* 会话态在进入会话时清零，这里无需额外初始化 */
    s_err_code = UPG_ERR_NONE;
}

/**
 * @brief  记录失败码并交给按键模块闪灯
 * @note   只保留第一个错误：包序错会连带引发 CRC 不符，根因是包序。
 *         会话尚未结束时先挂起，等 upg_session_end() 后由 task_keyscan 启动闪灯。
 */
static void upg_note_error(uint8_t code)
{
    if (code == 0u || s_err_code != 0u) {
        return;
    }
    s_err_code = code;
    co_printf("[UPG ] error code %u (LED will blink)\r\n", (unsigned)code);
    task_keyscan_show_upg_error(code);
}

/** @brief 取会话态；未在会话中返回 NULL */
static upg_state_t *proto_st(void)
{
    upg_ws_t *ws = upg_ws();

    return (ws != NULL) ? &ws->st : NULL;
}

/** @brief 每次读写的有效包长只允许 16/32/64/128（表 E.2 / E.4） */static uint8_t pack_valid(uint8_t pack)
{
    return (pack == 16u || pack == 32u || pack == 64u || pack == 128u) ? 1u : 0u;
}

/** @brief 判断 8 字节数据类型字段是否等于给定 ASCII 串（不足补 0） */
static uint8_t type_is(const uint8_t *f, const char *s)
{
    uint8_t n = (uint8_t)strlen(s);
    uint8_t i;

    if (memcmp(f, s, n) != 0) {
        return 0u;
    }
    for (i = n; i < 8u; ++i) {
        if (f[i] != 0u) {
            return 0u;
        }
    }
    return 1u;
}

/** @brief 组一帧命令字 0xFA 的短响应：FA op result */
static void send_result(uint8_t op, uint8_t result)
{
    uint8_t buf[3];

    buf[0] = UPG_CMD_RC;
    buf[1] = op;
    buf[2] = result;
    (void)ble_upg_notify(buf, 3u);
}

/** @brief 是否允许在未认证状态下执行该操作 */
static uint8_t auth_allows(uint8_t op)
{
#if UPG_REQUIRE_AUTH
    if (upg_auth_is_done()) {
        return 1u;
    }
    (void)op;
    return 0u;
#else
    (void)op;
    return 1u;
#endif
}

void upg_proto_on_link_ready(void)
{
    upg_ws_t *ws;
    uint8_t fresh = (upg_session_busy() != 0u) ? 0u : 1u;

    /* 回调里只借工作区并置标志；发通知与停广播都留到任务上下文 */
    if (!upg_session_begin()) {
        co_printf("[UPG ] link ready but session denied\r\n");
        return;
    }
    ws = upg_ws();
    if (ws == NULL) {
        return;
    }
    /* 手机可能对同一个 CCCD 连写两次（实测首次配对后出现两次 send start），
     * 第二次再清 reading 会把进行中的分包读腰斩，APP 只收到半份后放弃。
     * 因此只有"全新会话"才复位读状态与认证待发标志。 */
    if (fresh != 0u) {
        ws->st.reading = 0u;
        /* APP 靠这条 FA 20 挑战帧判断 UPG 服务是否就绪（没收到它连 usr1 都不读，
         * APP 侧显示版本/电视/机顶盒信息"无"），**但只容忍一次**：重复订阅时若
         * 每次都发一个新随机数，APP 会判定异常并反复重订阅，最终降级只读 usr1 就退出
         * （下载卡 0%，2026-11-28 实测，见实现方案 9.14）。
         * 因此本会话发过一次（状态离开 IDLE）就不再发；发失败由 start_auth()
         * 把状态复位回 IDLE，下一个订阅事件自然重试。 */
        ws->st.auth_pending = (upg_auth_state() == UPG_AUTH_IDLE) ? 1u : 0u;
    }
}

/** @brief 在任务上下文发起双向认证第一步 */
static void start_auth(void)
{
    upg_ws_t *ws = upg_ws();
    uint16_t n;

    if (ws == NULL) {
        return;
    }
    upg_auth_reset();
    n = upg_auth_start(ws->io, UPG_IO_MAX);
    if (n != 0u) {
        if (ble_upg_notify(ws->io, n)) {
            ws->st.auth_retry = 0u;      /* 尚未收到任何帧：允许 3 秒后原样重发一次 */
            upg_session_touch();
            co_printf("[UPG ] auth start sent (%u)\r\n", (unsigned)n);
        } else {
            /* 没发出去（CCCD 尚未生效 / ATT 无空闲缓冲 / Write Response 未发出，
             * 手机在 onDescriptorWrite 之前会丢弃通知）。复位回 IDLE，让下一次
             * 订阅事件重发，否则 APP 永远等不到就绪信号。 */
            upg_auth_reset();
            co_printf("[UPG ] auth start NOTIFY FAILED (%u)\r\n", (unsigned)n);
        }
    }
}

/**
 * @brief  认证挑战帧重发兜底（见 UPG_AUTH_RETRY_MS 注释）
 * @note   只重发同一帧（io 里原样 52 字节，rand 与 hash1 都不变），只重发一次；
 *         期间收到任何帧都会把 auth_retry 置 1（此时 io 已被那一帧覆盖）。
 */
static void poll_auth_retry(void)
{
    upg_ws_t *ws = upg_ws();

    if (ws == NULL || ws->st.auth_retry != 0u) {
        return;
    }
    if (ws->st.auth_state != (uint8_t)UPG_AUTH_WAIT_HOST_HASH) {
        return;
    }
    if ((uint32_t)(app_now_ms() - ws->st.last_ms) < UPG_AUTH_RETRY_MS) {
        return;
    }
    ws->st.auth_retry = 1u;
    if (ble_upg_notify(ws->io, UPG_AUTH_CHALLENGE_LEN)) {
        upg_session_touch();
        co_printf("[UPG ] auth start resent (%u)\r\n", (unsigned)UPG_AUTH_CHALLENGE_LEN);
    }
}

/**
 * @brief  处理启动读请求：F9 11 pack_len type[8]
 * @note   先回 FA 11（地址 + 总长），随后由 poll 分包以 FA 14 发送
 */
static void on_read_start(const uint8_t *f, uint16_t len)
{
    upg_ws_t *ws = upg_ws();
    uint8_t resp[11];
    uint8_t pack;
    uint16_t total = 0u;
    uint16_t mtu_payload;

    if (ws == NULL || len < 11u) {
        send_result(UPG_OP_READ_START, UPG_RES_NO_DATA);
        return;
    }
    pack = f[2];
    if (pack_valid(pack) == 0u) {
        send_result(UPG_OP_READ_START, UPG_RES_NO_DATA);
        return;
    }
    /* 通知负载上限为 MTU-3，帧头 4 字节 */
    mtu_payload = (uint16_t)(ble_gap_get_mtu() - 3u);
    if ((uint16_t)pack + 4u > mtu_payload || (uint16_t)pack + 4u > UPG_IO_MAX) {
        send_result(UPG_OP_READ_START, UPG_RES_NO_DATA);
        return;
    }

    if (type_is(f + 3, UPG_TYPE_REL0)) {
        total = upg_meta_build_rel0(ws->scratch, UPG_SCRATCH_MAX);
    } else if (type_is(f + 3, UPG_TYPE_USR1)) {
        /* 下载过版本信息就以覆盖层里的为准（E.3.3：回读要反映最新版本），
         * 但 fw: 是设备固件版本，必须始终等于编译期版本号，不能被 APP 写入的
         * 旧值覆盖——否则固件升级后 APP 里看到的版本号永远不变。 */
        total = upg_store_load(UPG_ST_USR1, ws->scratch, UPG_SCRATCH_MAX);
        if (total == 0u) {
            total = upg_meta_build_usr1(ws->scratch, UPG_SCRATCH_MAX);
        } else {
            total = upg_meta_usr1_sync_fw(ws->scratch, total, UPG_SCRATCH_MAX);
        }
    } else if (type_is(f + 3, UPG_TYPE_USR2)) {
        (void)upg_meta_idcode(ws->scratch);
        total = (uint16_t)UPG_IDCODE_LEN;
    } else {
        /* irtv/irstb/blestb/fw01 属于写入类型或本期不做，读取返回无数据 */
        send_result(UPG_OP_READ_START, UPG_RES_NO_DATA);
        return;
    }

    if (total == 0u) {
        send_result(UPG_OP_READ_START, UPG_RES_NO_DATA);
        return;
    }

    resp[0] = UPG_CMD_RC;
    resp[1] = UPG_OP_READ_START;
    resp[2] = UPG_RES_OK;
    resp[3] = 0u; resp[4] = 0u; resp[5] = 0u; resp[6] = 0u;   /* 数据地址 */
    resp[7] = (uint8_t)(total >> 24);
    resp[8] = (uint8_t)(total >> 16);
    resp[9] = (uint8_t)(total >> 8);
    resp[10] = (uint8_t)total;

    ws->st.pack_len = pack;
    ws->st.rd_len = total;
    ws->st.rd_off = 0u;
    ws->st.seq = 0u;
    ws->st.reading = 1u;

    (void)ble_upg_notify(resp, sizeof(resp));
    co_printf("[UPG ] read ready, total=%u pack=%u\r\n", (unsigned)total, (unsigned)pack);
}

/** @brief 分包发送读结果；发完补一帧终止数据传输（FA 14 00 00）
 *  @note  发送失败时不推进偏移，下一轮重试，避免丢包。 */
static void poll_read(void)
{
    upg_ws_t *ws = upg_ws();
    uint16_t chunk;
    uint16_t i;
    uint8_t *out;

    if (ws == NULL || ws->st.reading == 0u) {
        return;
    }
    /* 组包复用 io 缓冲（此刻收包已处理完） */
    out = ws->io;

    if (ws->st.rd_off < ws->st.rd_len) {
        chunk = (uint16_t)(ws->st.rd_len - ws->st.rd_off);
        if (chunk > ws->st.pack_len) {
            chunk = ws->st.pack_len;
        }
        out[0] = UPG_CMD_RC;
        out[1] = UPG_OP_WRITE_DATA;
        out[2] = ws->st.seq;
        out[3] = (uint8_t)chunk;
        for (i = 0u; i < chunk; ++i) {
            out[4u + i] = ws->scratch[ws->st.rd_off + i];
        }
        if (!ble_upg_notify(out, (uint16_t)(chunk + 4u))) {
            return;   /* 未订阅或协议栈忙：本轮不发，也不推进 */
        }
        ws->st.seq++;
        ws->st.rd_off = (uint16_t)(ws->st.rd_off + chunk);
        return;
    }

    out[0] = UPG_CMD_RC;
    out[1] = UPG_OP_WRITE_DATA;
    out[2] = 0u;
    out[3] = 0u;
    if (!ble_upg_notify(out, 4u)) {
        return;
    }
    ws->st.reading = 0u;
    co_printf("[UPG ] read done\r\n");
}

static void on_flag_get(void)
{
    uint8_t buf[7];
    uint32_t flag = upg_flag_load();

    buf[0] = UPG_CMD_RC;
    buf[1] = UPG_OP_GET_FLAG;
    buf[2] = UPG_RES_OK;
    buf[3] = (uint8_t)(flag >> 24);
    buf[4] = (uint8_t)(flag >> 16);
    buf[5] = (uint8_t)(flag >> 8);
    buf[6] = (uint8_t)flag;
    (void)ble_upg_notify(buf, sizeof(buf));
}

/** @brief 设置升级标志：只记录，落盘与应答在任务上下文（擦扇区不能进回调） */
static void on_flag_set(const uint8_t *f, uint16_t len)
{
    upg_state_t *s = proto_st();

    if (s == NULL) {
        return;
    }
    if (len < 6u) {
        send_result(UPG_OP_SET_FLAG, UPG_RES_NO_DATA);
        return;
    }
    s->flag = ((uint32_t)f[2] << 24) | ((uint32_t)f[3] << 16)
            | ((uint32_t)f[4] << 8) | (uint32_t)f[5];
    s->flag_pending = 1u;
}

static void on_write_cfg(const uint8_t *f, uint16_t len)
{
    upg_state_t *s = proto_st();
    uint8_t cmd;
    uint8_t n;

    if (s == NULL) {
        return;
    }
    if (len < 4u) {
        send_result(UPG_OP_WRITE_CFG, UPG_RES_NO_DATA);
        return;
    }
    cmd = f[2];
    n = f[3];
    if ((uint16_t)(4u + n) > len) {
        send_result(UPG_OP_WRITE_CFG, UPG_RES_NO_DATA);
        return;
    }
    if (cmd == 0x01u && n >= 1u) {
        /* 控制目标（表 E.14）：只置标志，擦扇区与回执在任务上下文完成，
         * 与 flag_pending 同一套做法（GATT 回调里擦扇区会打乱连接间隔）。 */
        if (f[4] < CTRL_TARGET_TV_STB || f[4] > CTRL_TARGET_TV_ONLY) {
            send_result(UPG_OP_WRITE_CFG, UPG_RES_NO_DATA);
            return;
        }
        s->cfg_target = f[4];
        s->cfg_has = 1u;
        co_printf("[UPG ] cfg target=%u pending\r\n", (unsigned)s->cfg_target);
        return;
    } else if (cmd == 0x02u) {
        co_printf("[UPG ] cfg live-key seq, n=%u (apply in P5)\r\n", (unsigned)n);
    } else {
        send_result(UPG_OP_WRITE_CFG, UPG_RES_NO_DATA);
        return;
    }
    send_result(UPG_OP_WRITE_CFG, UPG_RES_OK);
}

/** @brief 落盘一包已通过校验的下行数据并回执（写 Flash → 累计 CRC2 → 0x18 → 收满发 FA 14）
 *  @note  **必须在收到 0x14 当次做完，不能等任务轮询**：安卓 APP 会在一个 BLE 事件批里
 *         连发多包 0x14（不等 0x18），旧实现要等下一轮 upg_proto_poll 才推进 wr_expect，
 *         同批第 2 包起全部被判成「包序错」（错误码 5），后面每一包都对不上 → 终止时
 *         CRC2 ≠ CRC1 → APP 报「写入失败」（2026-12-17 安卓实测，复现客户 92% 卡死）。
 *         单包只写 64 B：Qflash_Write + 回读约 1~2 ms（GLOBAL_INT_DISABLE 只在 Qflash
 *         调用内部），与同路径的日志打印同量级；擦扇区/压实（0x12）与提交（0x13）仍留在
 *         任务上下文 poll_write。
 *         返回后包数据已写入 Flash，调用方（ws->io）可被下一帧覆盖。 */
static void store_downlink_pkt(upg_state_t *s, const uint8_t *f)
{
    uint8_t seq = f[2];
    uint8_t n = f[3];
    uint8_t ack[4];

    if (!upg_store_write(&s->wo, f + 4u, n)) {
        co_printf("[UPG ] store write fail\r\n");
        upg_note_error(UPG_ERR_STORE_WRITE);
        upg_store_abort(&s->wo);
        s->writing = 0u;
        return;
    }
    s->wr_crc = upg_crc16(f + 4u, n, s->wr_crc);
    s->wr_expect++;

    ack[0] = UPG_CMD_RC;
    ack[1] = UPG_OP_DOWN_ACK;
    ack[2] = seq;
    ack[3] = n;
    (void)ble_upg_notify(ack, sizeof(ack));

    if (s->wo.written >= s->wr_len) {
        /* 数据传输完毕：由遥控器主动通知（E.3.4 g），等主机发 0x13 */
        uint8_t done[4];

        done[0] = UPG_CMD_RC;
        done[1] = UPG_OP_WRITE_DATA;
        done[2] = 0u;
        done[3] = 0u;
        (void)ble_upg_notify(done, sizeof(done));
        co_printf("[UPG ] rx %u bytes done, wait abort\r\n", (unsigned)s->wo.written);
    }
}

/** @brief 下行数据响应：FA 18 seq len（校验通过即刻落盘并回执，见 store_downlink_pkt） */
static void on_downlink_data(const uint8_t *f, uint16_t len)
{
    upg_state_t *s = proto_st();
    uint8_t ack[4];

    if (s == NULL || len < 4u) {
        return;
    }
    ack[0] = UPG_CMD_RC;
    ack[1] = UPG_OP_DOWN_ACK;
    ack[2] = f[2];
    ack[3] = f[3];

    if (s->writing == 0u) {
        /* 无写会话（例如读会话中收到数据包）：按规范回执，避免主机空等 */
        (void)ble_upg_notify(ack, sizeof(ack));
        return;
    }
    /* 主机重传上一包：上一包已落盘，只补发回执，不再重复写入。
     * 触发场景是上一次 0x18 回执丢失（ATT 无空闲缓冲 / 空口丢包），主机超时重发。
     * 若不认这一包，主机永远等不到回执 → 卡死 → 最后 CRC 不符报「写入失败」。 */
    if (s->wr_expect != 0u && f[2] == (uint8_t)(s->wr_expect - 1u) && f[3] != 0u) {
        co_printf("[UPG ] dup pkt seq=%u, re-ack\r\n", (unsigned)f[2]);
        (void)ble_upg_notify(ack, sizeof(ack));
        return;
    }
    /* 包序/长度/越界校验：不通过只记包序错（同步回不了 0x18），等主机最后 0x13 收尾 */
    if (f[2] != s->wr_expect || f[3] == 0u || len < (uint16_t)(4u + (uint16_t)f[3])
        || ((uint32_t)s->wo.written + (uint16_t)f[3]) > (uint32_t)s->wr_len) {
        co_printf("[UPG ] bad data pkt seq=%u exp=%u len=%u/%u\r\n",
                  (unsigned)f[2], (unsigned)s->wr_expect,
                  (unsigned)f[3], (unsigned)s->wr_len);
        upg_note_error(UPG_ERR_PKT_SEQ);
        return;
    }
    store_downlink_pkt(s, f);
}

/** @brief 启动写：只校验参数并记录，擦扇区/压实留到任务上下文
 *  @note  凡回 F2（UPG_RES_NO_DATA）的分支都置 UPG_WR_ABORT_CLOSE。主机收到
 *         拒绝后常直接中止、不再发 0x13，会话若一直挂着会把红外发码全挡住。
 */
static void on_write_start(const uint8_t *f, uint16_t len)
{
    upg_state_t *s = proto_st();
    upg_store_type_t t;
    uint32_t dlen;

    if (s == NULL) {
        return;
    }
    if (len < 19u || pack_valid(f[2]) == 0u) {
        send_result(UPG_OP_WRITE_START, UPG_RES_NO_DATA);
        s->wr_abort = UPG_WR_ABORT_CLOSE;
        return;
    }
    if (s->writing != 0u || s->reading != 0u || s->wr_start != 0u) {
        send_result(UPG_OP_WRITE_START, UPG_RES_BUSY);
        return;
    }
    t = upg_store_type_of(f + 3);
    if (!upg_store_type_writable(t)) {
        /* 未知类型（bletv 已放开，这里只剩真正的未知标签） */
        co_printf("[UPG ] write start rejected: %.8s not supported\r\n", (const char *)(f + 3));
        send_result(UPG_OP_WRITE_START, UPG_RES_NO_DATA);
        s->wr_abort = UPG_WR_ABORT_CLOSE;
        return;
    }
    dlen = ((uint32_t)f[15] << 24) | ((uint32_t)f[16] << 16)
         | ((uint32_t)f[17] << 8) | (uint32_t)f[18];
    if (dlen == 0u || dlen > UPG_STORE_DATA_MAX) {
        send_result(UPG_OP_WRITE_START, UPG_RES_NO_DATA);
        s->wr_abort = UPG_WR_ABORT_CLOSE;
        return;
    }
    s->pack_len = f[2];
    s->wr_type = (uint8_t)t;
    /* 新一轮写入开始：清掉上一轮的失败码，避免旧错误影响本轮闪灯 */
    s_err_code = UPG_ERR_NONE;
    task_keyscan_show_upg_error(UPG_ERR_NONE);
    s->wr_len = (uint16_t)dlen;
    s->wr_crc = 0u;
    memset(&s->wo, 0, sizeof(s->wo));
    s->wr_expect = 0u;
    s->wr_abort = 0u;   /* 新一轮写开始，清掉上一轮遗留的待关闭标志 */
    s->wr_start = 1u;
}

/** @brief 终止读写：读流程立即应答；写流程只记录 CRC1，提交在任务上下文 */
static void on_abort_io(const uint8_t *f, uint16_t len)
{
    upg_state_t *s = proto_st();
    uint8_t resp[5];

    if (s == NULL) {
        return;
    }
    if (s->writing == 0u) {
        /* 没有进行中的写：这条 0x13 即本轮读写的收尾。
         * 若此刻也没有在读，说明整个流程已结束（规范 E.3.4 i、E.3.5 g 均以
         * 终止读写为流程终点），置待关闭标志交任务上下文处理，
         * 避免会话一直占着资源直到空闲超时，导致按键与红外全部失效。 */
        if (s->reading == 0u) {
            s->wr_abort = UPG_WR_ABORT_CLOSE;
        }
        s->reading = 0u;
        resp[0] = UPG_CMD_RC;
        resp[1] = UPG_OP_ABORT_IO;
        resp[2] = UPG_RES_OK;
        resp[3] = 0u;
        resp[4] = 0u;
        (void)ble_upg_notify(resp, sizeof(resp));
        return;
    }
    if (len < 4u) {
        send_result(UPG_OP_ABORT_IO, UPG_RES_NO_DATA);
        return;
    }
    s->wr_crc1 = (uint16_t)(((uint16_t)f[2] << 8) | (uint16_t)f[3]);
    s->wr_abort = UPG_WR_ABORT_COMMIT;
}

void upg_proto_on_frame(const uint8_t *data, uint16_t len)
{
    upg_ws_t *ws;
    uint8_t op;
    uint16_t out_len;

    if (data == NULL || len < 2u) {
        return;
    }
    if (data[0] != UPG_CMD_HOST) {
        return;   /* 只接受主机命令字 0xF9 */
    }
    if (!upg_session_busy() && !upg_session_begin()) {
        return;
    }
    upg_session_touch();
    ws = upg_ws();
    if (ws == NULL) {
        return;
    }
    /* 收到任何帧后 io 已被这一帧覆盖，不能再拿它重发认证挑战 */
    ws->st.auth_retry = 1u;

    op = data[1];
    if (UPG_PKT_LOG != 0u) {
        co_printf("[UPG ] rx op=0x%02X len=%u\r\n", (unsigned)op, (unsigned)len);
    }
#if UPG_DEBUG_DUMP
    upg_dump(data, len);
#endif

    if (op != UPG_OP_AUTH_HOST && op != UPG_OP_AUTH_RC && !auth_allows(op)) {
        send_result(op, UPG_RES_NO_DATA);
        return;
    }

    switch (op) {
    case UPG_OP_READ_START:
        on_read_start(data, len);
        break;
    case UPG_OP_WRITE_START:
        on_write_start(data, len);
        break;
    case UPG_OP_ABORT_IO:
        on_abort_io(data, len);
        break;
    case UPG_OP_WRITE_DATA:
        on_downlink_data(data, len);
        break;
    case UPG_OP_GET_FLAG:
        on_flag_get();
        break;
    case UPG_OP_SET_FLAG:
        on_flag_set(data, len);
        break;
    case UPG_OP_AUTH_HOST:
        if (len < 18u) {
            co_printf("[UPG ] auth host hash ignored: len=%u\r\n", (unsigned)len);
            break;
        }
        out_len = upg_auth_on_host_hash(data + 2, (uint16_t)(len - 2u), ws->io, UPG_IO_MAX);
        if (out_len != 0u) {
            /* 规范 E.1.2：遥控器→主机 FA 20 01(通过)/02(失败)。原实现静默，
             * 安卓 APP 认证失败后直接停住、日志里看不出原因，这里补一行。 */
            co_printf("[UPG ] auth host hash %s (len=%u status=0x%02X)\r\n",
                      (upg_auth_state() == UPG_AUTH_WAIT_RC_REQ) ? "OK" : "FAIL",
                      (unsigned)len, (unsigned)ws->io[2]);
            (void)ble_upg_notify(ws->io, out_len);
        }
        break;
    case UPG_OP_AUTH_RC:
        out_len = upg_auth_on_rc_request(data, len, ws->io, UPG_IO_MAX);
        if (out_len != 0u) {
            co_printf("[UPG ] auth rc challenge answered (len=%u)\r\n", (unsigned)len);
            (void)ble_upg_notify(ws->io, out_len);
        } else if (upg_auth_is_done()) {
            co_printf("[UPG ] auth done\r\n");
        } else {
            co_printf("[UPG ] auth rc rejected (len=%u state=%u)\r\n",
                      (unsigned)len, (unsigned)upg_auth_state());
        }
        break;
    case UPG_OP_WRITE_CFG:
        on_write_cfg(data, len);
        break;
    default:
        co_printf("[UPG ] unsupported op 0x%02X\r\n", (unsigned)op);
        break;
    }
}

/**
 * @brief 任务上下文推进写入：擦扇区/压实 → 回 FA 12；提交或回滚
 * @note  擦扇区、压实、提交这些几十毫秒的 Flash 操作只能在任务上下文做（放 GATT
 *        回调里会打乱连接间隔）；单包 64 B 的 0x14 落盘是唯一例外，见
 *        store_downlink_pkt()。
 */
static void poll_write(void)
{
    upg_state_t *s = proto_st();
    upg_ws_t *ws = upg_ws();
    uint8_t out[11];

    if (s == NULL || ws == NULL) {
        return;
    }

    /* 0) 升级标志落盘（表 E.14）：擦扇区只能在任务上下文 */
    if (s->flag_pending != 0u) {
        s->flag_pending = 0u;
        send_result(UPG_OP_SET_FLAG,
                    upg_flag_save(s->flag) ? UPG_RES_OK : UPG_RES_NO_DATA);
        return;
    }

    /* 0b) 控制目标落盘（表 E.14 写指令配置 0x22/指令码 0x01）：
     *     落盘成功后立即生效，无需重新连接或重启。 */
    if (s->cfg_has != 0u) {
        uint8_t target = s->cfg_target;
        bool idle = (s->writing == 0u && s->wr_start == 0u &&
                     s->wr_abort == 0u && s->reading == 0u);

        s->cfg_has = 0u;
        if (upg_ctrl_target_save(target)) {
            task_keyscan_set_ctrl_target(target);
            send_result(UPG_OP_WRITE_CFG, UPG_RES_OK);
        } else {
            send_result(UPG_OP_WRITE_CFG, UPG_RES_NO_DATA);
        }
        /* 0x22 控制目标通常是独立管理命令：APP 回完 FA 22 00 后不会补发 0x13。
         * 无活跃读写时立即收尾，避免 upg_session_busy() 一直挡住 APP 连接期间的按键红外。 */
        if (idle) {
            s->wr_abort = UPG_WR_ABORT_CLOSE;
        }
        return;
    }

    /* 1) 启动写：此处才擦扇区并压实其余记录，成功后再回 FA 12 */
    if (s->wr_start != 0u) {
        uint32_t addr = 0u;

        s->wr_start = 0u;
        if (!upg_store_begin(&s->wo, (upg_store_type_t)s->wr_type, s->wr_len, &addr)) {
            send_result(UPG_OP_WRITE_START, UPG_RES_NO_DATA);
            co_printf("[UPG ] write start fail\r\n");
            upg_note_error(UPG_ERR_WRITE_START);
            /* 存储侧已无法继续，主机多半也不会再发 0x13，同样收尾 */
            s->wr_abort = UPG_WR_ABORT_CLOSE;
            return;
        }
        s->writing = 1u;
        out[0] = UPG_CMD_RC;
        out[1] = UPG_OP_WRITE_START;
        out[2] = UPG_RES_OK;
        out[3] = (uint8_t)(addr >> 24);
        out[4] = (uint8_t)(addr >> 16);
        out[5] = (uint8_t)(addr >> 8);
        out[6] = (uint8_t)addr;
        out[7] = 0u;
        out[8] = 0u;
        out[9] = (uint8_t)(s->wr_len >> 8);
        out[10] = (uint8_t)s->wr_len;
        (void)ble_upg_notify(out, sizeof(out));
        co_printf("[UPG ] write ready, total=%u pack=%u\r\n",
                  (unsigned)s->wr_len, (unsigned)s->pack_len);
        return;
    }

    /* 2) 终止读写：比对 CRC1/CRC2，一致才提交
     *     （0x14 数据包已在收到当次由 store_downlink_pkt 落盘并回执，不在这里处理） */
    if (s->wr_abort == UPG_WR_ABORT_COMMIT) {
        bool crc_match = (s->wo.written == s->wr_len) && (s->wr_crc == s->wr_crc1);
        bool ok = crc_match;

        s->wr_abort = 0u;
        if (ok) {
            ok = upg_store_commit(&s->wo, s->wr_crc);
        }
        if (!ok) {
            /* CRC 不符是最常见的现场失败，单独报；提交失败归到存储错误 */
            upg_note_error(crc_match ? UPG_ERR_STORE_WRITE : UPG_ERR_CRC_MISMATCH);
            upg_store_abort(&s->wo);
        } else if (s->wr_type == (uint8_t)UPG_ST_IRTV) {
            task_keyscan_note_irtv_download();
        }
        s->writing = 0u;
        out[0] = UPG_CMD_RC;
        out[1] = UPG_OP_ABORT_IO;
        out[2] = UPG_RES_OK;
        out[3] = (uint8_t)(s->wr_crc >> 8);
        out[4] = (uint8_t)(s->wr_crc & 0xFFu);
        (void)ble_upg_notify(out, 5u);
        co_printf("[UPG ] %s crc2=%04X crc1=%04X\r\n",
                  ok ? "write commit" : "write rejected",
                  (unsigned)s->wr_crc, (unsigned)s->wr_crc1);
#if BLEDL_DEBUG_LOG
        /* 联调期：blestb 提交成功后打印整份映射，便于与原始 753 字节逐条核对。
         * 量产把 BLEDL_DEBUG_LOG 置 0 即可移除（见 docs/暂时改动文档.md）。 */
        if (ok && s->wr_type == (uint8_t)UPG_ST_BLESTB) {
            ble_key_file_dump();
        }
#endif
    }
}

void upg_proto_poll(void)
{
    upg_ws_t *ws;

    /* 断链后订阅状态失效：即使会话已结束也要清，否则重连后 notification 会被误判 */
    if (ble_gap_get_peer() == NULL) {
        ble_upg_on_link_lost();
        if (upg_session_busy()) {
            ws = upg_ws();
            /* 写盘途中掉线：APP 会显示「已连接」但其实数据早已断流 */
            if (ws != NULL && ws->st.writing != 0u) {
                upg_note_error(UPG_ERR_SESSION_LOST);
            }
            upg_session_end();      /* 恢复广播，须在任务上下文 */
        }
        return;
    }
    if (!upg_session_busy()) {
        return;
    }
    ws = upg_ws();
    if (ws == NULL) {
        return;
    }
    upg_session_poll();          /* 首次调用时在任务上下文获取独占资源 */

    if (ws->st.auth_pending != 0u) {
        ws->st.auth_pending = 0u;
        start_auth();
    }
    poll_write();
    poll_read();
    poll_auth_retry();

    /* 本轮读写已收尾：在任务上下文关闭会话（GATT 回调不能停广播/归还工作区），
     * 使按键、红外、HID 立即恢复。下一个文件由 0x12 重新 begin，不受影响。 */
    if (ws->st.wr_abort == UPG_WR_ABORT_CLOSE) {
        ws->st.wr_abort = 0u;
        co_printf("[UPG ] io finished, session closed\r\n");
        upg_session_end();
    }
}
