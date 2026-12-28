#include "bat_adc.h"
#include "userhard.h"
#include "app_audio_pcm.h"
#include "br1601x.h"
#include "rcc.h"
#include "gpio.h"
#include "exti.h"
#include "misc.h"
#include "adc.h"
#include "co_printf.h"
#include "gmem.h"
#include "cat1_skt_udp.h"
#include "task_keyscan.h"
#include "udp_ota.h"

/* 分压 R16=20k / R28=4.7k → V_adc = V_bat * 4.7/24.7 */
#define BAT_DIV_NUM           2470U
#define BAT_DIV_DEN           470U

/* 线性映射：3.45V=0%，4.15V=100%
 * 上限取 4150mV：充电截止 4.2V 只在满电静置后短暂出现，按 4.15V 归一可让
 * 常用区间的显示百分比更接近实际剩余容量。
 * 下限取 3450mV 而不是 3300mV：MCU 由 XC6201（压差 0.16V）供 3.3V，
 * 输入低于约 3.46V 时 LDO 失稳压，3.3V 以下没有可用容量。 */
#define BAT_MV_EMPTY          3450U
#define BAT_MV_FULL           4150U
#define BAT_MV_SPAN           (BAT_MV_FULL - BAT_MV_EMPTY)

/* 低电告警阈值（见 docs/低电量提示-实现与待测记录.md）
 * 实际判定用百分比 BAT_LEVEL_LOW_PCT=20，3.45~4.15V 线性下对应 3590mV。
 * 下面这个电压值仅作参照，代码里未使用。 */
#define BAT_MV_LOW            3590U
/* 由上面电压换算出的百分比阈值（3.45~4.15V 线性） */
#define BAT_LEVEL_LOW_PCT     20U

#define BAT_SAMPLE_COUNT      8U          /* 连续采样次数，用于平均抑噪 */
#define BAT_ADC_DONE_TIMEOUT  100000U     /* 单次转换完成等待上限 */

/* Q8 percent retains fractional changes; public values remain 0..100. */
#define BAT_Q                 256U
#define BAT_HYST_THRESHOLD    2U
#define BAT_UPDATE_MS         60000U
#define BAT_POWER_SETTLE_MS   200U
#define BAT_QUIET_MS          100U
#define BAT_GROUP_GAP_MS      20U
#define BAT_RETRY_MS          1000U
#define BAT_GROUP_COUNT       3U

/* Charging indicator (PB0/CHRG only, blue LED used for full). */
#define BAT_CHARGE_FULL_MV       4150U
#define BAT_CHARGE_DEBOUNCE_MS   40U
#define BAT_CHARGE_FULL_SHOW_MS  120000U

static uint8_t s_bat_level_display = 100U;
static uint16_t s_bat_ema_q8;
static uint16_t s_group_mv[BAT_GROUP_COUNT];
static uint32_t s_power_ms, s_quiet_ms, s_group_ms, s_last_update_ms;
static uint8_t s_lte_seen, s_quiet_valid, s_group_count, s_retry_pending;
static uint8_t s_bat_valid;
static uint16_t s_bat_mv;
static uint8_t s_bat_sample_seq;
static uint8_t s_bat_sample_request;

/**
 * @brief  将 PB6 配置为模拟输入（ADC CH5）
 * @note   每次采样都重配：按键扫描会周期性把 PB6 改回数字输入，
 *         只配置一次会让后续采样读到浮空引脚（约 160mV 的假值）。
 */
static void bat_adc_pb6_analog_init(void)
{
	GPIO_InitType gpio;

	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
	GPIO_InitStruct(&gpio);
	gpio.Pin = GPIO_PIN_6;
	gpio.GPIO_Mode = GPIO_MODE_ANALOG;
	GPIO_InitPeripheral(GPIOB, &gpio);
}

/**
 * @brief  准备单次电压采样：开时钟、配 CH5、关 DMA/连续模式
 */
