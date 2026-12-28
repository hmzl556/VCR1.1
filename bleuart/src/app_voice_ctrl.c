#include "app_voice_ctrl.h"
#include "app_audio_pcm.h"
#include "ble_dtss.h"
#include "co_printf.h"
#include "queue.h"
#include "udp_ota.h"
#include "ble_gap.h"
#include "task_keyscan.h"
#include "pm_state.h"       /* 电源管理 — 语音活动通知 */
#include "gmem.h"

#define VOICE_LINK_RETRY_MS 600U
/* 待机/休眠使用语音可用的 18.75ms/lat100，唤醒通常可直接开录；若对端未接受而仍是
 * 慢链路，按住期间最多等 8s，GAP 就绪后自动开录，松键由 STOP 立即取消。 */
#define VOICE_LINK_WAIT_MS  8000U

static QueueHandle_t s_voice_cmd_queue = NULL;
static StaticQueue_t s_voice_cmd_queue_struct;
static uint8_t s_voice_cmd_queue_storage[4U * sizeof(uint8_t)];
static uint32_t s_voice_wait_start_ms;
static uint8_t s_voice_link_wait; /* 1：等待首次请求，2：等待重试 */

void voice_ctrl_init(void)
{
    s_voice_cmd_queue = xQueueCreateStatic(4U, sizeof(uint8_t),
                                           s_voice_cmd_queue_storage,
                                           &s_voice_cmd_queue_struct);
}

BaseType_t voice_ctrl_post_start(void)
{
    uint8_t cmd = VOICE_CMD_START;

    if (s_voice_cmd_queue == NULL) {
        return pdFAIL;
    }
    return xQueueSend(s_voice_cmd_queue, &cmd, 0);
}

BaseType_t voice_ctrl_post_stop(void)
{
    uint8_t cmd = VOICE_CMD_STOP;

    if (s_voice_cmd_queue == NULL) {
        return pdFAIL;
    }
    /* STOP must survive a burst of host START requests. */
    (void)xQueueReset(s_voice_cmd_queue);
    return xQueueSend(s_voice_cmd_queue, &cmd, 0);
}

void voice_ctrl_process_pending(void)
{
    uint8_t cmd;

    if (s_voice_cmd_queue == NULL) {
        return;
    }

    while (xQueueReceive(s_voice_cmd_queue, &cmd, 0) == pdTRUE) {
        if (cmd == VOICE_CMD_START) {
            if (udp_ota_session_busy() || task_keyscan_ir_busy() || ble_gap_get_peer() == NULL)
                continue;
            {
                uint8_t ready = ble_dtss_ready_channels();
                if (ready != (BLE_DTSS_DATA_READY | BLE_DTSS_CTRL_READY) &&
                    !(vcr_factory_active() && (ready & BLE_DTSS_DATA_READY))) {
                    co_printf("[VOICE] not ready: data=%u ctrl=%u\r\n",
                              (unsigned)((ready & BLE_DTSS_DATA_READY) != 0U),
                              (unsigned)((ready & BLE_DTSS_CTRL_READY) != 0U));
                    continue;
                }
            }
            if (s_voice_link_wait || g_audio_pcm_enabled) continue;
            /* 保持工作态；慢链路先等待 GAP 确认，再开启采集。 */
            pm_activity_notify(PM_ACTIVITY_VOICE);
            ble_gap_request_voice_interval();
            if (ble_gap_voice_interval_ready()) {
                Audio_Pcm_Start();
            } else {
                s_voice_wait_start_ms = app_now_ms();
                s_voice_link_wait = 1U;
            }
        } else if (cmd == VOICE_CMD_STOP) {
            if (s_voice_link_wait != 0U) {
                co_printf("[VOICE] slow BLE wait canceled by release\r\n");
            }
            s_voice_link_wait = 0U;
            Audio_Pcm_Stop();
        }
    }

    if (s_voice_link_wait) {
        uint32_t elapsed = app_now_ms() - s_voice_wait_start_ms;
        if (ble_gap_get_peer() == NULL || udp_ota_session_busy() || task_keyscan_ir_busy() ||
            ble_dtss_ready_channels() != (BLE_DTSS_DATA_READY | BLE_DTSS_CTRL_READY)) {
            s_voice_link_wait = 0U;
        } else if (elapsed >= VOICE_LINK_WAIT_MS) {
            s_voice_link_wait = 0U;
            co_printf("[VOICE] start blocked: slow BLE\r\n");
        } else if (ble_gap_voice_interval_ready()) {
            s_voice_link_wait = 0U;
            co_printf("[VOICE] slow BLE ready after %u ms\r\n", (unsigned)elapsed);
            Audio_Pcm_Start();
        } else if (s_voice_link_wait == 1U && elapsed >= VOICE_LINK_RETRY_MS) {
            s_voice_link_wait = 2U;
            ble_gap_request_voice_interval();
        }
    }
}
