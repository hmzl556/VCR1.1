/**
 * @file ble_upg_svc.c
 * @brief 三模通用遥控器升级服务的 GATT 注册与收发
 *
 * 静态 RAM 只保留服务与特征句柄；对端句柄、订阅状态放在借来的会话工作区。
 */
#include "ble_upg_svc.h"
#include "upg_proto.h"
#include "upg_session.h"
#include "pm_state.h"       /* pm_activity_notify — 对端数据下发，退出待机 */
#include "ble_gap.h"        /* ble_gap_get_peer — 通知目标对端 */
#include "gmem.h"           /* app_now_ms — 订阅保鲜计时（禁止低功耗的兜底上限） */
#include "gatt.h"
#include "gap.h"
#include "co_printf.h"
#include <string.h>

/* 订阅期间禁止待机/休眠的最长保鲜时间：订阅开始与每收到一帧都重新计时，
 * 连续这么久没有任何 UPG 帧就放开（防 APP 挂死/忘了退页把休眠永久挡住）。 */
#define BLE_UPG_SUBSCRIBE_HOLD_MS  300000u

/* 10111213-1415-1617-1819-1a1b1c1d1931（本 SDK 的 uuid128 为反序存放） */
static const uint8_t k_svc_uuid[16] = {
    0x31u, 0x19u, 0x1Du, 0x1Cu, 0x1Bu, 0x1Au, 0x19u, 0x18u,
    0x17u, 0x16u, 0x15u, 0x14u, 0x13u, 0x12u, 0x11u, 0x10u
};
/* 10111213-1415-1617-1819-1a1b1c1d2b31 */
static const uint8_t k_chr_uuid[16] = {
    0x31u, 0x2Bu, 0x1Du, 0x1Cu, 0x1Bu, 0x1Au, 0x19u, 0x18u,
    0x17u, 0x16u, 0x15u, 0x14u, 0x13u, 0x12u, 0x11u, 0x10u
};

static gatt_svc_t s_svc;
static gatt_chr_t s_chr;

/* 回执发不出去时只打一条，避免刷屏；发成功后重新武装 */
static uint8_t s_notify_fail_logged;

/* ATT 层订阅状态：其生命周期长于键值下载会话，因此不能放在借来的会话工作区，
 * 否则会话重建时被清零，之后所有通知都会被误判为"未订阅"而发不出去。 */
static uint8_t s_cccd_on;
/* 订阅保鲜起点（ms）：见 BLE_UPG_SUBSCRIBE_HOLD_MS */
static uint32_t s_sub_ms;

static void upg_svc_cbk(gatt_event_t event, void *context, void *param)
{
    if (event == GATTS_EV_SERVICE_START) {
        gatt_svc_start_t *in = (gatt_svc_start_t *)param;
        co_printf("[UPG ] svc start=%X\r\n", in->result);
    }
}

static void upg_chr_cbk(gatt_event_t event, void *context, void *param)
{
    static const uint8_t empty[1] = { 0u };

    if (event == GATTS_EV_CHR_VALUE_WRITE_REQ || event == GATTS_EV_CHR_VALUE_WRITE) {
        gatt_chr_val_write_req_t *in = (gatt_chr_val_write_req_t *)param;
        upg_ws_t *ws;

        if (in->val == NULL || in->val_len == 0u || in->val_len > UPG_IO_MAX) {
            if (event == GATTS_EV_CHR_VALUE_WRITE_REQ) {
                gatts_chr_val_write_rsp(in->peer, in->chr,
                                        GATT_RES_INVALID_ATTRIBUTE_VALUE_LENGTH);
            }
            return;
        }
        /* 对端（APP）下发数据 → 刷新空闲计时并退出待机，与 HID OUT 写入同一处理 */
        pm_activity_notify(PM_ACTIVITY_PEER_DATA);
        s_sub_ms = app_now_ms();    /* 有帧来往就给"禁止待机/休眠"续期 */
        if (!upg_session_begin()) {
            if (event == GATTS_EV_CHR_VALUE_WRITE_REQ) {
                gatts_chr_val_write_rsp(in->peer, in->chr, GATT_RES_WRITE_NOT_PERMITTED);
            }
            return;
        }
        ws = upg_ws();
        if (ws == NULL) {
            if (event == GATTS_EV_CHR_VALUE_WRITE_REQ) {
                gatts_chr_val_write_rsp(in->peer, in->chr, GATT_RES_WRITE_NOT_PERMITTED);
            }
            return;
        }
        memcpy(ws->io, in->val, in->val_len);
        if (event == GATTS_EV_CHR_VALUE_WRITE_REQ) {
            gatts_chr_val_write_rsp(in->peer, in->chr, GATT_OK);
        }
        /* P1 无 Flash 写入，解析在回调内完成；P2 落盘时改为投递到任务 */
        upg_proto_on_frame(ws->io, in->val_len);
    } else if (event == GATTS_EV_CHR_VALUE_READ_REQ) {
        gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
        gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK, (uint8_t *)empty, 1u);
    } else if (event == GATTS_EV_CHR_VALUE_SEND_START) {
        gatt_chr_val_send_start_t *in = (gatt_chr_val_send_start_t *)param;
        upg_ws_t *ws;

        co_printf("[UPG ] send start type=%d\r\n", (int)in->type);
        /* 订阅动作也属于对端交互：立即退出待机，否则待机分支不会推进协议状态机 */
        pm_activity_notify(PM_ACTIVITY_PEER_DATA);
        s_cccd_on = (in->type == GATT_SEND_VAL_NOTIFICATION) ? 1u : 0u;
        if (s_cccd_on != 0u) {
            s_sub_ms = app_now_ms();    /* 订阅起点：下载页打开期间禁止待机/休眠 */
            upg_proto_on_link_ready();
        } else {
            /* 取消订阅：清掉待发动作，避免向未订阅端发通知；会话由空闲超时回收 */
            ws = upg_ws();
            if (ws != NULL) {
                ws->st.auth_pending = 0u;
                ws->st.reading = 0u;
            }
            /* iPhone APP 退出下载页只取消 UPG 订阅、不断蓝牙；APP 只连接模式下主动断链。 */
            ble_gap_app_connect_request_close();
        }
    }
}

