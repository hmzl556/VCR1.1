#ifndef _USERHARD_H_
#define _USERHARD_H_

#include "gpio.h"

/* LED1=red PB3, LED2=blue PB7. All normal writers go through the arbiter so
 * the charge indicator can own both lamps without being overwritten.
 * BAT_CHARGE_INDICATOR_ENABLE=0 时充电覆盖从不启用，正常灯光请求直接生效。 */
#define APP_LED_OVERRIDE_NONE  0U
#define APP_LED_OVERRIDE_RED   1U
#define APP_LED_OVERRIDE_BLUE  2U

void app_led_red_set(uint8_t on);
void app_led_blue_set(uint8_t on);
void app_led_red_toggle(void);
void app_led_blue_toggle(void);
void app_led_override_set(uint8_t mode);
void app_led_override_clear(void);

#define SETLED1 app_led_red_set(1U)
#define CLRLED1 app_led_red_set(0U)
#define TOGGLELED1 app_led_red_toggle()
#define SETLED2 app_led_blue_set(1U)
#define CLRLED2 app_led_blue_set(0U)
#define TOGGLELED2 app_led_blue_toggle()

// PB2 LTE_EN
#define LTE_EN_ON()  GPIO_SetBits(GPIOB, GPIO_PIN_2)
#define LTE_EN_OFF() GPIO_ResetBits(GPIOB, GPIO_PIN_2)
#define LTE_EN_IS_ON() (GPIO_ReadOutputDataBit(GPIOB, GPIO_PIN_2) != Bit_RESET)

void initialGpio(void);
void rstApplication(void);

#endif /* _USERHARD_H_ */
