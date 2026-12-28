#ifndef _TASK_KEYSCAN_H_
#define _TASK_KEYSCAN_H_

#include <stdint.h>

/* 按键确认窗口：从读到键号到"键仍在按下"的校验间隔。
 * KEYSCAN 硬件本身已有 DTS_10MS 消抖，软件再等 20ms 会让快速轻触(<30ms)
 * 被判为 drop（2026-12-15 实测 313 次按下有 6 次因它丢弃），故降到 10ms。 */
#define KEY_DEBOUNCE_MS				10U
#define KEY_LONG_PRESS_MS			50U
#define KEY_RELEASE_TIMEOUT_MS		20U

/** @brief 红外重复码发送间隔（GY/T 407-2024 §6.1.4） */
#define IR_REPEAT_INTERVAL_MS		108U

/* 键号语义别名统一定义在 key_ids.h，避免与 IR 层循环包含 */
#include "key_ids.h"


// 恢复出厂设置相关时间常量（ms）
#define FACTORY_RST_COMBO_HOLD_MS   3000U   // K13 主页 + K7 音量- 同时长按 3s
#define FACTORY_RST_PENDING_MS      10000U  // 待恢复出厂模式 10s 窗口
#define FACTORY_RST_LED_ON_MS       2000U   // 确认/取消指示灯亮 2s
#define LED_FAST_FLASH_MS           200U    // LED2 快闪周期 200ms
#define KEY_LED_ON_MS               100U   // 按键LED亮2s


extern volatile uint16_t key_receive;

void task_keyscan_process(void);
/** 在 task_voice_process_once 之后调用，发送 KEY_15 语音 defer 的 RC-KEY notify */
void task_keyscan_flush_deferred_voice_rc(void);
/** CAT1 AT 结束后补发延后的 HID（与 AT 错峰） */
void task_keyscan_flush_deferred_hid(void);
void task_keyscan_reset_on_ble_disconnect(void);
/** @brief 当前双控模式：0=机顶盒 1=电视机 */
uint8_t task_keyscan_control_mode(void);
/** @brief 切换双控模式（组合键与业务键使用） */
void task_keyscan_set_control_mode(uint8_t mode);
/** @brief APP 本次上电刚提交完 irtv（纯电视键值下载）：仅控制目标 1 临时改走电视红外 */
void task_keyscan_note_irtv_download(void);

/** @brief 设置 APP 下发的控制目标 1~4（越界忽略）；锁定类目标同时复位易失模式 */
void task_keyscan_set_ctrl_target(uint8_t target);

/** @brief 记录/取消键值下载失败码（0=取消），失败后由红灯（LED1）闪 N 下报码 */
void task_keyscan_show_upg_error(uint8_t code);
/** @brief 失败码闪灯是否占用 LED2（含闪完后的短暂静默期） */
uint8_t task_keyscan_upg_err_active(void);
#define TASK_KEYSCAN_MODE_STB 0U
#define TASK_KEYSCAN_MODE_TV  1U

#include "ir_learn.h"
void task_keyscan_ir_learn_result(ir_learn_evt_t evt, uint8_t user, uint8_t cmd);
bool task_keyscan_ir_busy(void);
#endif /* _TASK_KEYSCAN_H_ */
