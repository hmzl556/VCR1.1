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
#define LPUARTz             LPUART1
#define LPUARTz_CLK         RCC_LPUART1CLK
#define LPUARTz_GPIO        GPIOB
#define LPUARTz_GPIO_CLK    RCC_APB2_PERIPH_GPIOB 
#define LPUARTz_RxPin       GPIO_PIN_2
#define LPUARTz_TxPin       GPIO_PIN_1
#define LPUARTz_RTSPin      GPIO_PIN_0
#define LPUARTz_CTSPin      GPIO_PIN_3
#define LPUARTz_Rx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTz_Tx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTz_RTS_GPIO_AF GPIO_AF4_LPUART1
#define LPUARTz_CTS_GPIO_AF GPIO_AF4_LPUART1
#endif

typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} TestStatus;

void RCC_Configuration(uint32_t LPUART_CLK_SRC);
void GPIO_Configuration(void);
TestStatus Buffercmp(uint8_t* pBuffer1, uint8_t* pBuffer2, uint16_t BufferLength);
void Delay(__IO uint32_t nCount);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
