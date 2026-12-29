/* 键值下载读流程闭环测试：订阅 → 认证帧 → 读 rel0/usr1 → 分包 → 终止。
 * 用真实 upg_*.c 源文件，外设与协议栈用桩替代；断言逐帧校验。 */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

#include "upg_md5.c"
#include "upg_meta.c"
#include "upg_auth.c"
#include "upg_session.c"
#include "upg_proto.c"
#include "upg_store.c"
#include "etv.c"
#include "ir_dl.c"
#include "ble_key_file.c"
#include "actual_hid_map.h"

/* ---------------- 桩：时间 ---------------- */
static uint32_t s_now;
uint32_t app_now_ms(void) { return s_now; }

/* ---------------- 桩：借出的 Flash 写缓冲 ----------------
 * 目标板上该缓冲是 512B；PC 主机指针 8 字节会让 upg_ws_t 多出对齐填充，
 * 这里按实际结构大小取上限，避免主机编译器报数组越界。 */
static uint8_t s_ws_buf[(sizeof(upg_ws_t) > 512u) ? sizeof(upg_ws_t) : 512u];
uint8_t *udp_bootload_borrow_buf(uint16_t *len)
{
    if (len != NULL) {
        *len = (uint16_t)sizeof(s_ws_buf);
    }
    return s_ws_buf;
}

/* ---------------- 桩：OTA 会话（可控，用于模拟被 OTA 接管） ---------------- */
static uint8_t s_ota_busy;
uint8_t udp_ota_session_busy(void) { return s_ota_busy; }

/* ---------------- 桩：连接状态 ---------------- */
static int s_peer_marker;
static int s_peer_connected = 1;
peer_t ble_gap_get_peer(void) { return s_peer_connected ? (peer_t)&s_peer_marker : NULL; }
uint16_t ble_gap_get_mtu(void) { return 500u; }   /* 与实测协商值一致 */

/* ---------------- 桩：外设释放动作 ---------------- */
static unsigned s_adv_restart;      /* 广播恢复次数 */
void ir_tx_cancel(void) {}
void ir_learn_stop(void) {}
int ble_adv_stop(void) { return 0; }
void ble_adv_start_by_bonding(void) { ++s_adv_restart; }
int voice_ctrl_post_stop(void) { return 1; }
void Audio_Pcm_Stop(void) {}
volatile uint8_t g_audio_pcm_enabled = 1u;
/* 控制目标生效回调（真实实现在 task_keyscan.c；本用例只验证落盘与回执） */
uint8_t task_keyscan_ctrl_target_stub;
void task_keyscan_set_ctrl_target(uint8_t target) { task_keyscan_ctrl_target_stub = target; }

/* 失败码回传（真实实现在 task_keyscan.c：蓝灯闪 N 下）；这里只记录最后一次值 */
uint8_t task_keyscan_upg_err_stub;
void task_keyscan_show_upg_error(uint8_t code) { task_keyscan_upg_err_stub = code; }

/* irtv 提交成功回调（真实实现在 task_keyscan.c：本次上电 tv_only 改道）；只计数 */
unsigned task_keyscan_irtv_note_stub;
void task_keyscan_note_irtv_download(void) { ++task_keyscan_irtv_note_stub; }

/* ---------------- 桩：Flash（覆盖层 A/B + 升级标志扇区用真数组模拟，其余地址返回 0xFF） ---------------- */
static uint8_t s_keystore[2][4096];
static uint8_t s_flagsec[4096];
static uint8_t s_ctrlsec[FLASH_CTRL_CFG_SIZE];

/* >0：接下来的 N 次读返回全 0（模拟写失败/磨损扇区） */
static int s_fail_read_after_write;

/** @brief 地址映射；返回 -1 表示不在模拟区、按擦除态处理 */
static int ks_map(uint32_t addr, uint32_t len)
{
    uint32_t base;

    if (addr >= FLASH_KEYSTORE_A_START
        && (addr + len) <= (FLASH_KEYSTORE_A_START + sizeof(s_keystore[0]))) {
        return 0;
    }
    base = FLASH_KEYSTORE_A_START + sizeof(s_keystore[0]);
    if (addr >= base && (addr + len) <= (base + sizeof(s_keystore[1]))) {
        return 1;
    }
    if (addr >= FLASH_UPG_FLAG_START
        && (addr + len) <= (FLASH_UPG_FLAG_START + sizeof(s_flagsec))) {
        return 2;
    }
    if (addr >= FLASH_CTRL_CFG_START
        && (addr + len) <= (FLASH_CTRL_CFG_START + sizeof(s_ctrlsec))) {
        return 3;
    }
    return -1;
}

/** @brief 取某个模拟区的基址与数据指针 */
static void ks_region(int idx, uint32_t *base, uint8_t **data)
{
    if (idx == 0) {
        *base = FLASH_KEYSTORE_A_START;
        *data = s_keystore[0];
    } else if (idx == 1) {
        *base = FLASH_KEYSTORE_A_START + sizeof(s_keystore[0]);
        *data = s_keystore[1];
    } else if (idx == 2) {
        *base = FLASH_UPG_FLAG_START;
        *data = s_flagsec;
    } else {
        *base = FLASH_CTRL_CFG_START;
        *data = s_ctrlsec;
    }
}

uint32_t Qflash_Read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    int idx;
    uint32_t base;
    uint8_t *data;

    if (buf == NULL) {
        return FlashOperationSuccess;
    }
    if (s_fail_read_after_write > 0) {
        /* 模拟磨损扇区：写进去的数据读回来是 0，用于验证 upg_store_write 的回读比对 */
        --s_fail_read_after_write;
        memset(buf, 0x00, len);
        return FlashOperationSuccess;
    }
    idx = ks_map(addr, len);
    if (idx < 0) {
        memset(buf, 0xFF, len);          /* 密钥区等：保持擦除态，走固件内置密钥表 */
    } else {
        ks_region(idx, &base, &data);
        memcpy(buf, data + (addr - base), len);
    }
    return FlashOperationSuccess;
}

uint32_t Qflash_Write(uint32_t addr, uint8_t *buf, uint32_t len)
{
    int idx = ks_map(addr, len);
    uint32_t base;
    uint8_t *data;
    uint32_t i;

    assert(idx >= 0);                     /* 只允许写模拟区 */
    ks_region(idx, &base, &data);
    for (i = 0; i < len; ++i) {
        data[addr - base + i] &= buf[i];  /* Flash：只能 1→0 */
    }
    return FlashOperationSuccess;
}

uint32_t Qflash_Erase_Sector(uint32_t addr)
{
    int idx = ks_map(addr, 1u);
    uint32_t base;
    uint8_t *data;

    assert(idx >= 0);
    ks_region(idx, &base, &data);
    memset(data, 0xFF, 4096u);
    return FlashOperationSuccess;
}

/* ---------------- 桩：红外发送（下载层） ---------------- */
static ir_raw_t s_dl_wave;
static unsigned s_dl_sent;
static uint8_t  s_dl_duty;     /* 最后一次发送的载波占空比百分比 */
static bool s_dl_ok = true;
bool ir_rc6_send_wave_owned(ir_raw_t *w, bool repeat, uint8_t duty_percent);
bool ir_rc6_send_wave_owned(ir_raw_t *w, bool repeat, uint8_t duty_percent)
{
    bool ok = ir_rc6_send_wave(w, repeat, duty_percent);
    if (ok) free(w);
    return ok;
}
bool ir_rc6_send_wave(const ir_raw_t *w, bool repeat, uint8_t duty_percent)
{
    (void)repeat;
    if (w == NULL || !s_dl_ok) {
        return false;
    }
    s_dl_wave = *w;
    s_dl_duty = duty_percent;
    ++s_dl_sent;
    return true;
}

/* ---------------- 捕获 notify ---------------- */
#define CAP_MAX 8
static uint8_t  s_cap[CAP_MAX][160];
static uint16_t s_cap_len[CAP_MAX];
static unsigned s_cap_n;
static int      s_fail_next;      /* >0：下一次 notify 返回失败 */

/* 等价于 ATT 层订阅状态：由 ble_upg_svc 持有，不随会话重建清零 */
static unsigned s_cccd_on = 1u;

void ble_upg_on_link_lost(void) { s_cccd_on = 0u; }

bool ble_upg_notify(const uint8_t *buf, uint16_t len)
{
    if (s_fail_next > 0) {
        --s_fail_next;
        return false;
    }
    if (s_cccd_on == 0u) {          /* 未订阅：与真实实现同样拒绝 */
        return false;
    }
    if (s_cap_n >= CAP_MAX || len > sizeof(s_cap[0])) {
        return false;
    }
    memcpy(s_cap[s_cap_n], buf, len);
    s_cap_len[s_cap_n] = len;
    ++s_cap_n;
    return true;
}

/* ---------------- 辅助 ---------------- */
/** @brief 模拟 ble_upg_svc：先把帧拷进会话 io 再交给协议层
 *  （写流程的数据包就在 ws->io 里，任务上下文从这里落盘） */
static void deliver(const uint8_t *f, uint16_t len)
{
    upg_ws_t *ws;

    if (!upg_session_busy()) {
        (void)upg_session_begin();
    }
    ws = upg_ws();
    assert(ws != NULL && len <= UPG_IO_MAX);
    memcpy(ws->io, f, len);
    upg_proto_on_frame(ws->io, len);
}
static void build_read_req(uint8_t req[11], const char *tag)
{
    req[0] = 0xF9u;
    req[1] = 0x11u;
    req[2] = 0x80u;              /* 每包 128 字节 */
    memset(req + 3, 0, 8);
    memcpy(req + 3, tag, strlen(tag));
}

/** @brief 断言第 idx 帧是 FA 11 成功，且总长为 total */
static void expect_read_ready(unsigned idx, uint16_t total)
{
    assert(s_cap_n > idx);
    assert(s_cap[idx][0] == 0xFAu);
    assert(s_cap[idx][1] == 0x11u);
    assert(s_cap[idx][2] == 0x00u);
    assert(s_cap_len[idx] == 11u);
    assert(s_cap[idx][7] == (uint8_t)(total >> 24));
    assert(s_cap[idx][8] == (uint8_t)(total >> 16));
    assert(s_cap[idx][9] == (uint8_t)(total >> 8));
    assert(s_cap[idx][10] == (uint8_t)total);
}

/* ---------------- P2：写入链路用例 ---------------- */

/** @brief 组启动写请求：F9 12 pack type[8] rsv[4] len[4] */
static void build_write_start(uint8_t req[19], uint8_t pack, const char *tag, uint16_t dlen)
{
    req[0] = 0xF9u;
    req[1] = 0x12u;
    req[2] = pack;
    memset(req + 3, 0, 8u);
    memcpy(req + 3, tag, strlen(tag));
    memset(req + 11, 0, 4u);
    req[15] = (uint8_t)(dlen >> 24);
    req[16] = (uint8_t)(dlen >> 16);
    req[17] = (uint8_t)(dlen >> 8);
    req[18] = (uint8_t)dlen;
}

