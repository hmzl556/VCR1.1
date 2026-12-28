#ifndef _BAT_ADC_H_
#define _BAT_ADC_H_
#include <stdint.h>
int bat_adc_factory_sample(uint16_t *mv);

/* Both readers return the same cached percent, never access ADC.
 * Initial value is 100 until a complete valid sample set is available. */
uint8_t bat_get_level_percent(void);
uint8_t bat_get_cached_level(void);

/* Last published valid battery voltage and sample counter. The counter
 * advances on every fresh valid publish and lets the charger logic wait for a
 * post-charge-end sample instead of trusting a stale or charging voltage. */
uint8_t bat_get_cached_mv(uint16_t *mv);
uint8_t bat_get_sample_seq(void);
/* Ask bat_adc_poll() to take the next allowed sample without waiting 60s. */
void bat_adc_request_sample(void);

/* Main BLE task only; one bounded ADC group per call, no blocking delays.
 * >=60s between valid updates; LTE-off/voice/IR/AT/OTA busy defer sampling. */
void bat_adc_poll(void);
/* Invalidate partial samples/settling window on LTE reset/power transition.
 * Keep the valid level, fractional EMA and update timestamp across sleep. */
void bat_adc_restart_window(void);

typedef enum {
    BAT_CHARGE_IDLE = 0,
    BAT_CHARGE_CHARGING = 1,
    BAT_CHARGE_CHECKING = 2,
    BAT_CHARGE_FULL = 3
} bat_charge_state_t;

/* 充电指示功能总开关：1=启用；0=暂时关闭（当前默认）。
 * 关闭后不配置 PB0/EXTI、不轮询 CHRG、不占用红/蓝 LED、不抑制低电告警，
 * 也不产生充电相关的待机/休眠唤醒定时器；电池采样与低电提示照常工作。
 * 需要恢复时只改本宏为 1。 */
#define BAT_CHARGE_INDICATOR_ENABLE  0

/* PB0/CHRG input (active low, internal pull-up). bat_charge_init() also
 * configures the wake edge; gpio_init() only re-asserts the input after
 * standby pin parking and never resets the charge state. */
void bat_charge_gpio_init(void);
void bat_charge_init(void);
void bat_charge_poll(void);
uint8_t bat_charge_state(void);
/* Non-IDLE: suppress the low-battery warning while charging/checking/full. */
uint8_t bat_charge_active(void);
/* FULL blue-light window is running (sleep may shorten its wake period). */
uint8_t bat_charge_full_timer_active(void);
/* Raw CHRG level differs from the 40ms-debounced level (sleep wake timer). */
uint8_t bat_charge_debounce_pending(void);

/* 低电提示判定（读缓存，不触发 ADC）：电压折算 ≤3580mV（约剩 20%）。
 * 满电按 4150mV 归一；首次采样完成前返回 0，不会误报。 */
uint8_t bat_is_low(void);
#endif