static void bat_adc_hw_prepare(void)
{
	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
	RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_ADC, ENABLE);
	RCC_ConfigAdcClk(RCC_ADCCLK_SRC_HSE_DIV8);

	bat_adc_pb6_analog_init();

	ADC_EnableDMA(ADC, DISABLE);
	ADC_ConfigContinuousMode(ADC, DISABLE);
	ADC_EnableBypassFilter(ADC, ENABLE);
	ADC_ConfigChannel(ADC, ADC_CTRL_CH_5);
}

/**
 * @brief  采样结束后关闭 ADC，避免与语音 DMA 路径冲突
 */
static void bat_adc_hw_release(void)
{
	ADC_Enable(ADC, DISABLE);
	ADC_EnableDMA(ADC, DISABLE);
	RCC_EnableAHBPeriphClk(RCC_AHB_PERIPH_ADC, DISABLE);
}

/**
 * @brief  触发一次 ADC 单次转换并读取原始值
 * @param  out_raw  输出 10-bit 原始码
 * @return 0 成功，-1 超时失败
 */
static int bat_adc_read_once_raw(uint16_t *out_raw)
{
	uint32_t t;

	ADC_ClearFlag(ADC, ADC_FLAG_DONE);
	ADC_Enable(ADC, ENABLE);

	t = 0U;
	while (ADC_GetFlagStatus(ADC, ADC_FLAG_DONE) == RESET) {
		if (++t >= BAT_ADC_DONE_TIMEOUT) {
			ADC_Enable(ADC, DISABLE);
			return -1;
		}
	}

	ADC_ClearFlag(ADC, ADC_FLAG_DONE);
	*out_raw = ADC_GetDat(ADC);
	ADC_Enable(ADC, DISABLE);
	return 0;
}

/* Preserve the existing 3.3..4.1V linear range, with Q8 precision. */
static uint16_t bat_mv_to_q8(uint32_t mv)
{
    if (mv <= BAT_MV_EMPTY) return 0U;
    if (mv >= BAT_MV_FULL) return (uint16_t)(100U * BAT_Q);
    return (uint16_t)(((mv - BAT_MV_EMPTY) * 100U * BAT_Q) / BAT_MV_SPAN);
}

uint8_t bat_get_cached_level(void)
{
    return s_bat_level_display;
}

/* Compatibility entry point: reading/reporting must never trigger ADC work. */
uint8_t bat_get_level_percent(void)
{
    return bat_get_cached_level();
}

uint8_t bat_get_cached_mv(uint16_t *mv)
{
    if (s_bat_valid == 0U) return 0U;
    if (mv != 0) *mv = s_bat_mv;
    return 1U;
}

uint8_t bat_get_sample_seq(void)
{
    return s_bat_sample_seq;
}

void bat_adc_request_sample(void)
{
    s_bat_sample_request = 1U;
}

/* 低电判定：直接用缓存百分比，避免为了省电再触一次 ADC。
 * 3.45~4.15V 线性映射下 20% 对应 3590mV、0% 对应 3450mV。
 * 首次采样完成前返回 0，避免开机把未知电量误报成低电。 */
uint8_t bat_is_low(void)
{
    if (s_bat_valid == 0u) return 0u;
    return (bat_get_cached_level() <= BAT_LEVEL_LOW_PCT) ? 1u : 0u;
}

/* Called on modem reset/power transitions, including deep-sleep wake.
 * Do not discard the valid battery cache or restart the 60s rate limit. */
void bat_adc_restart_window(void)
{
    s_lte_seen = 0U;
    s_quiet_valid = 0U;
    s_group_count = 0U;
    s_retry_pending = 0U;
}

/* One bounded group per poll: discard the first conversion after switching
 * channel, then trim one minimum and maximum from eight valid samples.
 * No partial/failed group may initialize or change the published battery. */