/** @brief 走完一次写：启动写 → 逐包 → 接收完毕 → 终止；corrupt 时故意错 CRC */
static void run_write(const char *tag, const uint8_t *data, uint16_t dlen,
                      uint8_t pack, bool corrupt)
{
    uint8_t req[19];
    uint8_t pkt[4 + 128];
    uint16_t off = 0u;
    uint16_t seq = 0u;
    uint16_t crc = 0u;

    s_cap_n = 0u;
    build_write_start(req, pack, tag, dlen);
    deliver(req, 19u);
    upg_proto_poll();                     /* 任务上下文：擦扇区 + 压实 + 回 FA 12 */

    assert(s_cap_n == 1u);
    assert(s_cap[0][0] == 0xFAu && s_cap[0][1] == 0x12u && s_cap[0][2] == 0x00u);
    assert(s_cap_len[0] == 11u);
    assert(s_cap[0][9] == (uint8_t)(dlen >> 8) && s_cap[0][10] == (uint8_t)dlen);

    while (off < dlen) {
        uint16_t n = (uint16_t)(dlen - off);

        if (n > pack) {
            n = pack;
        }
        pkt[0] = 0xF9u;
        pkt[1] = 0x14u;
        pkt[2] = (uint8_t)seq;
        pkt[3] = (uint8_t)n;
        memcpy(pkt + 4, data + off, n);
        s_cap_n = 0u;
        deliver(pkt, (uint16_t)(4u + n));
        upg_proto_poll();
        assert(s_cap_n >= 1u);
        assert(s_cap[0][1] == 0x18u && s_cap[0][2] == (uint8_t)seq && s_cap[0][3] == (uint8_t)n);
        crc = upg_crc16(pkt + 4, n, crc);
        off = (uint16_t)(off + n);
        ++seq;
    }
    /* 收满后遥控器主动发 FA 14 00 00（E.3.4 g） */
    assert(s_cap_n == 2u);
    assert(s_cap[1][0] == 0xFAu && s_cap[1][1] == 0x14u);
    assert(s_cap[1][2] == 0u && s_cap[1][3] == 0u);

    if (corrupt) {
        crc = (uint16_t)(crc ^ 0x5A5Au);
    }
    req[0] = 0xF9u;
    req[1] = 0x13u;
    req[2] = (uint8_t)(crc >> 8);
    req[3] = (uint8_t)(crc & 0xFFu);
    s_cap_n = 0u;
    deliver(req, 4u);
    upg_proto_poll();
    assert(s_cap_n == 1u);
    assert(s_cap[0][1] == 0x13u && s_cap[0][2] == 0x00u);
    assert(s_cap_len[0] == 5u);
}

/* ================= P3.1：ETV 解析（自造规范文件） ================= */

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/** @brief 按表 E.24 造一个 PW 编码文件：1 个协议表（col_num=1）+ 3 个按键
 *  字段取值照抄附录 I 表 I.1 的 PW 示例，便于与规格书逐字段对齐 */
static uint16_t build_etv_pw(uint8_t *buf, uint16_t cap)
{
    uint16_t o = 0u;
    uint16_t start;
    uint16_t end;

    memset(buf, 0, cap);
    /* ---- 文件头 28B ---- */
    buf[o++] = 'E'; buf[o++] = 'T'; buf[o++] = 'V'; buf[o++] = 0u;
    put16(buf + o, 0x0001u); o += 2;              /* spec_version */
    o += 6;                                        /* reserved */
    put32(buf + o, 1u); o += 4;                    /* file_version */
    start = o;                                     /* file_size 稍后回填 */
    o += 4;
    buf[o++] = 0x32u;                              /* ratio_freq: 38kHz + 1/3 */
    buf[o++] = 0x01u;                              /* data_set_flag：无映射表/无扩展 */
    buf[o++] = 0x01u;                              /* scale */
    buf[o++] = 0x01u;                              /* table_num = 1 */
    put16(buf + o, 3u); o += 2;                    /* key_num = 3 */
    buf[o++] = 0x00u;                              /* repeat_mode */
    buf[o++] = 0x00u;                              /* reserved */

    /* ---- 协议表 0（列数 1 → 39B）---- */
    buf[o++] = 0x01u;                              /* enc = PW */
    put16(buf + o, 560u); o += 2;                  /* unit */
    buf[o++] = 0x00u;                              /* has_start */
    buf[o++] = 0x00u;                              /* has_toggle_bit */
    buf[o++] = 0x20u;                              /* data_bit_num = 32 */
    buf[o++] = 0x00u;                              /* header2_pos */
    buf[o++] = 0x01u;                              /* col_num = 1 */
    put16(buf + o, 560u);  o += 2;                 /* b0[0] */
    put16(buf + o, 560u);  o += 2;                 /* b0[1] */
    put16(buf + o, 560u);  o += 2;                 /* b1[0] */
    put16(buf + o, 1680u); o += 2;                 /* b1[1] */
    put16(buf + o, 0u);    o += 2;                 /* b2[0] */
    put16(buf + o, 0u);    o += 2;                 /* b2[1] */
    put16(buf + o, 0u);    o += 2;                 /* b3[0] */
    put16(buf + o, 0u);    o += 2;                 /* b3[1] */
    put16(buf + o, 9000u); o += 2;                 /* header[0] */
    put16(buf + o, 4500u); o += 2;                 /* header[1] */
    put16(buf + o, 0u);    o += 2;                 /* header2[0] */
    put16(buf + o, 0u);    o += 2;                 /* header2[1] */
    buf[o++] = 0x20u;                              /* bit_num = 32 */
    buf[o++] = 0x00u;                              /* ref_col_index = 0 */
    buf[o++] = 0x01u;                              /* has_header = 1 */
    put16(buf + o, 567u);  o += 2;                 /* burst[0] */
    put16(buf + o, 40117u); o += 2;                /* burst[1] */

    /* ---- 按键 3 条，每条 11B ---- */
    put16(buf + o, 7u); o += 2;                    /* key_id 7 */
    buf[o++] = 0u;                                 /* table_index 0 */
    buf[o++] = 0x01u; buf[o++] = 0xFDu;
    buf[o++] = 0x87u; buf[o++] = 0x78u;
    o += 4;

    put16(buf + o, 8u); o += 2;                    /* key_id 8 */
    buf[o++] = 0u;
    buf[o++] = 0x01u; buf[o++] = 0xFDu;
    buf[o++] = 0x92u; buf[o++] = 0x6Du;
    o += 4;

    put16(buf + o, 1002u); o += 2;                 /* 重复码 key_id = 1002 */
    buf[o++] = 0u;
    buf[o++] = 0x00u; buf[o++] = 0x00u;
    buf[o++] = 0x00u; buf[o++] = 0x00u;
    o += 4;

    /* ---- 映射表：表 B.1 功能序号 → key_id ----
     * data_set_flag 故意保持 0x01（bit7=0），与真实样本一致，
     * 验证解析器按剩余字节结构判定而不是依赖该标志位。 */
    buf[o++] = 2u;                                 /* 条目数 */
    buf[o++] = 9u;  put16(buf + o, 7u); o += 2;    /* 序号 9「下」   → key_id 7 */
    buf[o++] = 6u;  put16(buf + o, 8u); o += 2;    /* 序号 6「返回」 → key_id 8 */

    end = o;
    put32(buf + start, end);                       /* file_size 回填实际长度 */
    return end;
}

/** @brief 把字节流写成一条 irtv 记录（走真实 store 落盘路径） */
static void store_blob(upg_store_type_t type, const uint8_t *blob, uint16_t len)
{
    upg_store_wr_t w;
    uint32_t addr = 0u;

    memset(&w, 0, sizeof(w));
    assert(upg_store_begin(&w, type, len, &addr));
    assert(upg_store_write(&w, blob, len));
    assert(upg_store_commit(&w, upg_crc16(blob, len, 0u)));
}

static void etv_case(void)
{
    uint8_t blob[256];
    uint16_t n;
    uint16_t id;
    etv_file_t f;
    etv_table_t t;
    etv_key_t k;

    n = build_etv_pw(blob, sizeof(blob));
    /* 28（文件头）+ 39（单表 col_num=1）+ 3×11（按键）+ 1+2×3（映射表） */
    assert(n == 107u);
    store_blob(UPG_ST_IRTV, blob, n);

    /* 打开：解析文件头并算出两张表的位置 */
    assert(etv_open(&f, UPG_ST_IRTV));
    assert(f.table_num == 1u);
    assert(f.key_num == 3u);
    assert(f.table_off == 28u);
    assert(f.key_off == 67u);            /* 28 + 39 */
    assert(f.map_off == 100u);           /* 67 + 3×11 */
    assert(f.map_num == 2u);             /* bit7=0 也要认出来（真实样本如此） */
    assert(f.len == 107u);
    assert(f.scale == 1u);
    assert(f.repeat_mode == 0u);
    assert(etv_carrier_hz(f.ratio_freq) == 38000u);
    assert(etv_duty_percent(f.ratio_freq) == 33u);

    /* 协议表：逐字段与附录 I 表 I.1 对齐 */
    assert(etv_read_table(&f, 0u, &t));
    assert(t.enc == 1u && t.col_num == 1u);
    assert(t.unit == 560u);
    assert(t.data_bit_num == 32u && t.bit_num == 32u);
    assert(t.b0[0] == 560u && t.b0[1] == 560u);
    assert(t.b1[0] == 560u && t.b1[1] == 1680u);   /* 0 与 1 的差别在低电平时长 */
    assert(t.b2[0] == 0u && t.b2[1] == 0u);
    assert(t.b3[0] == 0u && t.b3[1] == 0u);
    assert(t.header[0] == 9000u && t.header[1] == 4500u);
    assert(t.header2[0] == 0u && t.header2[1] == 0u);
    assert(t.has_header == 1u && t.ref_col_index == 0u);
    assert(t.burst[0] == 567u && t.burst[1] == 40117u);
    assert(etv_read_table(&f, 1u, &t) == false);    /* 越界索引 */

    /* 按键查询 */
    assert(etv_find_key(&f, 7u, &k));
    assert(k.table_index == 0u);
    assert(k.value[0] == 0x01u && k.value[1] == 0xFDu
           && k.value[2] == 0x87u && k.value[3] == 0x78u);
    assert(k.value[4] == 0u && k.value[7] == 0u);
    assert(etv_find_key(&f, 8u, &k));
    assert(k.value[2] == 0x92u && k.value[3] == 0x6Du);
    assert(etv_find_key(&f, 1002u, &k));            /* 重复码独立 key_id */
    assert(etv_find_key(&f, 999u, &k) == false);    /* 不存在的按键 */

    /* 映射表：表 B.1 序号 → key_id */
    assert(etv_map_lookup(&f, 9u, &id) && id == 7u);
    assert(etv_map_lookup(&f, 6u, &id) && id == 8u);
    assert(etv_map_lookup(&f, 1u, &id) == false);   /* 文件里没有序号 1 */
    assert(etv_map_lookup(&f, 0u, &id) == false);   /* 序号 0 非法 */

    /* 没下载记录 / tag 不对，都要安全拒绝 */
    assert(etv_open(&f, UPG_ST_BLETV) == false);
    blob[0] = 'X';
    store_blob(UPG_ST_IRTV, blob, n);
    assert(etv_open(&f, UPG_ST_IRTV) == false);

    /* bletv 接受落盘但不使用（D1）：电视机只走红外，可 APP 在「电视机 +
     * 红外+蓝牙」下仍会下发 bletv，拒绝会让它卡住不发 0x13（见 Q12）。
     * 存下来后红外层（etv_open）与蓝牙层（只读 blestb）都不会碰它。 */
    assert(upg_store_type_writable(UPG_ST_IRSTB));
    assert(upg_store_type_writable(UPG_ST_IRTV));
    assert(upg_store_type_writable(UPG_ST_BLESTB));
    assert(upg_store_type_writable(UPG_ST_BLETV));
    assert(upg_store_type_writable(UPG_ST_FW01) == false);
    {
        static const uint8_t fake[64] = { 0 };

        run_write("bletv", fake, (uint16_t)sizeof(fake), 64u, false);

        assert(upg_store_size(UPG_ST_BLETV) == (uint16_t)sizeof(fake));
        assert(etv_open(&f, UPG_ST_BLETV) == false);   /* 红外层不认 */
    }
}

/* ---------------- P3.2：PW / BP → 波形 ---------------- */

/* 手工构造单列表：把兼容字段同步到列数组（生产侧由 etv_read_table 填充） */
static void one_col(etv_table_t *t)
{
    t->col_num = 1u;
    t->col_bit_num[0] = t->bit_num;
    t->col_ref[0] = 0u;
    t->col_has_header[0] = t->has_header;
    t->col_burst[0][0] = t->burst[0];
    t->col_burst[0][1] = t->burst[1];
}

