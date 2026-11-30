/**
 * @file bsp_led.h
 
  *
  */
#ifndef __BSP_LED_H__
#define __BSP_LED_H__

#include "device.h"

//************************************************************************************//
/* Define the LED that is connected GPIO*/

#define LED1_GPIO_PORT GPIOB
#define LED1_GPIO_CLK  RCC_APB2_PERIPH_GPIOB
#define LED1_GPIO_PIN  GPIO_PIN_0

#define LED2_GPIO_PORT GPIOA
#define LED2_GPIO_CLK  RCC_APB2_PERIPH_GPIOA
#define LED2_GPIO_PIN  GPIO_PIN_6

#define digitalHi(p, i)                                                                                                \
    {                                                                                                                  \
        p->PBSC = i;                                                                                                   \
    } // output high
#define digitalLo(p, i)                                                                                                \
    {                                                                                                                  \
        p->PBC = i;                                                                                                    \
    } // output low
#define digitalToggle(p, i)                                                                                            \
    {                                                                                                                  \
        p->POD ^= i;                                                                                                   \
    } // toggle

#define LED1_TOGGLE digitalToggle(LED1_GPIO_PORT, LED1_GPIO_PIN)
#define LED1_OFF    digitalLo(LED1_GPIO_PORT, LED1_GPIO_PIN)
#define LED1_ON     digitalHi(LED1_GPIO_PORT, LED1_GPIO_PIN)

#define LED2_TOGGLE digitalToggle(LED2_GPIO_PORT, LED2_GPIO_PIN)
#define LED2_OFF    digitalLo(LED2_GPIO_PORT, LED2_GPIO_PIN)
#define LED2_ON     digitalHi(LED2_GPIO_PORT, LED2_GPIO_PIN)

void LED_GPIO_Config(void);

#endif /* __BSP_LED_H__ */
