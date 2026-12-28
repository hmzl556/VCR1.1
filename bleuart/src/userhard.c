#include "cfg_user.h"
#include "br1601x.h"
#include "gpio.h"
#include "userhard.h"

typedef void (*pFunction)(void);
static pFunction jump_To_Application;
static uint32_t JumpAddress;

/* Requested normal LED levels and the current charge-display owner.
 * Requests keep updating while charging, but only the override drives the
 * physical lamps. Ending an override forces both lamps off so a stale
 * blue/red request cannot survive the charge display. */
static uint8_t s_led_red_req;
static uint8_t s_led_blue_req;
static uint8_t s_led_override;

static void app_led_apply(void)
{
	uint8_t red = s_led_red_req;
	uint8_t blue = s_led_blue_req;

	if (s_led_override == APP_LED_OVERRIDE_RED) {
		red = 1U;
		blue = 0U;
	} else if (s_led_override == APP_LED_OVERRIDE_BLUE) {
		red = 0U;
		blue = 1U;
	}
	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
	if (red) GPIO_SetBits(GPIOB, GPIO_PIN_3); else GPIO_ResetBits(GPIOB, GPIO_PIN_3);
	if (blue) GPIO_SetBits(GPIOB, GPIO_PIN_7); else GPIO_ResetBits(GPIOB, GPIO_PIN_7);
}

void app_led_red_set(uint8_t on)
{
	s_led_red_req = on ? 1U : 0U;
	app_led_apply();
}

void app_led_blue_set(uint8_t on)
{
	s_led_blue_req = on ? 1U : 0U;
	app_led_apply();
}

void app_led_red_toggle(void)
{
	s_led_red_req ^= 1U;
	app_led_apply();
}

void app_led_blue_toggle(void)
{
	s_led_blue_req ^= 1U;
	app_led_apply();
}

void app_led_override_set(uint8_t mode)
{
	if (mode > APP_LED_OVERRIDE_BLUE) mode = APP_LED_OVERRIDE_NONE;
	s_led_override = mode;
	app_led_apply();
}

void app_led_override_clear(void)
{
	s_led_override = APP_LED_OVERRIDE_NONE;
	s_led_red_req = 0U;
	s_led_blue_req = 0U;
	app_led_apply();
}

// 初始化 GPIO，主要是 LED
void initialGpio(void)
{
	GPIO_InitType gpioSet;

	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA, ENABLE);
	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
	RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_AFIO, ENABLE);
	GPIO_DeInit(GPIOA);
	GPIO_DeInit(GPIOB);

	GPIO_InitStruct(&gpioSet);
	gpioSet.Pin = GPIO_PIN_2 + GPIO_PIN_3 + GPIO_PIN_7;
	//gpioSet.Pin = GPIO_PIN_3 + GPIO_PIN_7;
	gpioSet.GPIO_Mode = GPIO_MODE_OUTPUT_PP;
	gpioSet.GPIO_Pull = GPIO_NO_PULL;
	GPIO_InitPeripheral(GPIOB, &gpioSet);
	/* PB2 = LTE_EN：模组供电使能。
	 * 电池分压电路挂在模组供电域上，模组断电时 ADC 只能读到 168mV 一类的
	 * 假值，所以开机必须先给模组上电，才能采到真实电量。 */
	GPIO_SetBits(GPIOB, GPIO_PIN_2);
	GPIO_ResetBits(GPIOB, GPIO_PIN_3);
	GPIO_ResetBits(GPIOB, GPIO_PIN_7);
}

