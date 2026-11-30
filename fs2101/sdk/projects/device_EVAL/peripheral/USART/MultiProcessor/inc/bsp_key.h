/**
 * @file bsp_key.h
 
  *
  */
#ifndef __BSP_KEY_H__
#define __BSP_KEY_H__

#include "device.h"

// Define of IO
#define KEY1_INT_GPIO_PORT       GPIOB
#define KEY1_INT_GPIO_CLK        RCC_APB2_PERIPH_GPIOB
#define KEY1_INT_GPIO_PIN        GPIO_PIN_1
#define KEY1_INT_EXTI_PORTSOURCE GPIOB_PORT_SOURCE
#define KEY1_INT_EXTI_PINSOURCE  GPIO_PIN_SOURCE1
#define KEY1_INT_EXTI_LINE       EXTI_LINE1
#define KEY1_INT_EXTI_IRQ        EXTI0_1_IRQn

void EXTI_Key_Config(void);

#endif /* __BSP_KEY_H__ */