static void encode_case(void)
{
    etv_file_t f;
    etv_table_t t;
    etv_key_t k;
    uint16_t w[300];
    uint16_t n;

    /* --- PW：key_id=7，value = 01 FD 87 78，bit_num 32，scale 1 --- */
    memset(&t, 0, sizeof(t));
    t.enc = 1u;
    t.has_header = 1u;
    t.data_bit_num = 32u;
    t.bit_num = 32u;
    t.b0[0] = 560u;  t.b0[1] = 560u;
    t.b1[0] = 560u;  t.b1[1] = 1680u;
    t.header[0] = 9000u; t.header[1] = 4500u;
    t.burst[0] = 567u;   t.burst[1] = 40117u;
    one_col(&t);
    memset(&k, 0, sizeof(k));
    k.value[0] = 0x01u; k.value[1] = 0xFDu;
    k.value[2] = 0x87u; k.value[3] = 0x78u;

    assert(etv_encode(&t, &k, 1u, w, sizeof(w) / sizeof(w[0]), &n));
    /* 引导 2 + 32 位 × 2 + 结束 mark 1 = 67 条（ir_raw_valid 要求奇数） */
    assert(n == 67u);
    assert(w[0] == 9000u && w[1] == 4500u);
    assert(w[n - 1u] == 567u);   /* 最后一段是结束码的 mark */
    /* value[0]=0x01，低字节低位先发 → 第 1 位是 1 → b1（560/1680） */
    assert(w[2] == 560u && w[3] == 1680u);
    /* 第 2 位是 0 → b0（560/560） */
    assert(w[4] == 560u && w[5] == 560u);
    /* 32 位里 value[0] 只有最低位为 1，其余 7 位为 0：
     * 第 8 位（value[1]=0xFD 的最低位）为 1 → 索引 2+2*8 */
    assert(w[2u + 16u] == 560u && w[2u + 17u] == 1680u);

    /* --- PW：b2/b3 非 0 → 2 bit/符号（00/01/10/11） --- */
    t.b2[0] = 340u; t.b2[1] = 340u;
    t.b3[0] = 340u; t.b3[1] = 1020u;
    assert(etv_encode(&t, &k, 1u, w, sizeof(w) / sizeof(w[0]), &n));
    assert(n == 2u + 32u + 1u);          /* 32 位 ÷ 2 = 16 符号 × 2，加引导与结束 mark */
    assert(w[2] == 560u && w[3] == 1680u);   /* 低 2 位 = 01 → b1 */

    /* --- BP：1→1P1S，0→0S0P，toggle 第 4 位翻倍 --- */
    memset(&t, 0, sizeof(t));
    t.enc = 2u;
    t.has_header = 1u;
    t.has_toggle_bit = 1u;
    t.unit = 446u;
    t.data_bit_num = 8u;
    t.bit_num = 8u;
    t.header[0] = 2650u; t.header[1] = 880u;
    t.burst[0] = 65534u; t.burst[1] = 0u;   /* 规范：只有 burst[0] 时是低电平 */
    one_col(&t);
    memset(&k, 0, sizeof(k));
    k.value[0] = 0x0Fu;                     /* 低字节低位 → 1111 0000 */

    assert(etv_encode(&t, &k, 1u, w, sizeof(w) / sizeof(w[0]), &n));
    assert((n & 1u) == 1u);                 /* 必须奇数：最后一段是 mark */
    assert(w[0] == 2650u && w[1] == 880u);
    /* 前 4 位是 1 → 每组 1P1S，相邻不同电平不合并：446/446/446/446… */
    assert(w[2] == 446u && w[3] == 446u && w[4] == 446u && w[5] == 446u);
    /* 第 5 位（索引 4）是 1 且 has_toggle_bit → 时长翻倍 */
    assert(w[10] == 892u || w[11] == 892u || w[12] == 892u || w[13] == 892u);
    /* 结尾是 burst 的 mark（65534），与最后一位的 mark 相邻 → 合并并截顶到 65535 */
    assert(w[n - 1u] >= 65000u);
    assert((n & 1u) == 1u);

    /* --- 容量不足必须安全失败 --- */
    assert(etv_encode(&t, &k, 1u, w, 8u, &n) == false);

    /* --- 载波周期：38 kHz → 1684 tick（与学习通路实测一致） --- */
    assert(etv_period_ticks(38000u) == 1684u);
    assert(etv_period_ticks(36000u) == 1778u);

    /* --- 占空比编码（表 E.24 第 6 项）：低 4bit 1/2、1/3、1/4、1/5 --- */
    assert(etv_duty_percent(0x31u) == 50u);
    assert(etv_duty_percent(0x32u) == 33u);
    assert(etv_duty_percent(0x33u) == 25u);
    assert(etv_duty_percent(0x34u) == 20u);
    assert(etv_duty_percent(0x30u) == 0u);   /* 未定义 → 发送层回落 1/3 */

    /* etv_open 的返回值用于确认"文件仍然有效"，避免编译告警 */
    (void)f;
}

/* ---------------- P3.3：下载层发码（store → etv → 波形 → TX） ---------------- */

static void dl_case(void)
{
    uint8_t blob[256];
    uint16_t n;

    n = build_etv_pw(blob, sizeof(blob));
    store_blob(UPG_ST_IRTV, blob, n);

    /* 电视机键查 irtv、机顶盒键查 irstb（K18 菜单 = 表 B.1 序号 7，文件里带该条） */
    assert(ir_dl_available(18u, true));
    assert(ir_dl_available(18u, false) == false);
    assert(ir_dl_seq(true) != 0u);

    /* 发码：走真实 etv_encode，波形交给 ir_rc6_send_wave */
    s_dl_sent = 0u;
    assert(ir_dl_send(18u, true));
    assert(s_dl_sent == 1u);
    assert(s_dl_wave.count == 67u);            /* 引导 2 + 32 位×2 + 结束 mark 1 */
    assert(s_dl_wave.kind == IR_RAW_KIND);
    assert(s_dl_wave.period_ticks == 1684u);   /* ratio_freq 0x32 → 38 kHz */
    assert(s_dl_wave.widths[0] == 9000u && s_dl_wave.widths[1] == 4500u);

    /* 占空比随文件头 ratio_freq 低 4bit 走（0x32 → 1/3 = 33%） */
    assert(s_dl_duty == 33u);

    /* 文件里没有的键：不发 */
    assert(ir_dl_send(1u, true) == false);
    assert(s_dl_sent == 1u);

    /* 发送器拒绝时如实返回失败 */
    s_dl_ok = false;
    assert(ir_dl_send(18u, true) == false);
    s_dl_ok = true;

    /* ---- C6 长按重复码（表 E.24 第 11 项）----
     * build_etv_pw 里 key 7 的 value[0]=0x01 → 第 1 位为 1 → 波形 (560,1680)；
     * key 1002（重复码）value 全 0 → 波形 (560,560)。用第 3、4 段区分 A/B。 */
    assert(blob[26] == 0u);                    /* 默认 AAAA */
    assert(ir_dl_send_repeat(18u, true, 1u));   /* AAAA：重发按键编码 */
    assert(s_dl_wave.widths[2] == 560u && s_dl_wave.widths[3] == 1680u);

    blob[26] = 1u;                             /* repeat_mode = ABBB */
    store_blob(UPG_ST_IRTV, blob, n);
    assert(ir_dl_send(18u, true));              /* 首帧 A */
    assert(s_dl_wave.widths[3] == 1680u);
    assert(ir_dl_send_repeat(18u, true, 1u));   /* 第 1 次重发 → B */
    assert(s_dl_wave.widths[2] == 560u && s_dl_wave.widths[3] == 560u);
    assert(ir_dl_send_repeat(18u, true, 2u));   /* ABBB 下第 2 次仍是 B */
    assert(s_dl_wave.widths[3] == 560u);

    blob[26] = 2u;                             /* repeat_mode = ABAB */
    store_blob(UPG_ST_IRTV, blob, n);
    assert(ir_dl_send_repeat(18u, true, 1u));   /* 第 1 次 → B */
    assert(s_dl_wave.widths[3] == 560u);
    assert(ir_dl_send_repeat(18u, true, 2u));   /* 第 2 次 → A */
    assert(s_dl_wave.widths[3] == 1680u);
}

/** 真实样本：海信「通用」型号，APP「通用遥控」下发的 irtv，501 字节 */
static const uint8_t real_irtv[501] =
{
    0x45u, 0x54u, 0x56u, 0x00u, 0x00u, 0x04u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u,
    0x00u, 0x00u, 0x01u, 0xF5u, 0x32u, 0x01u, 0x02u, 0x02u, 0x00u, 0x1Bu, 0x01u, 0x00u, 0x01u, 0x01u, 0x18u, 0x00u,
    0x00u, 0x20u, 0x00u, 0x01u, 0x01u, 0x18u, 0x01u, 0x18u, 0x01u, 0x18u, 0x03u, 0x48u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x11u, 0x94u, 0x08u, 0xCAu, 0x00u, 0x00u, 0x00u, 0x00u, 0x20u, 0x00u, 0x01u, 0x01u,
    0x21u, 0x4Fu, 0x92u, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x11u, 0x99u, 0x04u, 0x6Fu, 0x00u, 0x01u, 0x00u, 0x01u, 0x18u, 0xBBu,
    0xE4u, 0x00u, 0x03u, 0x00u, 0x00u, 0xBFu, 0x94u, 0x6Bu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u, 0x00u, 0x00u,
    0xBFu, 0x48u, 0xB7u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x00u, 0x00u, 0xBFu, 0x00u, 0xFFu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x00u, 0xBFu, 0x01u, 0xFEu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x09u, 0x00u,
    0x00u, 0xBFu, 0x02u, 0xFDu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Au, 0x00u, 0x00u, 0xBFu, 0x03u, 0xFCu, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x0Bu, 0x00u, 0x00u, 0xBFu, 0x04u, 0xFBu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Cu,
    0x00u, 0x00u, 0xBFu, 0x05u, 0xFAu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Du, 0x00u, 0x00u, 0xBFu, 0x06u, 0xF9u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Eu, 0x00u, 0x00u, 0xBFu, 0x07u, 0xF8u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x0Fu, 0x00u, 0x00u, 0xBFu, 0x08u, 0xF7u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u, 0x00u, 0xBFu, 0x09u,
    0xF6u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x00u, 0x00u, 0xBFu, 0x16u, 0xE9u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x14u, 0x00u, 0x00u, 0xBFu, 0x17u, 0xE8u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x00u, 0x00u, 0xBFu,
    0x19u, 0xE6u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x00u, 0x00u, 0xBFu, 0x18u, 0xE7u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x17u, 0x00u, 0x00u, 0xBFu, 0x15u, 0xEAu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x00u, 0x00u,
    0xBFu, 0x44u, 0xBBu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x19u, 0x00u, 0x00u, 0xBFu, 0x43u, 0xBCu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x1Au, 0x00u, 0x00u, 0xBFu, 0x0Du, 0xF2u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x52u, 0x00u,
    0x00u, 0xBFu, 0x14u, 0xEBu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xA4u, 0x00u, 0x00u, 0xBFu, 0x0Eu, 0xF1u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0xB0u, 0x00u, 0x00u, 0xBFu, 0x0Fu, 0xF0u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xB2u,
    0x00u, 0x00u, 0xBFu, 0x12u, 0xEDu, 0x00u, 0x00u, 0x00u, 0x00u, 0x03u, 0xEAu, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x03u, 0xF4u, 0x00u, 0x00u, 0xBFu, 0x90u, 0x6Fu, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u,
    0x04u, 0x00u, 0x00u, 0xBFu, 0x94u, 0x6Bu, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Eu, 0x01u, 0x00u, 0x1Au, 0x02u, 0x03u,
    0xF4u, 0x03u, 0x04u, 0x04u, 0x04u, 0x00u, 0x03u, 0x05u, 0x00u, 0x17u, 0x06u, 0x00u, 0x04u, 0x07u, 0x00u, 0x52u,
    0x08u, 0x00u, 0x13u, 0x09u, 0x00u, 0x14u, 0x0Au, 0x00u, 0x15u, 0x0Bu, 0x00u, 0x16u, 0x0Cu, 0x00u, 0xB2u, 0x0Du,
    0x00u, 0xE7u, 0x0Eu, 0x00u, 0x18u, 0x0Fu, 0x00u, 0x19u, 0x10u, 0x00u, 0xA4u, 0x11u, 0x00u, 0xB0u, 0x12u, 0x00u,
    0xA6u, 0x13u, 0x00u, 0xA7u, 0x14u, 0x03u, 0xF3u, 0x15u, 0x00u, 0x08u, 0x16u, 0x00u, 0x09u, 0x17u, 0x00u, 0x0Au,
    0x18u, 0x00u, 0x0Bu, 0x19u, 0x00u, 0x0Cu, 0x1Au, 0x00u, 0x0Du, 0x1Bu, 0x00u, 0x0Eu, 0x1Cu, 0x00u, 0x0Fu, 0x1Du,
    0x00u, 0x10u, 0x1Eu, 0x00u, 0x07u,
};

