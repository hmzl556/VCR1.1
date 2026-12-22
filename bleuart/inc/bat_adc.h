#ifndef _BAT_ADC_H_
#define _BAT_ADC_H_
#include <stdint.h>
int bat_adc_factory_sample(uint16_t *mv);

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

/* 低电提示判定（读缓存，不触发 ADC）：电压折算 ≤3580mV（约剩 20%）。
 * 满电按 4150mV 归一；首次采样完成前返回 0，不会误报。 */
uint8_t bat_is_low(void);
#endif
