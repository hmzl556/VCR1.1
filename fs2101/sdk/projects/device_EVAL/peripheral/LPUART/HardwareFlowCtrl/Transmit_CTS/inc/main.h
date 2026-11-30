/**
 * @file main.h
 
  *
  */
#ifndef __MAIN_H__
#define __MAIN_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

#define _LPUART1_COM_

#ifdef _LPUART1_COM_
#define LPUARTy             LPUART1
#define LPUARTy_CLK         RCC_LPUART1CLK
#define LPUARTy_GPIO        GPIOB
#define LPUARTy_GPIO_CLK    RCC_APB2_PERIPH_GPIOB 
#define LPUARTy_RxPin       GPIO_PIN_2
#define LPUARTy_TxPin       GPIO_PIN_1
#define LPUARTy_RTSPin      GPIO_PIN_0
#define LPUARTy_CTSPin      GPIO_PIN_3
#define LPUARTy_Rx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTy_Tx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTy_RTS_GPIO_AF GPIO_AF4_LPUART1
#define LPUARTy_CTS_GPIO_AF GPIO_AF4_LPUART1
#endif

typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} TestStatus;

void RCC_Configuration(uint32_t LPUART_CLK_SRC);
void GPIO_Configuration(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