/* ---------------- P3.4：真实样本回归（海信「通用」irtv，APP 下发，501 字节） ---------------- */

static void etv_real_case(void)
{
    etv_file_t f;
    etv_table_t t;
    etv_key_t k;
    uint16_t id;

    memset(&k, 0, sizeof(k));   /* 下面的纯 burst 表编码不读按键数据，先清零避免未初始化读 */
    store_blob(UPG_ST_IRTV, real_irtv, sizeof(real_irtv));

    /* 文件头：spec_version 4、scale 2、两张协议表、27 键（都比演示文件复杂） */
    assert(etv_open(&f, UPG_ST_IRTV));
    assert(f.len == 501u);
    assert(f.table_num == 2u);
    assert(f.key_num == 27u);
    assert(f.scale == 2u);
    assert(f.repeat_mode == 1u);
    assert(f.key_off == 113u);           /* 28 + 39(单列) + 46(双列) */
    assert(f.map_off == 410u);           /* 113 + 27×11 */
    assert(f.map_num == 30u);            /* 410 + 1 + 30×3 = 501 */
    assert(etv_carrier_hz(f.ratio_freq) == 38000u);
    assert(etv_duty_percent(f.ratio_freq) == 33u);

    /* 协议表 0：标准 NEC，乘 scale 2 后是 9000/4500、560/560、560/1680 */
    assert(etv_read_table(&f, 0u, &t));
    assert(t.enc == 1u && t.col_num == 1u && t.data_bit_num == 32u);
    assert(t.has_header == 1u && t.bit_num == 32u);
    assert(t.header[0] == 4500u && t.header[1] == 2250u);
    assert(t.b0[0] == 280u && t.b0[1] == 280u);
    assert(t.b1[0] == 280u && t.b1[1] == 840u);
    assert(t.burst[0] == 289u && t.burst[1] == 20370u);
    /* 协议表 1 是双列重复码表：data_bit_num=0 的纯 burst 表（表 E.24 第 19/29 项）。
     * 两列依次拼接 → 9ms 引导 + 2.25ms 间隔 + 560µs 结束，即 NEC 重复码，
     * 再乘 scale 2：9010 / 2270 / 560。 */
    assert(etv_read_table(&f, 1u, &t));
    assert(t.col_num == 2u && t.data_bit_num == 0u);
    assert(t.col_bit_num[0] == 0u && t.col_ref[0] == 0u && t.col_has_header[0] == 0u);
    assert(t.col_burst[0][0] == 4505u && t.col_burst[0][1] == 1135u);
    assert(t.col_bit_num[1] == 0u && t.col_ref[1] == 1u);
    assert(t.col_burst[1][0] == 280u && t.col_burst[1][1] == 48100u);
    {
        static uint16_t rw[IR_RAW_MAX];
        uint16_t rn = 0u;

        assert(etv_encode(&t, &k, f.scale, rw, IR_RAW_MAX, &rn));
        assert(rn == 3u && rw[0] == 9010u && rw[1] == 2270u && rw[2] == 560u);
    }

    /* 映射表：表 B.1 序号 → key_id（与规范表 B.1 的红外键值逐一核对过） */
    assert(etv_map_lookup(&f, 1u, &id) && id == 26u);    /* 电源   */
    assert(etv_map_lookup(&f, 5u, &id) && id == 23u);    /* 确定   */
    assert(etv_map_lookup(&f, 6u, &id) && id == 4u);     /* 返回   */
    assert(etv_map_lookup(&f, 14u, &id) && id == 24u);   /* 音量+  */
    assert(etv_map_lookup(&f, 15u, &id) && id == 25u);   /* 音量-  */
    /* 序号 13（语音）/18（频道+）/19（频道-）/20（回看）在映射表里，
     * 但该型号没有对应码值 → 查得到 key_id、查不到按键条目 */
    assert(etv_map_lookup(&f, 18u, &id) && id == 166u);
    assert(etv_find_key(&f, 166u, &k) == false);

    /* 码值：海信 NEC，byte2 是命令、byte3 是反码 */
    assert(etv_find_key(&f, 26u, &k) && k.table_index == 0u);
    assert(k.value[1] == 0xBFu && k.value[2] == 0x0Du && k.value[3] == 0xF2u);
    assert(etv_find_key(&f, 24u, &k));
    assert(k.value[2] == 0x44u && k.value[3] == 0xBBu);
    assert(etv_find_key(&f, 25u, &k));
    assert(k.value[2] == 0x43u && k.value[3] == 0xBCu);

    /* 端到端：物理键 KEY1（电视电源）→ 序号 1 → key_id 26 → 发码 */
    assert(ir_dl_available(1u, true));
    assert(ir_dl_available(3u, true));               /* K3 确定 → 序号 5 → 23 */
    assert(ir_dl_available(12u, true));              /* K12 电视机业务 → 序号 3 有键值 */
    assert(ir_dl_available(23u, true));              /* K23 直播业务 → 序号 2 有键值 */
    s_dl_sent = 0u;
    assert(ir_dl_send(1u, true));
    assert(s_dl_sent == 1u);
    assert(s_dl_wave.count == 67u);                  /* 引导 2 + 32bit×2 + 结束 mark */
    assert(s_dl_wave.period_ticks == 1684u);
    assert(s_dl_wave.widths[0] == 9000u && s_dl_wave.widths[1] == 4500u);
    /* 码值 00 BF 0D F2，低字节低位先发：bit0=0 → b0(560/560) */
    assert(s_dl_wave.widths[2] == 560u && s_dl_wave.widths[3] == 560u);
    assert(s_dl_wave.widths[66] == 578u);            /* burst[0] 289 × 2 */

    /* 映射表有、按键表没有的键（序号 18 频道+ → key_id 166）不发码 */
    assert(ir_dl_available(17u, true) == false);
}

/** 真实样本：机顶盒 红外 irstb，APP「通用遥控」下发，598 字节 */
static const uint8_t real_irstb[598] =
{
    0x45u, 0x54u, 0x56u, 0x00u, 0x00u, 0x03u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u,
    0x00u, 0x00u, 0x02u, 0x56u, 0x32u, 0x01u, 0x01u, 0x01u, 0x00u, 0x28u, 0x00u, 0x00u, 0x01u, 0x02u, 0x30u, 0x00u,
    0x00u, 0x20u, 0x00u, 0x01u, 0x02u, 0x30u, 0x02u, 0x30u, 0x02u, 0x30u, 0x06u, 0x90u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x23u, 0x28u, 0x11u, 0x94u, 0x00u, 0x00u, 0x00u, 0x00u, 0x20u, 0x00u, 0x01u, 0x02u,
    0x42u, 0x9Fu, 0x24u, 0x00u, 0x03u, 0x00u, 0x22u, 0xDDu, 0x88u, 0x77u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u,
    0x00u, 0x22u, 0xDDu, 0x95u, 0x6Au, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x00u, 0x22u, 0xDDu, 0x87u, 0x78u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x22u, 0xDDu, 0x92u, 0x6Du, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x09u, 0x00u, 0x22u, 0xDDu, 0x93u, 0x6Cu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Au, 0x00u, 0x22u, 0xDDu, 0xCCu,
    0x33u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Bu, 0x00u, 0x22u, 0xDDu, 0x8Eu, 0x71u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x0Cu, 0x00u, 0x22u, 0xDDu, 0x8Fu, 0x70u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Du, 0x00u, 0x22u, 0xDDu,
    0xC8u, 0x37u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Eu, 0x00u, 0x22u, 0xDDu, 0x8Au, 0x75u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x0Fu, 0x00u, 0x22u, 0xDDu, 0x8Bu, 0x74u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x00u, 0x22u,
    0xDDu, 0xC4u, 0x3Bu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x11u, 0x00u, 0x22u, 0xDDu, 0xD0u, 0x2Fu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x12u, 0x00u, 0x22u, 0xDDu, 0xDAu, 0x25u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x00u,
    0x22u, 0xDDu, 0xCAu, 0x35u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x14u, 0x00u, 0x22u, 0xDDu, 0xD2u, 0x2Du, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x15u, 0x00u, 0x22u, 0xDDu, 0x99u, 0x66u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u,
    0x00u, 0x22u, 0xDDu, 0xC1u, 0x3Eu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x17u, 0x00u, 0x22u, 0xDDu, 0xCEu, 0x31u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u, 0x00u, 0x22u, 0xDDu, 0x80u, 0x7Fu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x19u, 0x00u, 0x22u, 0xDDu, 0x81u, 0x7Eu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Au, 0x00u, 0x22u, 0xDDu, 0xDCu,
    0x23u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x52u, 0x00u, 0x22u, 0xDDu, 0x82u, 0x7Du, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x56u, 0x00u, 0x22u, 0xDDu, 0x96u, 0x69u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x59u, 0x00u, 0x22u, 0xDDu,
    0x89u, 0x76u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x5Au, 0x00u, 0x22u, 0xDDu, 0x84u, 0x7Bu, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x5Cu, 0x00u, 0x22u, 0xDDu, 0x00u, 0xFFu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x5Du, 0x00u, 0x22u,
    0xDDu, 0x8Cu, 0x73u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x7Eu, 0x00u, 0x22u, 0xDDu, 0xD9u, 0x26u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0xA4u, 0x00u, 0x22u, 0xDDu, 0x9Cu, 0x63u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xA6u, 0x00u,
    0x22u, 0xDDu, 0x85u, 0x7Au, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xA7u, 0x00u, 0x22u, 0xDDu, 0x86u, 0x79u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0xB0u, 0x00u, 0x22u, 0xDDu, 0x8Du, 0x72u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xB8u,
    0x00u, 0x22u, 0xDDu, 0x91u, 0x6Eu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xB9u, 0x00u, 0x22u, 0xDDu, 0x83u, 0x7Cu,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0xBAu, 0x00u, 0x22u, 0xDDu, 0xC3u, 0x3Cu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0xE7u, 0x00u, 0x22u, 0xDDu, 0x00u, 0xFFu, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x03u, 0x00u, 0x22u, 0xDDu, 0xC5u,
    0x3Au, 0x00u, 0x00u, 0x00u, 0x00u, 0x03u, 0xF4u, 0x00u, 0x22u, 0xDDu, 0xCDu, 0x32u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x04u, 0x04u, 0x00u, 0x22u, 0xDDu, 0x88u, 0x77u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1Eu, 0x01u, 0x00u, 0x1Au, 0x02u,
    0x03u, 0xF4u, 0x03u, 0x04u, 0x04u, 0x04u, 0x00u, 0x03u, 0x05u, 0x00u, 0x17u, 0x06u, 0x00u, 0x04u, 0x07u, 0x00u,
    0x52u, 0x08u, 0x00u, 0x13u, 0x09u, 0x00u, 0x14u, 0x0Au, 0x00u, 0x15u, 0x0Bu, 0x00u, 0x16u, 0x0Cu, 0x00u, 0xB2u,
    0x0Du, 0x00u, 0xE7u, 0x0Eu, 0x00u, 0x18u, 0x0Fu, 0x00u, 0x19u, 0x10u, 0x00u, 0xA4u, 0x11u, 0x00u, 0xB0u, 0x12u,
    0x00u, 0xA6u, 0x13u, 0x00u, 0xA7u, 0x14u, 0x03u, 0xF3u, 0x15u, 0x00u, 0x08u, 0x16u, 0x00u, 0x09u, 0x17u, 0x00u,
    0x0Au, 0x18u, 0x00u, 0x0Bu, 0x19u, 0x00u, 0x0Cu, 0x1Au, 0x00u, 0x0Du, 0x1Bu, 0x00u, 0x0Eu, 0x1Cu, 0x00u, 0x0Fu,
    0x1Du, 0x00u, 0x10u, 0x1Eu, 0x00u, 0x07u,
};

/* ---------------- P3.5：真实 irstb 回归（机顶盒红外，598 字节） ---------------- */

