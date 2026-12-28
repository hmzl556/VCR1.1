#include "app_gatt_safe.h"
#include <string.h>
#include "ble_rc_svc.h"
#include "ble_gap.h"
#include "pm_state.h"
#include "gatt.h"
#include "co_printf.h"
#include "log_level.h"
#include "rc_trans_assembly.h"
#include "rc_cat1_bridge.h"
#include "remote_reports.h"

static gatt_svc_t s_rc_svc;
static gatt_chr_t s_chr_status;
static gatt_chr_t s_chr_key_notify;
static uint8_t s_rc_cccd_subscribed;  /* 本连接会话内 STB 是否写过 RC CCCD (断连清零) */

static uint8_t     s_rc_read[RC_READ_LEN];
static rc_status_t s_rc_status;
static rc_conf_t   s_rc_conf;
static uint8_t     s_rc_conf_valid;   /* 当前绑定的有效 CONF (普通断连保留，清绑定时作废) */
static uint8_t     s_rc_conf_session; /* 本连接会话内是否已应用有效 CONF (断连清零) */
static peer_t      s_rc_peer;

/* GY/T 407-2024 表 A.1 通用遥控终端（遥控器侧）会话状态，断连清零。
 * a076 欠压状态为规范“宜支持”项，本固件不注册，仅保留 a083 延迟解配标志。 */
#define RC_RT_FLAG_UNPAIR       0x08u   /* a083 写 1 后待主循环执行解配 */

static uint8_t    s_rt_flags;

typedef struct {
    const uint8_t *data;
    uint8_t len;
} rc_rt_ro_info_t;

//表 A.1 基本信息默认值
static const uint8_t s_rt_a001_value[2] = {0x01u, 0x00u}; /* 通用遥控终端版本 = 1 */
static const uint8_t s_rt_a002_value[2] = {0x01u, 0x00u}; /* 设备类型 = 1 遥控器 */
static const uint8_t s_rt_a003_value[16] = {'X','H','K'};
static const uint8_t s_rt_a004_value[] = {
    0xE9u, 0x80u, 0x9Au, 0xE7u, 0x94u, 0xA8u, 0xE9u, 0x81u, 0xA5u, 0xE6u, 0x8Eu, 0xA7u, 0xE5u, 0x99u, 0xA8u
};/* 通用遥控器 */
static const uint8_t s_rt_a005_default[] = {
    0xE9u, 0x80u, 0x9Au, 0xE7u, 0x94u, 0xA8u, 0xE9u, 0x81u, 0xA5u, 0xE6u, 0x8Eu, 0xA7u, 0xE5u, 0x99u, 0xA8u
};/* 通用遥控器 */

static const rc_rt_ro_info_t s_rt_info_a001 = {s_rt_a001_value, sizeof(s_rt_a001_value)};
static const rc_rt_ro_info_t s_rt_info_a002 = {s_rt_a002_value, sizeof(s_rt_a002_value)};
static const rc_rt_ro_info_t s_rt_info_a003 = {s_rt_a003_value, sizeof(s_rt_a003_value)};
static const rc_rt_ro_info_t s_rt_info_a004 = {s_rt_a004_value, (uint8_t)sizeof(s_rt_a004_value)};
static const rc_rt_ro_info_t s_rt_info_a006 = {(const uint8_t *)RC_READ_VAL_DEVICE_SW_VERSION,
                                               (uint8_t)(sizeof(RC_READ_VAL_DEVICE_SW_VERSION) - 1u)};
static const rc_rt_ro_info_t s_rt_info_a007 = {(const uint8_t *)RC_READ_VAL_DEVICE_HW_VERSION,
                                               (uint8_t)(sizeof(RC_READ_VAL_DEVICE_HW_VERSION) - 1u)};

/**
 * @brief  从大端字节流读取 Uint16
 */
static uint16_t rc_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

/**
 * @brief  将 RC-STATUS.State 转为可读字符串（串口调试用）
 */
static const char *rc_state_name(uint8_t state)
{
    switch (state)
    {
    case RC_STATE_IDLE:  return "IDLE";
    case RC_STATE_READY: return "READY";
    case RC_STATE_BUSY:  return "BUSY";
    case RC_STATE_DONE:  return "DONE";
    case RC_STATE_ERROR: return "ERROR";
    default:             return "?";
    }
}

/**
 * @brief  将 RC-STATUS.Result 转为可读字符串（串口调试用）
 */
