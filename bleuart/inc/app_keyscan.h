#ifndef _BLE_KEYSCAN_H_
	#define _BLE_KEYSCAN_H_

	#ifdef __cplusplus
	extern "C" {
	#endif

	#include "br1601x.h"
	#include "keyscan.h"

	#define  KEYSCAN_INFO_CHECK         2

	/*
	 * 扫描码表：[PA 位掩码, PB 位掩码]。矩阵单键只有一个非零位。
	 * 表项下标 == 原理图丝印号 == 逻辑键号，三者恒等：index 0 未用，
	 * index n 即 Kn。日志/红外/HID/Tag0x10 全部使用同一套编号，不做转换。
	 * 定义在 app_keyscan.c（extern 单份，避免每个包含者各自复制一份）。
	 */
	extern const uint32_t keyscan_map[][KEYSCAN_INFO_CHECK];

	/** 键号上限：有效键号 1..29，0 表示无键 */
	#define KEYSCAN_KEY_MAX             30u

	/** 逻辑键号 → 功能名（下标同 keyscan_map，仅用于日志与自检） */
	extern const char *const keyscan_key_name[KEYSCAN_KEY_MAX];


	void ble_keyscan_init(void);
	/** 轮询当前键号：无键返回 0；与 IRQ 内解析方式一致 */
	uint8_t app_keyscan_read_key_id(void);
bool app_keyscan_any_pressed(void);

/** 检查指定按键是否物理按下（按位与检测，支持多键同时按下） */
static inline bool keyscan_is_key_pressed(const uint32_t key_data[KEYSCAN_INFO_CHECK],
                                          uint8_t key_num)
{
    uint8_t i;
    if (key_num == 0 || key_num >= KEYSCAN_KEY_MAX) return false;
    for (i = 0; i < KEYSCAN_INFO_CHECK; i++) {
        if ((key_data[i] & keyscan_map[key_num][i]) != keyscan_map[key_num][i])
            return false;
    }
    return true;
}

extern volatile uint8_t g_keyscan_event_pending;
extern volatile uint8_t g_keyscan_event_key;
extern volatile uint8_t g_keyscan_event_type;
extern volatile uint8_t g_keyscan_last_key;

	#ifdef __cplusplus
	}
	#endif

#endif