static void irstb_real_case(void)
{
    etv_file_t f;
    etv_table_t t;
    etv_key_t k;
    uint16_t id;

    store_blob(UPG_ST_IRSTB, real_irstb, sizeof(real_irstb));

    /* 与 irtv 的差异：spec 3、scale 1、单表、40 键、repeat_mode 0 */
    assert(etv_open(&f, UPG_ST_IRSTB));
    assert(f.len == 598u);
    assert(f.table_num == 1u);
    assert(f.key_num == 40u);
    assert(f.scale == 1u);
    assert(f.repeat_mode == 0u);
    assert(f.key_off == 67u);
    assert(f.map_off == 507u);
    assert(f.map_num == 30u);
    assert(etv_carrier_hz(f.ratio_freq) == 38000u);

    /* 协议表：值已是全宽（irtv 是半值 x2），实际波形两者一致 */
    assert(etv_read_table(&f, 0u, &t));
    assert(t.enc == 1u && t.col_num == 1u && t.data_bit_num == 32u);
    assert(t.header[0] == 9000u && t.header[1] == 4500u);
    assert(t.b0[0] == 560u && t.b0[1] == 560u);
    assert(t.b1[0] == 560u && t.b1[1] == 1680u);
    assert(t.burst[0] == 578u && t.burst[1] == 40740u);

    /* 映射表与 irtv 完全相同（APP 按表 B.1 固定生成，不随品牌变） */
    assert(etv_map_lookup(&f, 1u, &id) && id == 26u);
    assert(etv_map_lookup(&f, 5u, &id) && id == 23u);
    assert(etv_map_lookup(&f, 6u, &id) && id == 4u);
    assert(etv_map_lookup(&f, 14u, &id) && id == 24u);
    assert(etv_map_lookup(&f, 15u, &id) && id == 25u);
    assert(etv_map_lookup(&f, 18u, &id) && id == 166u);
    assert(etv_map_lookup(&f, 19u, &id) && id == 167u);

    /* 码值：NEC 地址 0x22，命令 + 反码 */
    assert(etv_find_key(&f, 26u, &k) && k.table_index == 0u);
    assert(k.value[0] == 0x22u && k.value[1] == 0xDDu);
    assert(k.value[2] == 0xDCu && k.value[3] == 0x23u);
    assert(etv_find_key(&f, 24u, &k));
    assert(k.value[2] == 0x80u && k.value[3] == 0x7Fu);
    assert(etv_find_key(&f, 166u, &k));
    assert(k.value[2] == 0x85u && k.value[3] == 0x7Au);

    /* 端到端：普通键 KEY12 走 irstb，波形与 irtv 等效；K23 直播业务也在样本中 */
    assert(ir_dl_available(12u, false));
    assert(ir_dl_available(23u, false));
    s_dl_sent = 0u;
    assert(ir_dl_send(12u, false));
    assert(s_dl_sent == 1u);
    assert(s_dl_wave.count == 67u);
    assert(s_dl_wave.period_ticks == 1684u);
    assert(s_dl_wave.widths[0] == 9000u && s_dl_wave.widths[1] == 4500u);
    assert(s_dl_wave.widths[66] == 578u);
}

/** 真实样本：机顶盒蓝牙 blestb，APP「通用遥控」下发，753 字节 */
static const uint8_t real_blestb[753] =
{
    0x62u, 0x6Cu, 0x65u, 0x73u, 0x74u, 0x62u, 0x00u, 0x00u, 0x62u, 0x6Cu, 0x65u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x02u, 0xD1u, 0xFAu, 0x4Au, 0xDEu, 0xA8u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x01u, 0x62u, 0x74u, 0x30u, 0x31u, 0x00u, 0x00u, 0x00u, 0x00u, 0x80u, 0x00u, 0x00u, 0x01u,
    0x00u, 0x00u, 0x00u, 0xDCu, 0x00u, 0x00u, 0x00u, 0x3Cu, 0x00u, 0x00u, 0x02u, 0xB5u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x20u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x75u, 0x30u, 0x00u, 0x0Au, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x27u, 0x10u, 0x00u, 0x03u, 0x60u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x13u, 0x88u, 0x00u, 0x0Au,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x28u, 0x00u, 0x03u, 0x0Cu, 0x00u, 0x02u, 0x23u, 0x00u, 0x00u, 0x00u, 0x04u, 0x0Cu, 0x00u, 0x02u, 0x24u, 0x00u,
    0x00u, 0x00u, 0x07u, 0x07u, 0x00u, 0x27u, 0x00u, 0x00u, 0x00u, 0x00u, 0x08u, 0x07u, 0x00u, 0x1Eu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x09u, 0x07u, 0x00u, 0x1Fu, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Au, 0x07u, 0x00u, 0x20u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x0Bu, 0x07u, 0x00u, 0x21u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Cu, 0x07u, 0x00u, 0x22u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x0Du, 0x07u, 0x00u, 0x23u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0Eu, 0x07u, 0x00u, 0x24u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x0Fu, 0x07u, 0x00u, 0x25u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u, 0x07u, 0x00u, 0x26u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x11u, 0x07u, 0x00u, 0x55u, 0x00u, 0x00u, 0x00u, 0x00u, 0x12u, 0x07u, 0x00u, 0xCCu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x13u, 0x07u, 0x00u, 0x52u, 0x00u, 0x00u, 0x00u, 0x00u, 0x14u, 0x07u, 0x00u, 0x51u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x15u, 0x07u, 0x00u, 0x50u, 0x00u, 0x00u, 0x00u, 0x00u, 0x16u, 0x07u, 0x00u, 0x4Fu, 0x00u, 0x00u,
    0x00u, 0x00u, 0x17u, 0x0Cu, 0x00u, 0x00u, 0x41u, 0x00u, 0x00u, 0x00u, 0x18u, 0x0Cu, 0x00u, 0x00u, 0xE9u, 0x00u,
    0x00u, 0x00u, 0x19u, 0x0Cu, 0x00u, 0x00u, 0xEAu, 0x00u, 0x00u, 0x00u, 0x1Au, 0x07u, 0x00u, 0x66u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x52u, 0x07u, 0x00u, 0x65u, 0x00u, 0x00u, 0x00u, 0x00u, 0x56u, 0x0Cu, 0x00u, 0x00u, 0xCCu, 0x00u,
    0x00u, 0x00u, 0x59u, 0x0Cu, 0x00u, 0x00u, 0xCBu, 0x00u, 0x00u, 0x00u, 0x5Au, 0x0Cu, 0x00u, 0x00u, 0xCAu, 0x00u,
    0x00u, 0x00u, 0x5Cu, 0x0Cu, 0x00u, 0x00u, 0xF8u, 0x00u, 0x00u, 0x00u, 0x5Du, 0x0Cu, 0x00u, 0x00u, 0xF9u, 0x00u,
    0x00u, 0x00u, 0x7Eu, 0x0Cu, 0x00u, 0x00u, 0xCDu, 0x00u, 0x00u, 0x00u, 0xA4u, 0x0Cu, 0x00u, 0x00u, 0xE2u, 0x00u,
    0x00u, 0x00u, 0xA6u, 0x07u, 0x00u, 0x4Bu, 0x00u, 0x00u, 0x00u, 0x00u, 0xA7u, 0x07u, 0x00u, 0x4Eu, 0x00u, 0x00u,
    0x00u, 0x00u, 0xB0u, 0x0Cu, 0x00u, 0x00u, 0xEBu, 0x00u, 0x00u, 0x00u, 0xB8u, 0x0Cu, 0x00u, 0x00u, 0xEDu, 0x00u,
    0x00u, 0x00u, 0xB9u, 0x0Cu, 0x00u, 0x00u, 0xEEu, 0x00u, 0x00u, 0x00u, 0xBAu, 0x0Cu, 0x00u, 0x00u, 0xEFu, 0x00u,
    0x00u, 0x00u, 0xE7u, 0x07u, 0x00u, 0x3Eu, 0x00u, 0x00u, 0x00u, 0x01u, 0x03u, 0x07u, 0x00u, 0x75u, 0x00u, 0x00u,
    0x00u, 0x03u, 0xF4u, 0x0Cu, 0x00u, 0x00u, 0xECu, 0x00u, 0x00u, 0x04u, 0x04u, 0x0Cu, 0x00u, 0x02u, 0x23u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x1Eu, 0x00u, 0x1Au, 0x01u, 0x03u, 0xF4u, 0x02u, 0x04u, 0x04u, 0x03u, 0x00u, 0x03u, 0x04u, 0x00u, 0x17u,
    0x05u, 0x00u, 0x04u, 0x06u, 0x00u, 0x52u, 0x07u, 0x00u, 0x13u, 0x08u, 0x00u, 0x14u, 0x09u, 0x00u, 0x15u, 0x0Au,
    0x00u, 0x16u, 0x0Bu, 0x00u, 0xB2u, 0x0Cu, 0x00u, 0xE7u, 0x0Du, 0x00u, 0x18u, 0x0Eu, 0x00u, 0x19u, 0x0Fu, 0x00u,
    0xA4u, 0x10u, 0x00u, 0xB0u, 0x11u, 0x00u, 0xA6u, 0x12u, 0x00u, 0xA7u, 0x13u, 0x03u, 0xF3u, 0x14u, 0x00u, 0x08u,
    0x15u, 0x00u, 0x09u, 0x16u, 0x00u, 0x0Au, 0x17u, 0x00u, 0x0Bu, 0x18u, 0x00u, 0x0Cu, 0x19u, 0x00u, 0x0Du, 0x1Au,
    0x00u, 0x0Eu, 0x1Bu, 0x00u, 0x0Fu, 0x1Cu, 0x00u, 0x10u, 0x1Du, 0x00u, 0x07u, 0x1Eu, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u,
};

/* ---------------- P4.1：真实 blestb 解析（机顶盒蓝牙，753 字节） ---------------- */