static const char *rc_result_name(uint8_t result)
{
    switch (result)
    {
    case RC_RESULT_NONE:         return "NONE";
    case RC_RESULT_OK:           return "OK";
    case RC_RESULT_CRC_ERROR:    return "CRC_ERROR";
    case RC_RESULT_LEN_ERROR:    return "LEN_ERROR";
    case RC_RESULT_PARAM_ERROR:  return "PARAM_ERROR";
    case RC_RESULT_DUPLICATE:    return "DUPLICATE";
    case RC_RESULT_BUSY_REJECT:  return "BUSY_REJECT";
    case RC_RESULT_NET_ERROR:    return "NET_ERROR";
    default:                     return "?";
    }
}

/**
 * @brief  RC-STATUS 推送前打印各字段及 14 字节原始载荷（MD §3.4）
 * @param  indicate  0=Notify 推送, 1=Indicate 推送（日志标签区分）
 */
static void rc_status_log_notify(const rc_status_t *st, const uint8_t buf[RC_STATUS_LEN], int indicate)
{
    if (LOG_ON(2)) {
    co_printf("\r\n[RC   ] STATUS %s: State = %s(0x%02X) Result = %s(0x%02X) Retry = %u Rsv = 0x%02X PackIndex = 0x%08X CloudPolicy = %02X %02X %02X %02X %02X %02X\r\n",
              indicate ? "Indicate" : "Notify",
              rc_state_name(st->state), (unsigned)st->state,
              rc_result_name(st->result), (unsigned)st->result,
              (unsigned)st->retry_count, (unsigned)st->reserved1,
              (unsigned)st->pack_index,
              (unsigned)st->cloud_policy[0], (unsigned)st->cloud_policy[1],
              (unsigned)st->cloud_policy[2], (unsigned)st->cloud_policy[3],
              (unsigned)st->cloud_policy[4], (unsigned)st->cloud_policy[5]);
    co_printf("[RC   ] STATUS raw: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\r\n",
              (unsigned)buf[0], (unsigned)buf[1], (unsigned)buf[2], (unsigned)buf[3],
              (unsigned)buf[4], (unsigned)buf[5], (unsigned)buf[6], (unsigned)buf[7],
              (unsigned)buf[8], (unsigned)buf[9], (unsigned)buf[10], (unsigned)buf[11],
              (unsigned)buf[12], (unsigned)buf[13]);
    }
}

/**
 * @brief  将 RC-STATUS 结构体序列化为 14 字节大端格式
 */
static void rc_status_to_bytes(const rc_status_t *st, uint8_t out[RC_STATUS_LEN])
{
    out[0] = st->state;
    out[1] = st->result;
    out[2] = st->retry_count;
    out[3] = st->reserved1;
    out[4] = (uint8_t)(st->pack_index >> 24);
    out[5] = (uint8_t)(st->pack_index >> 16);
    out[6] = (uint8_t)(st->pack_index >> 8);
    out[7] = (uint8_t)(st->pack_index);
    memcpy(out + 8, st->cloud_policy, 6u);
}

/**
 * @brief  填充 RC-READ 61 字节静态设备信息（MD §3.1 字段表）
 */
static void rc_read_build(void)
{
    memset(s_rc_read, 0, sizeof(s_rc_read));
    memcpy(s_rc_read + RC_READ_OFF_DEVICE_ID,                    RC_READ_VAL_DEVICE_ID,                    RC_READ_LEN_DEVICE_ID);
    memcpy(s_rc_read + RC_READ_OFF_DEVICE_REGION_ID,             RC_READ_VAL_DEVICE_REGION_ID,             RC_READ_LEN_DEVICE_REGION_ID);
    memcpy(s_rc_read + RC_READ_OFF_USER_ID,                      RC_READ_VAL_USER_ID,                      RC_READ_LEN_USER_ID);
    s_rc_read[RC_READ_OFF_DEVICE_MODEL]                = RC_READ_VAL_DEVICE_MODEL;               // DeviceModel:               0x01=语音遥控器, 0x02=4G 模块
    memcpy(s_rc_read + RC_READ_OFF_DEVICE_SW_VERSION,            RC_READ_VAL_DEVICE_SW_VERSION,            RC_READ_LEN_DEVICE_SW_VERSION);
    s_rc_read[RC_READ_OFF_DEVICE_STATUS]               = RC_READ_VAL_DEVICE_STATUS;              // DeviceStatus:              0x00=正常, 0x01=失效, 0x02=未知
    memcpy(s_rc_read + RC_READ_OFF_DEVICE_ACTIVE_TIME,           RC_READ_VAL_DEVICE_ACTIVE_TIME,           RC_READ_LEN_DEVICE_ACTIVE_TIME);
    memcpy(s_rc_read + RC_READ_OFF_DEVICE_INACTIVE_TIME,         RC_READ_VAL_DEVICE_INACTIVE_TIME,         RC_READ_LEN_DEVICE_INACTIVE_TIME);
    s_rc_read[RC_READ_OFF_DEVICE_TRANSMISSION_NETWORK] = RC_READ_VAL_DEVICE_TRANSMISSION_NETWORK;  // DeviceTransmissionNetwork: 0x00=广电, 0x01=电信, 0x02=联通, 0x03=移动, 0x04=其他
    for (uint8_t i = 0u; i < RC_READ_LEN_DEVICE_MAC; i++)
    {
        s_rc_read[RC_READ_OFF_DEVICE_MAC + i] = local_bd[RC_READ_LEN_DEVICE_MAC - 1u - i];  // DeviceMac: MSB 在前，与扫描界面一致
    }
    /* Reserved[RC_READ_OFF_RESERVED..RC_READ_LEN-1] 已由 memset 置 0 */
}