int ble_upg_svc_init(void)
{
    uuid_t svc_uuid;
    uuid_t chr_uuid;

    memset(&svc_uuid, 0, sizeof(svc_uuid));
    svc_uuid.len = UUID_LEN_128;
    memcpy(svc_uuid.val.uuid128, k_svc_uuid, sizeof(k_svc_uuid));
    s_svc = gatts_svc_create(&svc_uuid, upg_svc_cbk, NULL);

    memset(&chr_uuid, 0, sizeof(chr_uuid));
    chr_uuid.len = UUID_LEN_128;
    memcpy(chr_uuid.val.uuid128, k_chr_uuid, sizeof(k_chr_uuid));
    s_chr = gatts_chr_add(s_svc, &chr_uuid,
                          GATT_CHR_PROP_READ
                          | GATT_CHR_PROP_WRITE
                          | GATT_CHR_PROP_WRITE_WITHOUT_RSP
                          | GATT_CHR_PROP_NOTIFY,
                          ATT_PERM_READ | ATT_PERM_WRITE,
                          upg_chr_cbk, NULL);
    gatts_dsc_ccc_add(s_chr, GATT_CHR_PROP_NOTIFY,
                      ATT_PERM_READ | ATT_PERM_WRITE);

    gatts_svc_start(s_svc);
    upg_proto_init();
    return 0;
}

bool ble_upg_notify(const uint8_t *buf, uint16_t len)
{
    peer_t peer = ble_gap_get_peer();
    int rc;

    if (buf == NULL || len == 0u || peer == NULL || s_cccd_on == 0u) {
        /* 回执静默丢弃会让主机无限等回执（表现为下载卡在某个百分比）。
         * 这里至少留一条日志，现场据此判断「固件没发」还是「空口丢了」。 */
        if (s_notify_fail_logged == 0u) {
            s_notify_fail_logged = 1u;
            co_printf("[UPG ] notify dropped: peer=%u cccd=%u len=%u\r\n",
                      (unsigned)((peer != NULL) ? 1u : 0u),
                      (unsigned)s_cccd_on, (unsigned)len);
        }
        return false;
    }
    rc = gatts_chr_val_notif(peer, s_chr, (uint8_t *)buf, len);
    if (rc != GATT_OK) {
        if (s_notify_fail_logged == 0u) {
            s_notify_fail_logged = 1u;
            co_printf("[UPG ] notify fail rc=%d len=%u\r\n", rc, (unsigned)len);
        }
        return false;
    }
    s_notify_fail_logged = 0u;
    return true;
}

void ble_upg_on_link_lost(void)
{
    s_cccd_on = 0u;
    s_notify_fail_logged = 0u;
}

bool ble_upg_is_subscribed(void)
{
    if (s_cccd_on == 0u) {
        return false;
    }
    /* 超过保鲜时间（5 分钟无任何 UPG 帧）就放手，让遥控器可以正常待机/休眠 */
    return (uint32_t)(app_now_ms() - s_sub_ms) < BLE_UPG_SUBSCRIBE_HOLD_MS;
}