static void blestb_real_case(void)
{
    bledl_t d;
    ble_hid_ent_t e;
    uint16_t usage;
    bool is_consumer;

    /* 没下载前应干净地返回 false，不能读越界 */
    assert(ble_key_file_available() == false);
    assert(ble_key_file_lookup(1u, &e) == false);
    /* 默认蓝牙回退：回看 K11 按 GY/T 407 表 B.1 规范值 0x91（键盘页，不是旧歌华私有 0x41） */
    assert(hid_kbd_map_key_to_usage(11u, &usage, &is_consumer));
    assert(usage == 0x0091u && !is_consumer);

    store_blob(UPG_ST_BLESTB, real_blestb, sizeof(real_blestb));
    assert(ble_key_file_available());
    assert(ble_key_file_seq() != 0u);

    /* 用内部打开接口核对两张表的真实位置与条目数 */
    assert(bl_open(&d));
    assert(d.len == 753u);
    assert(d.hid_num == 40u);
    assert(d.no_num == 30u);
    assert(d.hid_off == 209u);          /* 60 + 148(广播参数) + 1 */
    assert(d.no_off == 594u);           /* 209 + 384(固定 48 槽) + 1 */

    /* 表 B.1 序号 -> HID：覆盖键盘页 / 消费类页 / 双字节大端三种情形 */
    assert(ble_key_file_lookup(1u, &e));       /* 电源 */
    assert(e.page == 0x07u && e.mod == 0x00u && e.usage == 0x0066u);
    assert(ble_key_file_lookup(5u, &e));       /* 确定 -> Menu */
    assert(e.page == 0x0Cu && e.usage == 0x0041u);
    assert(ble_key_file_lookup(6u, &e));       /* 返回 -> AC Back */
    assert(e.page == 0x0Cu && e.usage == 0x0224u);
    assert(ble_key_file_lookup(8u, &e));       /* 上 */
    assert(e.page == 0x07u && e.usage == 0x0052u);
    assert(ble_key_file_lookup(9u, &e));       /* 下 */
    assert(e.page == 0x07u && e.usage == 0x0051u);
    assert(ble_key_file_lookup(10u, &e));      /* 左 */
    assert(e.page == 0x07u && e.usage == 0x0050u);
    assert(ble_key_file_lookup(11u, &e));      /* 右 */
    assert(e.page == 0x07u && e.usage == 0x004Fu);
    assert(ble_key_file_lookup(14u, &e));      /* 音量+ */
    assert(e.page == 0x0Cu && e.usage == 0x00E9u);
    assert(ble_key_file_lookup(15u, &e));      /* 音量- */
    assert(e.page == 0x0Cu && e.usage == 0x00EAu);
    assert(ble_key_file_lookup(16u, &e));      /* 静音 */
    assert(e.page == 0x0Cu && e.usage == 0x00E2u);
    assert(ble_key_file_lookup(18u, &e));      /* 频道+ */
    assert(e.page == 0x07u && e.usage == 0x004Bu);
    assert(ble_key_file_lookup(19u, &e));      /* 频道- */
    assert(e.page == 0x07u && e.usage == 0x004Eu);
    assert(ble_key_file_lookup(21u, &e));      /* 数字1 */
    assert(e.page == 0x07u && e.usage == 0x001Eu);
    assert(ble_key_file_lookup(30u, &e));      /* 数字0 */
    assert(e.page == 0x07u && e.usage == 0x0027u);
    assert(ble_key_file_lookup(13u, &e));      /* 语音 */
    assert(e.page == 0x07u && e.usage == 0x003Eu);

    /* ---- P4.2：按物理键查（蓝牙发送层入口），含下载值优先的边界 ---- */
    assert(ble_key_file_lookup_phys(1u, &e));          /* KEY1 电视电源 -> 序号1 */
    assert(e.page == 0x07u && e.usage == 0x0066u);
    assert(ble_key_file_lookup_phys(3u, &e));          /* K3 确定 -> 序号5 */
    assert(e.page == 0x0Cu && e.usage == 0x0041u);
    assert(ble_key_file_lookup_phys(10u, &e));         /* K10 音量+ -> 序号14 */
    assert(e.page == 0x0Cu && e.usage == 0x00E9u);
    assert(ble_key_file_lookup_phys(7u, &e));          /* K7 音量- -> 序号15 */
    assert(e.page == 0x0Cu && e.usage == 0x00EAu);
    assert(ble_key_file_lookup_phys(23u, &e));         /* K23 机顶盒业务 -> 序号2 */
    assert(e.page == 0x0Cu && e.usage == 0x00ECu);
    assert(ble_key_file_lookup_phys(17u, &e));         /* K17 频道+ -> 序号18 */
    assert(e.page == 0x07u && e.usage == 0x004Bu);
    assert(ble_key_file_lookup_phys(13u, &e));         /* K13 主页 -> 序号4 */
    assert(e.page == 0x0Cu && e.usage == 0x0223u);
    /* K11 回看 -> 序号20，该型号 fc2hid 里没有 -> 文件查不到，发送层回退规范默认 0x91 */
    assert(ir_dl_key_no(11u) == 20u);
    assert(ble_key_file_lookup_phys(11u, &e) == false);
    assert(hid_kbd_map_key_to_usage(11u, &usage, &is_consumer));
    assert(usage == 0x0091u && !is_consumer);
    /* 新增键：K14 静音 -> 序号16；数字走表 B.1 序号21~30 */
    assert(ir_dl_key_no(14u) == 16u);
    assert(ble_key_file_lookup_phys(14u, &e));
    assert(e.page == 0x0Cu && e.usage == 0x00E2u);
    assert(ir_dl_key_no(15u) == 21u && ir_dl_key_no(29u) == 30u);
    assert(ble_key_file_lookup_phys(15u, &e));
    assert(e.page == 0x07u && e.usage == 0x001Eu);
    assert(ble_key_file_lookup_phys(29u, &e));
    assert(e.page == 0x07u && e.usage == 0x0027u);
    /* 越界与 0 号键 */
    assert(ble_key_file_lookup_phys(0u, &e) == false);
    assert(ble_key_file_lookup_phys(30u, &e) == false);

    /* fc2no 有、fc2hid 没有的序号：如实失败而不是给错值 */
    assert(ble_key_file_lookup(12u, &e) == false);
    assert(ble_key_file_lookup(20u, &e) == false);
    assert(ble_key_file_lookup(0u, &e) == false);

    /* 名字不对必须拒绝，不能把垃圾数据当键值 */
    {
        uint8_t bad[64];

        memset(bad, 0, sizeof(bad));
        bad[0] = (uint8_t)'x';
        store_blob(UPG_ST_BLESTB, bad, sizeof(bad));
        assert(ble_key_file_available() == false);
        assert(ble_key_file_lookup(1u, &e) == false);
    }
}

static void write_case(void)
{

    uint8_t blob[200];
    uint8_t out[256];
    uint16_t n;
    uint16_t i;

    for (i = 0u; i < sizeof(blob); ++i) {
        blob[i] = (uint8_t)(i * 7u + 3u);
    }

    /* 12) 正常写入 irstb：CRC 一致 → 提交，回读一致 */
    run_write("irstb", blob, 200u, 64u, false);
    n = upg_store_load(UPG_ST_IRSTB, out, sizeof(out));
    assert(n == 200u);
    assert(memcmp(out, blob, 200u) == 0);

    /* 13) 再写 irtv：A/B 轮换后 irtv 生效，压实保证了 irstb 也还在 */
    run_write("irtv", blob, 100u, 32u, false);
    n = upg_store_load(UPG_ST_IRTV, out, sizeof(out));
    assert(n == 100u);
    assert(memcmp(out, blob, 100u) == 0);
    n = upg_store_load(UPG_ST_IRSTB, out, sizeof(out));
    assert(n == 200u);
    assert(memcmp(out, blob, 200u) == 0);

    /* 14) CRC 不一致：拒绝提交，旧值保持不变 */
    blob[0] ^= 0xFFu;
    run_write("irtv", blob, 120u, 64u, true);
    n = upg_store_load(UPG_ST_IRTV, out, sizeof(out));
    assert(n == 100u);
    assert(out[0] == 0x03u);

    /* 15) 恢复出厂：两份都清掉 */
    assert(upg_store_erase_all());
    assert(upg_store_load(UPG_ST_IRTV, out, sizeof(out)) == 0u);
    assert(upg_store_load(UPG_ST_IRSTB, out, sizeof(out)) == 0u);
    /* 16) 升级标志：设置 → 任务上下文落盘 → 回读（掉电保持语义） */
    assert(upg_flag_load() == UPG_FLAG_NONE);
    {
        uint8_t fset[6] = { 0xF9u, 0x16u, 0xF5u, 0xF5u, 0xF5u, 0x00u };
        uint8_t fget[2] = { 0xF9u, 0x15u };

        s_cap_n = 0u;
        deliver(fset, sizeof(fset));
        assert(s_cap_n == 0u);            /* 回调里不发应答 */
        upg_proto_poll();
        assert(s_cap_n == 1u);
        assert(s_cap[0][1] == 0x16u && s_cap[0][2] == 0x00u);
        assert(upg_flag_load() == UPG_FLAG_VALID);

        s_cap_n = 0u;
        deliver(fget, sizeof(fget));
        assert(s_cap_n == 1u);
        assert(s_cap[0][1] == 0x15u && s_cap[0][2] == 0x00u);
        assert(s_cap[0][3] == 0xF5u && s_cap[0][4] == 0xF5u
               && s_cap[0][5] == 0xF5u && s_cap[0][6] == 0x00u);
    }
}

/* ================= 加固回归：A1 重传包补回执 / A3 写后回读 / A4 压实越界 =================
 * 现场故障形态：回执丢一次 → 主机重发同一包 → 旧固件丢弃且不回执 → 卡死 → 最后 CRC 不符报「写入失败」。
 * 这里逐条验证加固后的行为。 */
static void hardening_case(void)
{
    uint8_t blob[200];
    uint8_t req[19];
    uint8_t pkt[4 + 128];
    uint8_t out[256];
    uint16_t n;
    uint16_t i;

    for (i = 0u; i < sizeof(blob); ++i) {
        blob[i] = (uint8_t)(i * 11u + 5u);
    }

    /* 17) A1：回执丢失后主机重传同一包，必须补回 0x18，且不重复写入 */
    s_cap_n = 0u;
    build_write_start(req, 64u, "irtv", 200u);
    deliver(req, 19u);
    upg_proto_poll();
    assert(s_cap_n == 1u && s_cap[0][1] == 0x12u);

    /* 第 0 包正常 */
    pkt[0] = 0xF9u; pkt[1] = 0x14u; pkt[2] = 0u; pkt[3] = 64u;
    memcpy(pkt + 4, blob, 64u);
    s_cap_n = 0u;
    deliver(pkt, 4u + 64u);
    upg_proto_poll();
    assert(s_cap_n >= 1u && s_cap[0][1] == 0x18u && s_cap[0][2] == 0u);

    /* 主机没收到回执，重发第 0 包：只补回执，wr_expect 不前进、数据不重写 */
    s_cap_n = 0u;
    deliver(pkt, 4u + 64u);
    assert(s_cap_n == 1u);                       /* 回调里直接补发，等 poll 都不用 */
    assert(s_cap[0][1] == 0x18u && s_cap[0][2] == 0u && s_cap[0][3] == 64u);
    assert(upg_ws()->st.wr_expect == 1u);        /* 没有因为重传而多计一包 */

    /* 第 1 包照常接受，证明重传没有把状态机带偏 */
    pkt[2] = 1u;
    memcpy(pkt + 4, blob + 64, 64u);
    s_cap_n = 0u;
    deliver(pkt, 4u + 64u);
    upg_proto_poll();
    assert(s_cap_n >= 1u && s_cap[0][1] == 0x18u && s_cap[0][2] == 1u);

    /* 收尾并提交，读回校验数据完整（重传没有写重、也没有漏写） */
    pkt[2] = 2u; pkt[3] = 72u;
    memcpy(pkt + 4, blob + 128, 72u);
    s_cap_n = 0u;
    deliver(pkt, 4u + 72u);
    upg_proto_poll();
    assert(s_cap_n >= 1u && s_cap[0][1] == 0x18u && s_cap[0][2] == 2u);
    {
        uint16_t crc = 0u;
        unsigned note_before = task_keyscan_irtv_note_stub;

        crc = upg_crc16(blob, 200u, crc);
        req[0] = 0xF9u; req[1] = 0x13u;
        req[2] = (uint8_t)(crc >> 8); req[3] = (uint8_t)crc;
        s_cap_n = 0u;
        deliver(req, 4u);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][1] == 0x13u && s_cap[0][2] == 0x00u);
        /* irtv 真正提交成功才通知 task_keyscan 进入本次上电的 tv_only 临时改道 */
        assert(task_keyscan_irtv_note_stub == note_before + 1u);
    }
    n = upg_store_load(UPG_ST_IRTV, out, sizeof(out));
    assert(n == 200u && memcmp(out, blob, 200u) == 0);

    /* 17b) 2026-12-17 安卓实测：0x14 会在同一批 BLE 事件里连发多包，中间没有任务
     *      轮询。deliver 之间不调 upg_proto_poll()，两包都必须收下并各回 0x18；
     *      旧实现（wr_expect 只在轮询里推进）第 2 包起被判包序错 → 错误码 5。 */
    {
        uint8_t blob2[200];
        uint16_t crc = 0u;

        for (i = 0u; i < sizeof(blob2); ++i) {
            blob2[i] = (uint8_t)(i * 7u + 3u);
        }
        s_cap_n = 0u;
        task_keyscan_upg_err_stub = 0xFFu;
        build_write_start(req, 64u, "irstb", 200u);
        deliver(req, 19u);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][1] == 0x12u && s_cap[0][2] == 0x00u);
        assert(task_keyscan_upg_err_stub == 0u);      /* 新写开始即清零 */

        s_cap_n = 0u;
        pkt[0] = 0xF9u; pkt[1] = 0x14u; pkt[2] = 0u; pkt[3] = 64u;
        memcpy(pkt + 4, blob2, 64u);
        deliver(pkt, 4u + 64u);                  /* 第 0 包：不 poll */
        pkt[2] = 1u;
        memcpy(pkt + 4, blob2 + 64, 64u);
        deliver(pkt, 4u + 64u);                  /* 第 1 包紧跟着来：不 poll */
        assert(s_cap_n == 2u);                   /* 两包各回了一帧 0x18 */
        assert(s_cap[0][1] == 0x18u && s_cap[0][2] == 0u);
        assert(s_cap[1][1] == 0x18u && s_cap[1][2] == 1u);
        assert(task_keyscan_upg_err_stub == 0u);      /* 没有触发包序错 */

        pkt[2] = 2u; pkt[3] = 72u;
        memcpy(pkt + 4, blob2 + 128, 72u);
        deliver(pkt, 4u + 72u);                  /* 最后一包：0x18 + FA 14 00 00 */
        assert(s_cap_n == 4u);
        assert(s_cap[2][1] == 0x18u && s_cap[2][2] == 2u);
        assert(s_cap[3][0] == 0xFAu && s_cap[3][1] == 0x14u
               && s_cap[3][2] == 0u && s_cap[3][3] == 0u);

        crc = upg_crc16(blob2, 200u, crc);
        req[0] = 0xF9u; req[1] = 0x13u;
        req[2] = (uint8_t)(crc >> 8); req[3] = (uint8_t)crc;
        s_cap_n = 0u;
        { unsigned note_before = task_keyscan_irtv_note_stub;
        deliver(req, 4u);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][1] == 0x13u && s_cap[0][2] == 0x00u);
        /* 写 irstb 不应触发 tv_only 改道 */
        assert(task_keyscan_irtv_note_stub == note_before); }
        n = upg_store_load(UPG_ST_IRSTB, out, sizeof(out));
        assert(n == 200u && memcmp(out, blob2, 200u) == 0);
    }

    /* 18) A3：Flash 写后回读不一致必须立刻失败（这里用只写不生效的桩模拟磨损扇区） */
    assert(upg_store_erase_all());
    {
        upg_store_wr_t w;
        uint32_t addr = 0u;
        uint8_t chunk[64];

        memset(chunk, 0xA5, sizeof(chunk));
        memset(&w, 0, sizeof(w));
        assert(upg_store_begin(&w, UPG_ST_IRSTB, 64u, &addr));
        s_fail_read_after_write = 1;             /* 下一次读返回全 0 */
        assert(upg_store_write(&w, chunk, 64u) == false);
        s_fail_read_after_write = 0;
        upg_store_abort(&w);
        assert(upg_store_load(UPG_ST_IRSTB, out, sizeof(out)) == 0u);
    }

    /* 19) A4：压实超过扇区容量时拒绝，不得写穿到下一个扇区 */
    {
        /* 每份占 align4(12+2000+2)=2016B：两份 4048B 装得下，第三份必然装不下 */
        uint8_t big[2000];
        uint8_t big_out[2000];
        uint32_t addr = 0u;
        upg_store_wr_t w;

        memset(big, 0x5A, sizeof(big));
        /* 先塞两份大记录，第三份时压实必然装不下 */
        memset(&w, 0, sizeof(w));
        assert(upg_store_begin(&w, UPG_ST_IRTV, (uint16_t)sizeof(big), &addr));
        assert(upg_store_write(&w, big, (uint16_t)sizeof(big)));
        assert(upg_store_commit(&w, upg_crc16(big, (uint16_t)sizeof(big), 0u)));
        memset(&w, 0, sizeof(w));
        assert(upg_store_begin(&w, UPG_ST_BLETV, (uint16_t)sizeof(big), &addr));
        assert(upg_store_write(&w, big, (uint16_t)sizeof(big)));
        assert(upg_store_commit(&w, upg_crc16(big, (uint16_t)sizeof(big), 0u)));
        /* 第 3 份要压实前两份（4048B）→ 装不下，必须拒绝而不是写穿 */
        memset(&w, 0, sizeof(w));
        assert(upg_store_begin(&w, UPG_ST_BLESTB, (uint16_t)sizeof(big), &addr) == false);
        assert(w.busy == 0u);
        /* 旧数据必须仍然可读（拒绝不影响已生效份），且没被写穿破坏 */
        assert(upg_store_load(UPG_ST_IRTV, big_out, sizeof(big_out)) == (uint16_t)sizeof(big));
        assert(memcmp(big_out, big, sizeof(big)) == 0);
        assert(upg_store_load(UPG_ST_BLETV, big_out, sizeof(big_out)) == (uint16_t)sizeof(big));
        assert(memcmp(big_out, big, sizeof(big)) == 0);
    }

    assert(upg_store_erase_all());
}