/**
 * @brief  收到 RC-CONF Write 时打印各字段及 16 字节原始载荷（MD §3.2）
 */
static void rc_conf_log_rx(const uint8_t *val, uint16_t len)
{
    uint8_t i;
    uint16_t dump_len;

    if (val == NULL)
    {
        return;
    }

    if (len >= RC_CONF_LEN)
    {
    if (LOG_ON(2)) {
        co_printf("[RC   ] CONF rx: ConfigTS = %.4s TransProto = 0x%02X MaxPkt = %u MaxRetry = %u RetryDelayMs = %u SleepDelaySec = %u\r\n",
                  (const char *)val,
                  (unsigned)val[4],
                  (unsigned)rc_be16(val + 5),
                  (unsigned)val[7],
                  (unsigned)rc_be16(val + 8),
                  (unsigned)rc_be16(val + 10));
    }
    }
    else
    {
    if (LOG_ON(2)) {
        co_printf("[RC   ] CONF rx: len = %u (expect %u)\r\n", (unsigned)len, (unsigned)RC_CONF_LEN);
    }
    }

    dump_len = (len > RC_CONF_LEN) ? RC_CONF_LEN : len;
    if (LOG_ON(2)) {
    co_printf("[RC   ] CONF raw:");
    for (i = 0u; i < dump_len; i++)
    {
        co_printf(" %02X", (unsigned)val[i]);
    }
    co_printf("\r\n");
    }
}

/**
 * @brief  解析 RC-CONF 并更新本地配置
 */
static int rc_conf_apply(const uint8_t *val, uint16_t len, peer_t peer)
{
    rc_status_t st;
    uint16_t max_pkt;
    uint16_t retry_delay;

    if (val == NULL || len != RC_CONF_LEN)
    {
        co_printf("[RC   ] CONF reject: bad len\r\n");
        return -1;
    }
    if (val[4] != 0x01u)
    {
        co_printf("[RC   ] CONF reject: TransProto=0x%02X\r\n", (unsigned)val[4]);
        return -1;
    }
    max_pkt = rc_be16(val + 5);
    if (max_pkt != 128u)
    {
        co_printf("[RC   ] CONF reject: MaxPkt=%u (expect 128)\r\n", (unsigned)max_pkt);
        return -1;
    }
    if (val[7] > 3u)
    {
        co_printf("[RC   ] CONF reject: MaxRetry=%u\r\n", (unsigned)val[7]);
        return -1;
    }
    retry_delay = rc_be16(val + 8);
    if (retry_delay < 100u || retry_delay > 5000u)
    {
        co_printf("[RC   ] CONF reject: RetryDelayMs=%u\r\n", (unsigned)retry_delay);
        return -1;
    }

    s_rc_conf.max_retry = val[7];
    s_rc_conf.retry_delay_ms = retry_delay;
    s_rc_conf.sleep_delay_sec = rc_be16(val + 10);
    s_rc_conf.max_packet_size = 128u;
    s_rc_peer = peer;
    s_rc_conf_valid = 1u;
    s_rc_conf_session = 1u;
    rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);

    /* 回连时 STB 可能先发 RC-TRANS，再在 CAT1 上电等待期间发 RC-CONF：
     * 此时 RC-TRANS 已组装并置 BUSY，不能清汇编缓冲或把状态降回 READY，
     * 否则后续 UDP 入队找不到汇编数据，udp_done 也会因状态非 BUSY 被丢弃。 */
    if (s_rc_status.state == RC_STATE_BUSY) {
        co_printf("\r\n[RC   ] CONF updated while BUSY, keep pending upload\r\n\r\n");
        return 0;
    }

    rc_trans_session_reset();
    s_rc_status.state = RC_STATE_READY;
    s_rc_status.result = RC_RESULT_OK;
    s_rc_status.retry_count = 0u;
    s_rc_status.reserved1 = 0u;

    memcpy(&st, &s_rc_status, sizeof(st));
    ble_rc_svc_status_notify(peer, &st);
    co_printf("\r\n[RC   ] CONF applied, READY\r\n\r\n");
    return 0;
}