static int bat_sample_group(uint16_t *mv_out)
{
    uint16_t raw;
    uint32_t sum = 0U, lo = 0xFFFFFFFFU, hi = 0U, mv;
    uint8_t i;
    bat_adc_hw_prepare();
    if (bat_adc_read_once_raw(&raw) != 0) {
        bat_adc_hw_release();
        return -1;
    }
    for (i = 0U; i < BAT_SAMPLE_COUNT; ++i) {
        if (bat_adc_read_once_raw(&raw) != 0) {
            bat_adc_hw_release();
            return -1;
        }
        mv = ADC_ConverValueToVoltage(raw, ADC_CTRL_CH_5);
        sum += mv;
        if (mv < lo) lo = mv;
        if (mv > hi) hi = mv;
    }
    bat_adc_hw_release();
    mv = (sum - lo - hi) / (BAT_SAMPLE_COUNT - 2U);
    *mv_out = (uint16_t)((mv * BAT_DIV_NUM) / BAT_DIV_DEN);
    return 0;
}

/* Factory caller waits for the powered divider to settle, with no modem AT. */
int bat_adc_factory_sample(uint16_t *mv)
{
    if (!LTE_EN_IS_ON() || cat1_modem_is_busy() || g_audio_pcm_enabled) return -1;
    return bat_sample_group(mv);
}

static void bat_publish(uint16_t mv, uint32_t now)
{
    uint16_t target = bat_mv_to_q8(mv);
    uint32_t steps, i;
    uint8_t rounded;
    int16_t diff;
    if (!s_bat_valid) {
        s_bat_ema_q8 = target;
        s_bat_level_display = (uint8_t)((target + BAT_Q / 2U) / BAT_Q);
        s_bat_valid = 1U;
    } else {
        /* Account for missed minutes while LTE was off, without waking it.
         * Limit catch-up to 64 EMA steps; no dependence on read count. */
        steps = (now - s_last_update_ms) / BAT_UPDATE_MS;
        if (steps < 1U) steps = 1U;
        if (steps > 64U) steps = 64U;
        for (i = 0U; i < steps; ++i)
            s_bat_ema_q8 = (uint16_t)(((uint32_t)s_bat_ema_q8 * 15U + target + 8U) / 16U);
        rounded = (uint8_t)((s_bat_ema_q8 + BAT_Q / 2U) / BAT_Q);
        diff = (int16_t)rounded - s_bat_level_display;
        if (diff >= (int16_t)BAT_HYST_THRESHOLD || diff <= -(int16_t)BAT_HYST_THRESHOLD ||
            rounded == 0U || rounded == 100U)
            s_bat_level_display = rounded;
    }
    s_last_update_ms = now;
    s_bat_mv = mv;
    ++s_bat_sample_seq;
    s_bat_sample_request = 0U;
    co_printf("[BAT  ] vbat=%umV raw=%u%% ema=%u.%u%% disp=%u%%\r\n",
              (unsigned)mv, (unsigned)((target + BAT_Q / 2U) / BAT_Q),
              (unsigned)(s_bat_ema_q8 / BAT_Q),
              (unsigned)(((uint32_t)(s_bat_ema_q8 % BAT_Q) * 10U) / BAT_Q),
              (unsigned)s_bat_level_display);
}