/* ================= 失败码回归：LED 闪灯用的错误码必须与实际失败分支一致 ================= */
static void err_code_case(void)
{
    uint8_t blob[200];
    uint8_t req[19];
    uint8_t pkt[4 + 128];
    uint16_t i;

    for (i = 0u; i < sizeof(blob); ++i) {
        blob[i] = (uint8_t)(i * 13u + 7u);
    }

    /* 20) 包序跳号 → UPG_ERR_PKT_SEQ(5) */
    s_cap_n = 0u;
    task_keyscan_upg_err_stub = 0xFFu;
    build_write_start(req, 64u, "irstb", 200u);
    deliver(req, 19u);
    upg_proto_poll();
    assert(task_keyscan_upg_err_stub == 0u);      /* 新写开始即清零 */

    pkt[0] = 0xF9u; pkt[1] = 0x14u; pkt[2] = 5u; pkt[3] = 64u;   /* 期望 0，给 5 */
    memcpy(pkt + 4, blob, 64u);
    deliver(pkt, 4u + 64u);
    assert(task_keyscan_upg_err_stub == 5u);      /* UPG_ERR_PKT_SEQ */

    /* 收尾当前会话，否则下一轮 0x12 会被判 BUSY */
    s_now += (uint32_t)(UPG_SESSION_IDLE_MS + 1000u);
    upg_proto_poll();
    assert(upg_session_busy() == false);

    /* 21) CRC 不符 → UPG_ERR_CRC_MISMATCH(6) */
    {
        uint16_t crc = upg_crc16(blob, 200u, 0u);

        s_cap_n = 0u;
        build_write_start(req, 64u, "irstb", 200u);
        deliver(req, 19u);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][1] == 0x12u && s_cap[0][2] == 0x00u);
        /* 200B 分 4 包（64/64/64/8）全收下 */
        {
            uint16_t off = 0u;
            uint8_t seq = 0u;

            while (off < 200u) {
                uint16_t n = (uint16_t)(200u - off);

                if (n > 64u) {
                    n = 64u;
                }
                pkt[0] = 0xF9u; pkt[1] = 0x14u;
                pkt[2] = seq; pkt[3] = (uint8_t)n;
                memcpy(pkt + 4, blob + off, n);
                s_cap_n = 0u;
                deliver(pkt, (uint16_t)(4u + n));
                upg_proto_poll();
                assert(s_cap_n >= 1u && s_cap[0][1] == 0x18u);
                off = (uint16_t)(off + n);
                ++seq;
            }
        }
        /* 故意把 CRC1 改错 1 位 */
        crc = (uint16_t)(crc ^ 0x5A5Au);
        req[0] = 0xF9u; req[1] = 0x13u;
        req[2] = (uint8_t)(crc >> 8); req[3] = (uint8_t)crc;
        s_cap_n = 0u;
        deliver(req, 4u);
        upg_proto_poll();
        assert(task_keyscan_upg_err_stub == 6u);      /* UPG_ERR_CRC_MISMATCH */
    }

    /* 22) 正常下载不得留下任何错误码 */
    s_now += (uint32_t)(UPG_SESSION_IDLE_MS + 1000u);
    upg_proto_poll();
    assert(upg_session_busy() == false);
    {
        uint16_t crc = 0u;
        uint16_t off = 0u;
        uint8_t seq = 0u;

        s_cap_n = 0u;
        build_write_start(req, 64u, "irstb", 200u);
        deliver(req, 19u);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][1] == 0x12u && s_cap[0][2] == 0x00u);
        while (off < 200u) {
            uint16_t n = (uint16_t)(200u - off);

            if (n > 64u) {
                n = 64u;
            }
            pkt[0] = 0xF9u; pkt[1] = 0x14u;
            pkt[2] = seq; pkt[3] = (uint8_t)n;
            memcpy(pkt + 4, blob + off, n);
            s_cap_n = 0u;
            deliver(pkt, (uint16_t)(4u + n));
            upg_proto_poll();
            crc = upg_crc16(pkt + 4, n, crc);
            off = (uint16_t)(off + n);
            ++seq;
        }
        req[0] = 0xF9u; req[1] = 0x13u;
        req[2] = (uint8_t)(crc >> 8); req[3] = (uint8_t)crc;
        s_cap_n = 0u;
        deliver(req, 4u);
        upg_proto_poll();
        assert(task_keyscan_upg_err_stub == 0u);
    }

    /* 23) 写盘途中掉线 → UPG_ERR_SESSION_LOST(9) */
    s_now += (uint32_t)(UPG_SESSION_IDLE_MS + 1000u);
    upg_proto_poll();
    s_cap_n = 0u;
    build_write_start(req, 64u, "irstb", 200u);
    deliver(req, 19u);
    upg_proto_poll();
    pkt[0] = 0xF9u; pkt[1] = 0x14u; pkt[2] = 0u; pkt[3] = 64u;
    memcpy(pkt + 4, blob, 64u);
    deliver(pkt, 4u + 64u);
    upg_proto_poll();
    s_peer_connected = 0;                          /* 第 2 包前断链 */
    upg_proto_poll();
    assert(task_keyscan_upg_err_stub == 9u);      /* UPG_ERR_SESSION_LOST */
    assert(upg_session_busy() == false);
    s_peer_connected = 1;
    s_cccd_on = 1u;                                /* 断链清过订阅，后续用例要恢复 */

    assert(upg_store_erase_all());
}