// RC GATT 服务回调
static void rc_svc_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_SERVICE_START)
    {
        gatt_svc_start_t *in = (gatt_svc_start_t *)param;
        co_printf("[RC   ] svc start = %X\r\n", in->result);
    }
}

// RC-READ 回调
static void rc_read_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_CHR_VALUE_READ_REQ)
    {
        gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
        /* 诊断: 规范 4.1/4.5 要求 STB 初始化时读 RC-READ;
         * 失败回连场景需确认 STB 的读是否到达 */
        co_printf("[RC   ] RC-READ read req\r\n");
        gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK, s_rc_read, RC_READ_LEN);
    }
}

// RC-CONF 回调
static void rc_conf_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_CHR_VALUE_WRITE_REQ)
    {
        gatt_chr_val_write_req_t *in = (gatt_chr_val_write_req_t *)param;
        rc_status_t st;

        gatts_chr_val_write_rsp(in->peer, in->chr, GATT_OK);
        rc_conf_log_rx((const uint8_t *)in->val, in->val_len);
        if (in->val_len != RC_CONF_LEN)
        {
            memcpy(&st, &s_rc_status, sizeof(st));
            st.state = RC_STATE_ERROR;
            st.result = RC_RESULT_LEN_ERROR;
            ble_rc_svc_status_notify(in->peer, &st);
        }
        else if (rc_conf_apply(in->val, in->val_len, in->peer) != 0)
        {
            memcpy(&st, &s_rc_status, sizeof(st));
            st.state = RC_STATE_ERROR;
            st.result = RC_RESULT_PARAM_ERROR;
            ble_rc_svc_status_notify(in->peer, &st);
        }
    }
}

// RC-TRANS 回调：先拷贝并处理，再 write_rsp，避免过早 ACK 导致连发子包丢失
static void rc_trans_cbk(gatt_event_t event, void *context, void *param)
{
    gatt_chr_val_write_req_t *in = (gatt_chr_val_write_req_t *)param;
    static uint8_t rx_buf[RC_TRANS_FRAME_MAX];
    uint16_t len;

    (void)context;

    if (event != GATTS_EV_CHR_VALUE_WRITE_REQ && event != GATTS_EV_CHR_VALUE_WRITE)
    {
        return;
    }

    len = in->val_len;
    if (len == 0u || len > RC_TRANS_FRAME_MAX)
    {
        if (event == GATTS_EV_CHR_VALUE_WRITE_REQ)
        {
            gatts_chr_val_write_rsp(in->peer, in->chr, GATT_RES_INVALID_ATTRIBUTE_VALUE_LENGTH);
        }
        return;
    }

    memcpy(rx_buf, in->val, len);
    s_rc_peer = in->peer;
    rc_trans_on_write(in->peer, rx_buf, len);
    if (event == GATTS_EV_CHR_VALUE_WRITE_REQ)
    {
        gatts_chr_val_write_rsp(in->peer, in->chr, GATT_OK);
    }
}

// RC-STATUS 回调
static void rc_status_cbk(gatt_event_t event, void *context, void *param)
{
    uint8_t buf[RC_STATUS_LEN];

    if (event == GATTS_EV_CHR_VALUE_READ_REQ)
    {
        gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;

        /* 诊断: 规范 4.5 要求 STB 重连后主动读 RC-STATUS 判断续传;
         * 失败回连场景需确认 STB 是否读了、读到的状态是什么 */
        co_printf("[RC   ] RC-STATUS read req, state=%s(0x%02X)\r\n",
                  rc_state_name(s_rc_status.state), (unsigned)s_rc_status.state);
        rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);//获取云端配置
        rc_status_to_bytes(&s_rc_status, buf);
        gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK, buf, RC_STATUS_LEN);
    }
    else if (event == GATTS_EV_CHR_VALUE_SEND_START)
    {
        gatt_chr_val_send_start_t *in = (gatt_chr_val_send_start_t *)param;
        /* 诊断: type=1 为使能通知, 0 为关闭; 回连失败场景可见 STB 是否重订阅 */
    if (LOG_ON(2)) {
        co_printf("[RC   ] RC-STATUS send start event! type=%d\r\n", (int)in->type);
    }
        if (in->type == GATT_SEND_VAL_NOTIFICATION) s_rc_cccd_subscribed = 1u;
        s_rc_peer = in->peer;
        s_chr_status = in->chr;
    }
}