void bat_adc_poll(void)
{
    uint32_t now = app_now_ms();
    uint16_t mv, a, b, c, middle;
    if (!LTE_EN_IS_ON()) {
        /* 分压电路挂在模组供电域上，模组断电时读到的是假值（约 168mV），
         * 必须丢弃，不能污染已发布的电量。 */
        bat_adc_restart_window();
        return;
    }
    if (!s_lte_seen) {
        s_lte_seen = 1U;
        s_power_ms = now;
        s_quiet_valid = 0U;
        s_group_count = 0U;
    }
    if (g_audio_pcm_enabled || cat1_modem_is_busy() || task_keyscan_ir_busy() ||
        udp_ota_session_busy()) {
        s_quiet_valid = 0U;
        s_group_count = 0U;
        return;
    }
    if (!s_quiet_valid) {
        s_quiet_valid = 1U;
        s_quiet_ms = now;
    }
    if (now - s_power_ms < BAT_POWER_SETTLE_MS || now - s_quiet_ms < BAT_QUIET_MS)
        return;
    if (s_bat_valid && !s_bat_sample_request && now - s_last_update_ms < BAT_UPDATE_MS) return;
    if (s_retry_pending && now - s_group_ms < BAT_RETRY_MS) return;
    if (s_group_count && now - s_group_ms < BAT_GROUP_GAP_MS) return;
    s_group_ms = now;
    if (bat_sample_group(&mv) != 0) {
        s_group_count = 0U;
        s_retry_pending = 1U;
        co_printf("[BAT  ] sample failed, keep %u%%\r\n", (unsigned)s_bat_level_display);
        return;
    }
    s_retry_pending = 0U;
    s_group_mv[s_group_count++] = mv;
    if (s_group_count != BAT_GROUP_COUNT) return;
    a = s_group_mv[0]; b = s_group_mv[1]; c = s_group_mv[2];
    middle = a > b ? (b > c ? b : (a > c ? c : a)) : (a > c ? a : (b > c ? c : b));
    s_group_count = 0U;
    bat_publish(middle, now);
}

/* BEGIN: charge indicator (PB0/CHRG only) */
#if BAT_CHARGE_INDICATOR_ENABLE
static uint8_t s_chg_state = BAT_CHARGE_IDLE;
static uint8_t s_chg_have;
static uint8_t s_chg_raw_low;
static uint8_t s_chg_stable_low;
static uint32_t s_chg_raw_ms;
static uint8_t s_chg_verify_seq;
static uint32_t s_chg_full_ms;

/* PB0 is the only charger input: TP4056 CHRG is open-drain. External pull-up
 * is absent, so the MCU pull-up is mandatory. Never drive PB0 as an output. */
void bat_charge_gpio_init(void)
{
    GPIO_InitType gpio;

    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_0;
    gpio.GPIO_Mode = GPIO_MODE_INPUT;
    gpio.GPIO_Pull = GPIO_PULL_UP;
    GPIO_InitPeripheral(GPIOB, &gpio);
}

void bat_charge_init(void)
{
    EXTI_InitType exti;
    NVIC_InitType nvic;

    bat_charge_gpio_init();
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO, ENABLE);
    GPIO_ConfigEXTILine(GPIOB_PORT_SOURCE, GPIO_PIN_SOURCE0);
    EXTI_InitStruct(&exti);
    exti.EXTI_Line = EXTI_LINE0;
    exti.EXTI_Mode = EXTI_Mode_Interrupt;
    exti.EXTI_Trigger = EXTI_Trigger_Rising_Falling;
    exti.EXTI_LineCmd = ENABLE;
    EXTI_InitPeripheral(&exti);
    EXTI_ClrITPendBit(EXTI_LINE0);
    nvic.NVIC_IRQChannel = EXTI0_1_IRQn;
    nvic.NVIC_IRQChannelPriority = 2;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);

    s_chg_state = BAT_CHARGE_IDLE;
    s_chg_have = 0U;
    s_chg_raw_low = 0U;
    s_chg_stable_low = 0U;
    s_chg_raw_ms = 0U;
    s_chg_verify_seq = 0U;
    s_chg_full_ms = 0U;
    app_led_override_clear();
}

/* PB0 edge only wakes the sleep loop; bat_charge_poll() reads and debounces it. */
void EXTI0_1_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_LINE0) != RESET) {
        EXTI_ClrITPendBit(EXTI_LINE0);
    }
}

static void bat_charge_start(uint32_t now)
{
    s_chg_state = BAT_CHARGE_CHARGING;
    s_chg_full_ms = 0U;
    app_led_override_set(APP_LED_OVERRIDE_RED);
    co_printf("[CHG ] charging, red steady\r\n");
}

