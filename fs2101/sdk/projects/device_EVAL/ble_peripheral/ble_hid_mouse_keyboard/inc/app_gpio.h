/**
 * @file app_gpio.h
  *
 */
#ifndef __APP_GPIO_H__
#define __APP_GPIO_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"
    
    
#define LED1_PORT GPIOB
#define LED1_PIN  GPIO_PIN_0
#define LED2_PORT GPIOA
#define LED2_PIN  GPIO_PIN_6

#define KEY1_INPUT_PORT        GPIOB
#define KEY1_INPUT_PIN         GPIO_PIN_1
#define KEY1_INPUT_EXTI_LINE   EXTI_LINE1
#define KEY1_INPUT_PORT_SOURCE GPIOB_PORT_SOURCE
#define KEY1_INPUT_PIN_SOURCE  GPIO_PIN_SOURCE1
#define KEY1_INPUT_IRQn        EXTI0_1_IRQn

#define KEY2_INPUT_PORT        GPIOB
#define KEY2_INPUT_PIN         GPIO_PIN_2
#define KEY2_INPUT_EXTI_LINE   EXTI_LINE2
#define KEY2_INPUT_PORT_SOURCE GPIOB_PORT_SOURCE
#define KEY2_INPUT_PIN_SOURCE  GPIO_PIN_SOURCE2
#define KEY2_INPUT_IRQn        EXTI2_3_IRQn

#define KEY3_INPUT_PORT        GPIOB
#define KEY3_INPUT_PIN         GPIO_PIN_4
#define KEY3_INPUT_EXTI_LINE   EXTI_LINE4
#define KEY3_INPUT_PORT_SOURCE GPIOB_PORT_SOURCE
#define KEY3_INPUT_PIN_SOURCE  GPIO_PIN_SOURCE4
#define KEY3_INPUT_IRQn        EXTI4_12_IRQn

void LedInit(GPIO_Module* GPIOx, uint16_t Pin);
void LedOn(GPIO_Module* GPIOx, uint16_t Pin);
void LedOff(GPIO_Module* GPIOx, uint16_t Pin);
void app_key_press_timeout_handler(void);
void app_key_configuration(void);
void app_key_reinit_after_sleep(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_GPIO_H__ */