int main(void)
{
    uint8_t req[11];
    uint8_t chal[52];
    static const char rel0_expect[] = "idcode:UCREMOTE202406060001240601"
                                      "\0\0\0\0\0\0\n";

    upg_proto_init();
    s_now = 1000u;

    /* 0) 控制目标出厂默认：未配置(擦除态)必须为 2“电视电源+机顶盒”单控；
     *    APP 写入 1 后掉电保持双控，恢复写 2 仍可正确读回。 */
    memset(s_ctrlsec, 0xFF, sizeof(s_ctrlsec));
    assert(CTRL_CFG_DEFAULT == CTRL_TARGET_TV_PWR_STB);
    assert(upg_ctrl_target_load() == CTRL_TARGET_TV_PWR_STB);
    assert(upg_ctrl_target_save(CTRL_TARGET_TV_STB));
    assert(upg_ctrl_target_load() == CTRL_TARGET_TV_STB);
    assert(upg_ctrl_target_save(CTRL_TARGET_TV_PWR_STB));
    assert(upg_ctrl_target_load() == CTRL_TARGET_TV_PWR_STB);

    /* 1) 对端订阅 → 发一次认证挑战帧 FA 20 00（52 字节）。
     * APP 靠这条帧判断服务就绪，没收到连 usr1 都不读（信息显示"无"）。 */
    upg_proto_on_link_ready();
    assert(s_cap_n == 0u);                 /* 回调里只置标志，不发帧 */
    upg_proto_poll();
    assert(s_cap_n == 1u);
    assert(s_cap_len[0] == 52u);
    assert(s_cap[0][0] == 0xFAu && s_cap[0][1] == 0x20u && s_cap[0][2] == 0x00u);
    assert(s_cap[0][3] == 0u);             /* key_index = 0 */
    assert(memcmp(s_cap[0] + 20, "UCREMOTE202406060001240601", 26) == 0);  /* 帧内携带 idcode */

    /* 1b) 同一会话内重复订阅不得重发：否则 APP 收到多个不同随机数会反复
     * 重订阅，重试到第 3 次后降级为只读 usr1 就退出（下载卡 0%）。 */
    s_cap_n = 0u;
    upg_proto_on_link_ready();
    upg_proto_poll();
    assert(s_cap_n == 0u);

    /* 1c) 安卓手机可能在 onDescriptorWrite 之前把这一帧丢掉、APP 停在扫描页：
     * 3 秒内没收到任何帧时把同一帧原样重发一次（rand 不变），且只重发一次。 */
    memcpy(chal, s_cap[0], sizeof(chal));
    s_cap_n = 0u;
    s_now += (UPG_AUTH_RETRY_MS - 1u);
    upg_proto_poll();
    assert(s_cap_n == 0u);                 /* 差 1 ms 不重发 */
    s_now += 1u;
    upg_proto_poll();
    assert(s_cap_n == 1u && s_cap_len[0] == 52u);
    assert(memcmp(s_cap[0], chal, sizeof(chal)) == 0);   /* 同一 rand，不是新挑战 */
    s_now += (UPG_AUTH_RETRY_MS + 1000u);
    upg_proto_poll();
    assert(s_cap_n == 1u);                 /* 只重发一次 */

    /* 2) 读 rel0：立刻回 FA 11，总长 40 */
    s_cap_n = 0u;
    build_read_req(req, "rel0");
    deliver(req, 11u);
    assert(s_cap_n == 1u);
    expect_read_ready(0u, 40u);

    /* 3) 下一次 poll 发数据包：FA 14 00 28 + 40 字节 */
    upg_proto_poll();
    assert(s_cap_n == 2u);
    assert(s_cap[1][0] == 0xFAu && s_cap[1][1] == 0x14u);
    assert(s_cap[1][2] == 0u && s_cap[1][3] == 40u);
    assert(s_cap_len[1] == 44u);
    assert(memcmp(s_cap[1] + 4, rel0_expect, 40u) == 0);

    /* 4) 再下一次 poll 发终止帧 FA 14 00 00 */
    upg_proto_poll();
    assert(s_cap_n == 3u);
    assert(s_cap[2][0] == 0xFAu && s_cap[2][1] == 0x14u);
    assert(s_cap[2][2] == 0u && s_cap[2][3] == 0u);
    assert(s_cap_len[2] == 4u);

    /* 5) 终止后不再有输出 */
    upg_proto_poll();
    assert(s_cap_n == 3u);

    /* 5b) 期间收到过帧（第 2 步的读请求）就不再重发挑战：io 已被那一帧覆盖 */
    s_cap_n = 0u;
    s_now += (UPG_AUTH_RETRY_MS + 500u);
    upg_proto_poll();
    assert(s_cap_n == 0u);

    /* 6) 读 usr1：总长 72，正文（跳过 4 字节帧头后的 2B CRC + 2B 长度）以 fw:02020000 开头 */
    s_cap_n = 0u;
    build_read_req(req, "usr1");
    deliver(req, 11u);
    expect_read_ready(0u, 72u);
    upg_proto_poll();
    assert(s_cap_n == 2u);
    assert(s_cap[1][3] == 72u);
    assert(memcmp(s_cap[1] + 8, "fw:02020000\n", 12u) == 0);
    /* 4 字节头之后的正文长度字段应与总长一致 */
    {
        uint16_t body = (uint16_t)((s_cap[1][6] << 8) | s_cap[1][7]);
        assert(body == 68u);
    }
    upg_proto_poll();
    assert(s_cap_n == 3u && s_cap[2][3] == 0u);

    /* 6b) 下载过 usr1 后回读：fw: 必须强制同步成编译期版本，
     *     其余字段（品牌型号 id、各键值文件版本）保留 APP 写入的值。 */
    {
        static const char body[] = "fw:01000100\ntbi:1508\ntmi:1103\nsbi:2312\nsmi:1008\n"
                                   "irtv:alpha-v1.0.101\nirstb:alpha-v1.0.101\nbletv:0\nblestb:alpha-v1.0.101\n";
        uint8_t blob[200];
        uint16_t blen = (uint16_t)(sizeof(body) - 1u);
        uint16_t bcrc = upg_crc16((const uint8_t *)body, blen, 0u);
        uint8_t guard = 0u;

        blob[0] = (uint8_t)(bcrc >> 8);
        blob[1] = (uint8_t)(bcrc & 0xFFu);
        blob[2] = (uint8_t)(blen >> 8);
        blob[3] = (uint8_t)(blen & 0xFFu);
        memcpy(blob + 4u, body, blen);
        run_write("usr1", blob, (uint16_t)(4u + blen), 64u, false);

        s_cap_n = 0u;
        build_read_req(req, "usr1");
        deliver(req, 11u);
        assert(s_cap_n == 1u);                       /* FA 11 响应 */
        upg_proto_poll();
        assert(s_cap_n == 2u);                       /* 第 1 个数据包 */
        assert(s_cap[1][1] == 0x14u);
        /* 数据包从 s_cap[1]+4 起是 usr1 内容：CRC(2)+len(2)+文本 */
        assert(memcmp(s_cap[1] + 8, "fw:02020000\n", 12u) == 0);   /* fw 已同步 */
        assert(memcmp(s_cap[1] + 20, "tbi:1508\n", 9u) == 0);      /* 其余字段保留 */
        /* 版本串等长替换，正文长度不变 */
        assert((uint16_t)((s_cap[1][6] << 8) | s_cap[1][7]) == blen);

        /* 把读流程收尾，避免影响后续用例 */
        while (s_cap_n < CAP_MAX && guard++ < 8u) {
            upg_proto_poll();
            if (s_cap[s_cap_n - 1u][1] == 0x14u && s_cap[s_cap_n - 1u][3] == 0u) {
                break;                               /* 终止帧 FA 14 00 00 */
            }
        }
    }

    /* 6c) APP 用 "\0\n" 作行尾且版本串长度不同：替换后 0x00 必须保留，
     *     否则回读总长比写入少 1 字节，APP 据此判定信息无效（首次连接显示"无"）。 */
    {
        static const uint8_t body[] = "fw:03\0\ntbi:1508\0\ntv:1\0\n";
        uint8_t blob[200];
        uint16_t blen = (uint16_t)(sizeof(body) - 1u);
        uint16_t bcrc = upg_crc16(body, blen, 0u);

        blob[0] = (uint8_t)(bcrc >> 8);
        blob[1] = (uint8_t)(bcrc & 0xFFu);
        blob[2] = (uint8_t)(blen >> 8);
        blob[3] = (uint8_t)(blen & 0xFFu);
        memcpy(blob + 4u, body, blen);
        run_write("usr1", blob, (uint16_t)(4u + blen), 64u, false);

        s_cap_n = 0u;
        build_read_req(req, "usr1");
        deliver(req, 11u);
        assert(s_cap_n == 1u);
        expect_read_ready(0u, (uint16_t)(blen + 10u));  /* "03" → "02020000" 正文增长 6 字节 */
        upg_proto_poll();
        assert(s_cap_n == 2u);
        assert(s_cap[1][1] == 0x14u);
        assert((uint16_t)((s_cap[1][6] << 8) | s_cap[1][7]) == (uint16_t)(blen + 6u));
        /* 数据包 +4 起：CRC(2)+len(2)+文本 */
        assert(memcmp(s_cap[1] + 8, "fw:02020000", 11u) == 0);
        assert(s_cap[1][19] == 0x00u && s_cap[1][20] == (uint8_t)'\n');   /* 行尾完整 */
        assert(memcmp(s_cap[1] + 21, "tbi:1508", 8u) == 0);              /* 后续字段保留 */
        upg_proto_poll();
        assert(s_cap_n == 3u && s_cap[2][3] == 0u);                      /* 终止帧 */

        assert(upg_store_erase_all());
    }

    /* 7) 通知发送失败时不得推进偏移，下一轮重发同一序号 */
    s_cap_n = 0u;
    build_read_req(req, "rel0");
    deliver(req, 11u);
    assert(s_cap_n == 1u);
    s_fail_next = 1;
    upg_proto_poll();                      /* 本轮发送失败 */
    assert(s_cap_n == 1u);
    upg_proto_poll();                      /* 下一轮重试 */
    assert(s_cap_n == 2u);
    assert(s_cap[1][2] == 0u);             /* 序号仍为 0，没有跳号 */
    assert(s_cap[1][3] == 40u);

    /* 8) 未订阅时 notify 直接失败，不应产生帧 */
    upg_proto_poll();
    s_cap_n = 0u;
    build_read_req(req, "irtv");           /* 写入型，读取应回 F2 */
    deliver(req, 11u);
    assert(s_cap_n == 1u);
    assert(s_cap[0][1] == 0x11u && s_cap[0][2] == 0xF2u);

    /* 9) 断连：poll 应结束会话并恢复广播 */
    s_cap_n = 0u;
    s_peer_connected = 0;
    upg_proto_poll();
    assert(upg_session_busy() == false);
    assert(s_adv_restart == 1u);
    assert(s_cap_n == 0u);

    /* 10) 会话中途被 OTA 接管：收尾时不得再恢复广播（独占资源已归 OTA） */
    s_peer_connected = 1;
    s_cccd_on = 1u;                        /* 模拟重连后重新订阅 */
    s_adv_restart = 0u;
    s_cap_n = 0u;
    upg_proto_on_link_ready();
    assert(upg_session_busy() == true);
    upg_proto_poll();                      /* 任务上下文首次 poll：取独占资源并发一次认证帧 */
    assert(s_cap_n == 1u);
    s_ota_busy = 1u;                       /* OTA 接管 */
    s_peer_connected = 0;                  /* 同时断连，触发 UPG 收尾 */
    upg_proto_poll();
    assert(upg_session_busy() == false);
    assert(s_adv_restart == 0u);           /* 未恢复广播 */
    s_ota_busy = 0u;

    /* 11) 会话超时结束后再来一帧读：新会话必须照常产出 FA 11 + 数据包
     *     （订阅状态由 ATT 层持有、不随会话重建清零，这里校验流程侧不被清坏） */
    s_peer_connected = 1;
    s_cccd_on = 1u;
    s_adv_restart = 0u;
    s_cap_n = 0u;
    build_read_req(req, "rel0");
    deliver(req, 11u);
    upg_proto_poll();
    upg_proto_poll();
    assert(s_cap_n == 3u);
    expect_read_ready(0u, 40u);
    assert(s_cap[1][1] == 0x14u && s_cap_len[1] == 44u);
    assert(s_cap[2][1] == 0x14u && s_cap_len[2] == 4u);
    /* 让会话按超时结束，模拟手机端长时间不操作（超时值随调试开关变化） */
    s_now += (uint32_t)(UPG_SESSION_IDLE_MS + 1000u);
    upg_proto_poll();
    assert(upg_session_busy() == false);

    /* ================= P2：写入链路 + A/B 覆盖层 ================= */
    write_case();

    /* ================= 加固回归：重传补回执 / 写后回读 / 压实越界 ================= */
    hardening_case();

    /* ================= 失败码回归：LED 闪灯码与失败分支一致 ================= */
    err_code_case();

    /* ================= P3.1：ETV 解析 ================= */
    etv_case();

    /* ================= P3.3：下载层发码 ================= */
    dl_case();

    /* ================= P3.4：真实样本回归 ================= */
    etv_real_case();

    /* ================= P3.5：真实 irstb 回归 ================= */
    irstb_real_case();

    /* ================= P4.1：真实 blestb 解析 ================= */
    blestb_real_case();

    /* 12) 0x22 控制目标独立下发：回 FA 22 00 后立即收尾会话，
     *     否则 APP 仍连接时 upg_session_busy() 会挡住按键红外。 */
    {
        uint8_t cfg[5];
        s_peer_connected = 1;
        s_cccd_on = 1u;
        s_adv_restart = 0u;
        s_cap_n = 0u;
        task_keyscan_ctrl_target_stub = 0u;
        cfg[0] = 0xF9u; cfg[1] = 0x22u; cfg[2] = 0x01u;
        cfg[3] = 0x01u; cfg[4] = 0x02u;
        deliver(cfg, 5u);
        assert(upg_session_busy() == true);
        upg_proto_poll();
        assert(s_cap_n == 1u && s_cap[0][0] == 0xFAu &&
               s_cap[0][1] == 0x22u && s_cap[0][2] == 0x00u);
        assert(task_keyscan_ctrl_target_stub == 2u);
        assert(upg_session_busy() == false);
    }

    /* ================= P3.2：PW/BP 波形 ================= */
    encode_case();

    puts("UPG flow: subscribe sends one auth challenge (repeat suppressed, same frame resent once after 3s without any frame), rel0 total=40 + 44B packet + terminator, "
         "usr1 total=72 with body len 68, retry keeps seq, irtv->F2, "
         "disconnect restores adv, OTA takeover keeps adv untouched, "
         "read after idle timeout still delivers, "
         "write irstb commit + crc reject + A/B rotate, "
         "dup packet re-ack without double write, write-verify rejects worn sector, "
         "compaction overflow refused instead of spilling into next sector, "
         "LED error codes 5/6/9 match their failure branches, "
         "flag persist, ETV parse (header/table/key/carrier), encode PW/BP waveform, download-layer send PASS");
    return 0;
}
