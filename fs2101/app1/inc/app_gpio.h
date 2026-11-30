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
#include "board_pins.h"

/* LED 引脚统一在 board_pins.h 定义，本文件不再自行声明 */
#define LED1_PORT BOARD_LED1_PORT
#define LED1_PIN  BOARD_LED1_PIN
#define LED2_PORT BOARD_LED2_PORT
#define LED2_PIN  BOARD_LED2_PIN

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