// RC-KEY-NOTIFY 回调
static void rc_key_notify_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_CHR_VALUE_SEND_START)
    {
        gatt_chr_val_send_start_t *in = (gatt_chr_val_send_start_t *)param;
    if (LOG_ON(2)) {
        co_printf("[RC   ] RC-KEY-NOTIFY send start event! type=%d\r\n", (int)in->type);
    }
        if (in->type == GATT_SEND_VAL_NOTIFICATION) s_rc_cccd_subscribed = 1u;
        s_rc_peer = in->peer;
        s_chr_key_notify = in->chr;
    }
}

/* ---------- GY/T 407-2024 表 A.1 通用遥控终端（遥控器侧）特征 ---------- */

static void rc_rt_uuid_a0xx(uuid_t *u, uint8_t suffix)
{
    static const uint8_t base[16] = {
        0x00, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
        0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
    };
    u->len = UUID_LEN_128;
    memcpy(u->val.uuid128, base, sizeof(base));
    u->val.uuid128[0] = suffix;
}

static gatt_chr_t rc_rt_add_chr(uint8_t suffix, uint16_t props, uint16_t perms,
                                gatt_cbk_t cbk, void *ctx)
{
    uuid_t u;
    rc_rt_uuid_a0xx(&u, suffix);
    return gatts_chr_add(s_rc_svc, &u, props, perms, cbk, ctx);
}

/* 只读基本信息走 gatts_chr_ro_add（GATTS_ChrAdd_Value），避开 SDK GATTS_ChrAdd
 * 特征声明 UUID 偏移问题；与 ble_diss.c 的规避方式一致。 */
static gatt_chr_t rc_rt_add_ro_chr(uint8_t suffix, gatt_cbk_t cbk, void *ctx,
                                   const uint8_t *val, uint8_t len)
{
    uuid_t u;
    rc_rt_uuid_a0xx(&u, suffix);
    return gatts_chr_ro_add(s_rc_svc, &u, GATT_CHR_PROP_READ, ATT_PERM_READ,
                            cbk, ctx, (uint8_t *)val, len);
}

static void rc_rt_info_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_CHR_VALUE_READ_REQ) {
        gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
        const rc_rt_ro_info_t *info = (const rc_rt_ro_info_t *)context;
        if (in != NULL && info != NULL && info->data != NULL) {
            gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK,
                                   (uint8_t *)info->data, info->len);
        }
    }
}

static void rc_rt_devname_cbk(gatt_event_t event, void *context, void *param)
{
    (void)context;
    if (event == GATTS_EV_CHR_VALUE_READ_REQ) {
        gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
        /* a005 按规范为 read；当前返回默认设备名（用户改名入口待 APP/配置协议确定）。 */
        gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK,
                               (uint8_t *)s_rt_a005_default,
                               (uint16_t)sizeof(s_rt_a005_default));
    }
}

static void rc_rt_unpair_cbk(gatt_event_t event, void *context, void *param)
{
    gatt_chr_val_write_req_t *in;
    uint8_t rsp = GATT_OK;

    (void)context;
    if (event != GATTS_EV_CHR_VALUE_WRITE_REQ && event != GATTS_EV_CHR_VALUE_WRITE) {
        return;
    }
    in = (gatt_chr_val_write_req_t *)param;
    if (in == NULL) {
        return;
    }
    s_rc_peer = in->peer;
    pm_activity_notify(PM_ACTIVITY_PEER_DATA);
    if (in->val == NULL || in->val_len != 1u) {
        rsp = GATT_RES_INVALID_ATTRIBUTE_VALUE_LENGTH;
    } else if (in->val[0] != 1u) {
        rsp = GATT_RES_REQUEST_NOT_SUPPORTED;
    } else {
        s_rt_flags |= RC_RT_FLAG_UNPAIR;
        co_printf("[RT   ] a083 unpair requested\r\n");
    }
    if (event == GATTS_EV_CHR_VALUE_WRITE_REQ) {
        gatts_chr_val_write_rsp(in->peer, in->chr, rsp);
    }
}

uint8_t ble_rc_svc_pending_unpair(void)
{
    return ((s_rt_flags & RC_RT_FLAG_UNPAIR) != 0u) ? 1u : 0u;
}

