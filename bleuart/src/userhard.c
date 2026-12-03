#include "cfg_user.h"
#include "br1601x.h"
#include "gpio.h"

typedef void (*pFunction)(void);
static pFunction jump_To_Application;
static uint32_t JumpAddress;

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

