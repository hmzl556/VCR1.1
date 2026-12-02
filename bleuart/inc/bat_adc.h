#ifndef _BAT_ADC_H_
#define _BAT_ADC_H_
#include <stdint.h>

/* Both readers return the same cached percent, never access ADC.
 * Initial value is 100 until a complete valid sample set is available. */
uint8_t bat_get_level_percent(void);
uint8_t bat_get_cached_level(void);

/* Main BLE task only; one bounded ADC group per call, no blocking delays.
 * >=60s between valid updates; LTE-off/voice/IR/AT/OTA busy defer sampling. */
void bat_adc_poll(void);
/* Invalidate partial samples/settling window on LTE reset/power transition.
 * Keep the valid level, fractional EMA and update timestamp across sleep. */
void bat_adc_restart_window(void);

/* 低电判定（读缓存，不触发 ADC）：
 *   bat_is_low()      —— 电压折算 ≤3600mV（约剩 20%），发低电告警
 *   bat_is_critical() —— ≤3450mV（XC6201 压差下限），停用 CAT1 防止拉塌供电
 * 首次采样完成前缓存为 100%，不会误报。 */
uint8_t bat_is_low(void);
uint8_t bat_is_critical(void);
#endif