/* 表 A.1 的延迟动作统一在主循环执行：a083 解配（写 Flash 不能在 GATT 回调里做）。 */
void ble_rc_svc_poll(void)
{
    if ((s_rt_flags & RC_RT_FLAG_UNPAIR) != 0u) {
        s_rt_flags &= (uint8_t)~RC_RT_FLAG_UNPAIR;
        co_printf("[RT   ] a083 unpair execute\r\n");
        ble_gap_clear_bonding_info();
    }
}

// 获取当前连接对端
peer_t ble_rc_svc_get_peer(void)
{
    if (s_rc_peer != NULL)
    {
        return s_rc_peer;
    }
    return ble_gap_get_peer();
}

// 获取 RC-STATUS 缓存
const rc_status_t *ble_rc_svc_get_status(void)
{
    return &s_rc_status;
}

const uint8_t *ble_rc_svc_get_read(void)
{
    return s_rc_read;
}

/**
 * @brief  更新 RC-STATUS 并通过 Notify 推送
 */
static void rc_status_push(peer_t peer, const rc_status_t *st, int indicate)
{
    uint8_t buf[RC_STATUS_LEN];

    if (st != NULL)
    {
        memcpy(&s_rc_status, st, sizeof(s_rc_status));
    }
    rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);
    rc_status_to_bytes(&s_rc_status, buf);
    rc_status_log_notify(&s_rc_status, buf, indicate);// 打印 RC-STATUS 各字段及 14 字节原始载荷

    if (peer == NULL)
    {
        peer = ble_rc_svc_get_peer();
    }
    if (peer != NULL && s_chr_status != NULL)
    {
        if (indicate) app_gatt_indicate(peer, s_chr_status, buf, RC_STATUS_LEN);
        else          app_gatt_notify(peer, s_chr_status, buf, RC_STATUS_LEN);
    }
}

void ble_rc_svc_status_notify(peer_t peer, const rc_status_t *st)
{
    rc_status_push(peer, st, 0);
}

/*
 * RC-STATUS 结果推送 (规范 §2: 配置生效/成功/失败结果应使用
 * Indicate)。会话恢复的 READY 是"配置生效"结果, 用 Indicate;
 * STB 应用层可能只认 Indicate 的 READY (正常流程由 STB 自己的
 * CONF 写驱动, Notify 也能过; 强开恢复场景只能靠本推送)。
 */
void ble_rc_svc_status_indicate(peer_t peer, const rc_status_t *st)
{
    rc_status_push(peer, st, 1);
}

/**
 * @brief  RC-KEY-NOTIFY 4 字节镜像上报
 */
void ble_rc_svc_key_notify(peer_t peer, uint8_t key_type, uint8_t action, uint16_t key_value)
{
    uint8_t buf[RC_KEY_NOTIFY_LEN];

    /* APP 只连接模式的对端是手机，不是机顶盒：不能把 RC-KEY-NOTIFY 发给手机。
     * 之前 ble_rc_svc_get_peer() 会回退到 ble_gap_get_peer()，导致每个按键都向
     * APP 手机提交一条 GATT 通知（并做 516B 堆探测）；APP 未订阅 RC 通道时
     * 通知积压会耗尽 8KB 堆，最终触发 malloc fail / Tag10 批量上报失败。 */
    if (ble_gap_app_connect_active()) {
        return;
    }

    buf[0] = key_type;
    buf[1] = action;
    buf[2] = (uint8_t)(key_value >> 8);
    buf[3] = (uint8_t)(key_value);

    if (peer == NULL)
    {
        peer = ble_rc_svc_get_peer();
    }
    if (peer != NULL && s_chr_key_notify != NULL)
    {
        app_gatt_notify(peer, s_chr_key_notify, buf, RC_KEY_NOTIFY_LEN);
    }
}