static void bat_charge_finish_charging(void)
{
    bat_adc_request_sample();
    s_chg_verify_seq = bat_get_sample_seq();
    s_chg_state = BAT_CHARGE_CHECKING;
    app_led_override_clear();
    co_printf("[CHG ] charge ended, wait fresh battery voltage\r\n");
}

static void bat_charge_confirm_full(uint32_t now)
{
    uint16_t mv = 0U;

    if (!bat_get_cached_mv(&mv)) {
        /* Keep CHECKING until a valid post-charge sample arrives. */
        return;
    }
    if (mv >= BAT_CHARGE_FULL_MV) {
        s_chg_state = BAT_CHARGE_FULL;
        s_chg_full_ms = now;
        app_led_override_set(APP_LED_OVERRIDE_BLUE);
        co_printf("[CHG ] full vbat=%umV, blue steady %u ms\r\n",
                  (unsigned)mv, (unsigned)BAT_CHARGE_FULL_SHOW_MS);
    } else {
        s_chg_state = BAT_CHARGE_IDLE;
        app_led_override_clear();
        co_printf("[CHG ] charge ended not full vbat=%umV\r\n", (unsigned)mv);
    }
}

void bat_charge_poll(void)
{
    uint32_t now = app_now_ms();
    uint8_t low = (GPIO_ReadInputDataBit(GPIOB, GPIO_PIN_0) == 0U) ? 1U : 0U;

    if (!s_chg_have) {
        s_chg_have = 1U;
        s_chg_raw_low = low;
        s_chg_raw_ms = now;
    } else if (low != s_chg_raw_low) {
        s_chg_raw_low = low;
        s_chg_raw_ms = now;
    }
    if (s_chg_stable_low != s_chg_raw_low &&
        (uint32_t)(now - s_chg_raw_ms) >= BAT_CHARGE_DEBOUNCE_MS) {
        s_chg_stable_low = s_chg_raw_low;
        if (s_chg_stable_low) {
            bat_charge_start(now);
        } else if (s_chg_state == BAT_CHARGE_CHARGING) {
            bat_charge_finish_charging();
        }
    }

    if (s_chg_state == BAT_CHARGE_CHECKING) {
        if (bat_get_sample_seq() != s_chg_verify_seq) {
            bat_charge_confirm_full(now);
        }
    } else if (s_chg_state == BAT_CHARGE_FULL &&
               (uint32_t)(now - s_chg_full_ms) >= BAT_CHARGE_FULL_SHOW_MS) {
        s_chg_state = BAT_CHARGE_IDLE;
        app_led_override_clear();
        co_printf("[CHG ] full display timeout, blue off\r\n");
    }
}

uint8_t bat_charge_state(void)
{
    return s_chg_state;
}

uint8_t bat_charge_active(void)
{
    return (s_chg_state != BAT_CHARGE_IDLE) ? 1U : 0U;
}

uint8_t bat_charge_full_timer_active(void)
{
    return (s_chg_state == BAT_CHARGE_FULL) ? 1U : 0U;
}

uint8_t bat_charge_debounce_pending(void)
{
    return (s_chg_have != 0U && s_chg_raw_low != s_chg_stable_low) ? 1U : 0U;
}
#else
/* 充电指示暂时关闭（BAT_CHARGE_INDICATOR_ENABLE=0）：所有入口空操作/返回空闲，
 * 不配置 PB0/EXTI、不操作 LED、不请求电池采样，低电告警不被抑制。 */
void bat_charge_gpio_init(void) { }
void bat_charge_init(void) { }
void bat_charge_poll(void) { }
uint8_t bat_charge_state(void)
{
    return (uint8_t)BAT_CHARGE_IDLE;
}
uint8_t bat_charge_active(void)
{
    return 0U;
}
uint8_t bat_charge_full_timer_active(void)
{
    return 0U;
}
uint8_t bat_charge_debounce_pending(void)
{
    return 0U;
}
#endif
/* END: charge indicator (PB0/CHRG only) */