void ble_rc_svc_on_connect(peer_t peer)
{
    if (peer != NULL)
    {
        s_rc_peer = peer;
    }
    co_printf("[RC   ] on_connect peer=%08X state=%s(0x%02X)\r\n",
              (unsigned)(uint32_t)peer,
              rc_state_name(s_rc_status.state),
              (unsigned)s_rc_status.state);

    /*
     * 会话恢复(连接即恢复): STB 带旧缓存跳过订阅+CONF 时其 RC 会话
     * 停在 IDLE, 键值镜像从 t=0 就在推送但被丢弃。立即用上次有效
     * CONF 重建 READY 并推送 STATUS, 抢在第一个键值镜像之前。
     * STB 之后若仍按正常流程发 CONF, rc_conf_apply 幂等覆盖。
     * (无旧 CONF 的首次连接/冷启动不恢复, 走正常 CONF 流程)
     */
    if (ble_rc_svc_needs_restore()) {
        s_rc_status.state = RC_STATE_READY;
        s_rc_status.result = RC_RESULT_OK;
        s_rc_status.retry_count = 0u;
        rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);
        ble_rc_svc_status_indicate(peer, &s_rc_status);
        co_printf("[RC   ] session restored READY at connect (last CONF)\r\n");
    } else if (!s_rc_conf_valid) {
        /* 诊断: 烧录后从未收到过 CONF, 恢复无原料; 需先完成一次
         * 正常连接并等到 CONF applied 再测断连回连 */
        co_printf("[RC   ] connect: no CONF cache, restore skipped\r\n");
    }
}

void ble_rc_svc_on_disconnect(void)
{
    /* 诊断: 断开时 RC 句柄是否还指向已订阅通道 (普通断连不清除,
     * 与语音的断连清理策略不同; 回连失败场景用于判断残留状态) */
    co_printf("[RC   ] disconnect: status=%p key=%p\r\n",
              (void *)s_chr_status, (void *)s_chr_key_notify);
    s_rc_cccd_subscribed = 0u;
    s_rc_conf_session = 0u;
    s_rc_peer = NULL;
    s_rt_flags = 0u;
    s_rc_status.state = RC_STATE_IDLE;
    s_rc_status.result = RC_RESULT_NONE;
    s_rc_status.retry_count = 0u;
    s_rc_status.pack_index = RC_PACK_INDEX_NONE;
    remote_key_capture_on_ble_disconnect();
}

uint8_t ble_rc_svc_is_subscribed(void)
{
    return s_rc_cccd_subscribed;
}

/*
 * 是否需要会话恢复: 曾有过有效 CONF, 但本连接会话 STB 还没下发
 * (跳过初始化或只完成部分订阅)。恢复 = 用上次 CONF 重建 READY
 * 并推送 STATUS。
 */
uint8_t ble_rc_svc_needs_restore(void)
{
    return s_rc_conf_valid && !s_rc_conf_session;
}

void ble_rc_svc_clear_conf_cache(void)
{
    s_rc_conf_valid = 0u;
}

/*
 * STB 未写 CCCD 时强制打开 RC 发送通道 (与 HID force 一致)。
 * 距离断联回连后 STB 带旧缓存随机跳过订阅, 键值镜像/状态上报
 * 是主动推送, 强开后无需 STB 初始化即可发送。
 * (s_chr_status/s_chr_key_notify 由 ble_rc_svc_init 创建赋值,
 *  服务存续期间始终有效, 普通断连不清除)
 */
void ble_rc_svc_force_cccd_enable(peer_t peer)
{
    if (peer == NULL) return;
    s_rc_peer = peer;
    s_rc_cccd_subscribed = 1u;
    co_printf("[RC   ] CCCD force-enabled for bonded peer %08X\r\n",
              (unsigned)(uint32_t)peer);

    /*
     * 会话恢复: STB 带旧缓存跳过订阅+CONF (或只完成部分订阅) 时,
     * 其 RC 会话停在 IDLE, 到达的键值镜像也被丢弃。用上次会话的
     * 有效 CONF 重建 READY 并推送 STATUS, 补上 STB 跳过的初始化
     * 产物 (无旧 CONF 的首次连接不恢复, 仍走正常 CONF 流程)。
     */
    if (ble_rc_svc_needs_restore()) {
        s_rc_status.state = RC_STATE_READY;
        s_rc_status.result = RC_RESULT_OK;
        s_rc_status.retry_count = 0u;
        rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);
        ble_rc_svc_status_indicate(peer, &s_rc_status);
        co_printf("[RC   ] session restored READY (last CONF)\r\n");
    } else if (!s_rc_conf_valid) {
        co_printf("[RC   ] force: no CONF cache, restore skipped\r\n");
    }
}

/**
 * @brief  注册 RC GATT 服务：5 个私有 RC 特征 + GY/T 407-2024 表 A.1 遥控器侧 8 个特征
 *         （a076 欠压状态为“宜支持”项，为节省 GATT 常驻堆不注册）
 */
int ble_rc_svc_init(void)
{
    memset(&s_rc_conf, 0, sizeof(s_rc_conf));
    s_rc_conf_valid = 0u;
    s_rc_conf_session = 0u;
    memset(&s_rc_status, 0, sizeof(s_rc_status));
    s_rc_status.state = RC_STATE_IDLE;
    s_rc_status.pack_index = RC_PACK_INDEX_NONE;
    s_rc_peer = NULL;
    s_rt_flags = 0u;
    rc_cat1_get_cloud_policy(s_rc_status.cloud_policy);
    rc_read_build();

    uuid_t svc_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x00, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    s_rc_svc = gatts_svc_create(&svc_uuid, rc_svc_cbk, NULL);

    uuid_t chr_read_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x10, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    (void)gatts_chr_add(s_rc_svc, &chr_read_uuid,
                        GATT_CHR_PROP_READ,
                        ATT_PERM_READ,
                        rc_read_cbk, NULL);

    uuid_t chr_conf_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x12, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    (void)gatts_chr_add(s_rc_svc, &chr_conf_uuid,
                        GATT_CHR_PROP_WRITE,
                        ATT_PERM_WRITE,
                        rc_conf_cbk, NULL);

    uuid_t chr_trans_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x13, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    (void)gatts_chr_add(s_rc_svc, &chr_trans_uuid,
                        GATT_CHR_PROP_WRITE,
                        ATT_PERM_WRITE,
                        rc_trans_cbk, NULL);

    uuid_t chr_status_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x14, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    s_chr_status = gatts_chr_add(s_rc_svc, &chr_status_uuid,
                                 GATT_CHR_PROP_READ | GATT_CHR_PROP_NOTIFY | GATT_CHR_PROP_INDICATE,
                                 ATT_PERM_READ,
                                 rc_status_cbk, NULL);
    gatts_dsc_ccc_add(s_chr_status,
                      GATT_CHR_PROP_NOTIFY | GATT_CHR_PROP_INDICATE,
                      ATT_PERM_READ | ATT_PERM_WRITE);

    uuid_t chr_key_notify_uuid = {
        UUID_LEN_128,
        { .uuid128 = {
            0x15, 0xa0, 0x46, 0x3f, 0xc3, 0xeb, 0xe7, 0xe4,
            0x6f, 0x7e, 0xd3, 0x9a, 0xa4, 0x51, 0xee, 0x19
        }}
    };
    s_chr_key_notify = gatts_chr_add(s_rc_svc, &chr_key_notify_uuid,
                                     GATT_CHR_PROP_NOTIFY,
                                     ATT_PERM_READ,
                                     rc_key_notify_cbk, NULL);
    gatts_dsc_ccc_add(s_chr_key_notify,
                      GATT_CHR_PROP_NOTIFY,
                      ATT_PERM_READ | ATT_PERM_WRITE);

    /* GY/T 407-2024 表 A.1：与私有 RC 特征同服务 UUID 下并存，后缀对应 a0xx。 */
    (void)rc_rt_add_ro_chr(0x01u, rc_rt_info_cbk, (void *)&s_rt_info_a001,
                           s_rt_info_a001.data, s_rt_info_a001.len); /* 通用遥控终端版本 */
    (void)rc_rt_add_ro_chr(0x02u, rc_rt_info_cbk, (void *)&s_rt_info_a002,
                           s_rt_info_a002.data, s_rt_info_a002.len); /* 设备类型 */
    (void)rc_rt_add_ro_chr(0x03u, rc_rt_info_cbk, (void *)&s_rt_info_a003,
                           s_rt_info_a003.data, s_rt_info_a003.len); /* 厂商标识 */
    (void)rc_rt_add_ro_chr(0x04u, rc_rt_info_cbk, (void *)&s_rt_info_a004,
                           s_rt_info_a004.data, s_rt_info_a004.len); /* 产品名称 */
    (void)rc_rt_add_ro_chr(0x05u, rc_rt_devname_cbk, NULL,
                           s_rt_a005_default,
                           (uint8_t)sizeof(s_rt_a005_default)); /* 设备名称 */
    (void)rc_rt_add_ro_chr(0x06u, rc_rt_info_cbk, (void *)&s_rt_info_a006,
                           s_rt_info_a006.data, s_rt_info_a006.len); /* 软件版本号 */
    (void)rc_rt_add_ro_chr(0x07u, rc_rt_info_cbk, (void *)&s_rt_info_a007,
                           s_rt_info_a007.data, s_rt_info_a007.len); /* 硬件版本号 */

    (void)rc_rt_add_chr(0x83u, GATT_CHR_PROP_WRITE, ATT_PERM_WRITE,
                        rc_rt_unpair_cbk, NULL);                  /* 解除配对 */

    gatts_svc_start(s_rc_svc);
    return 0;
}
