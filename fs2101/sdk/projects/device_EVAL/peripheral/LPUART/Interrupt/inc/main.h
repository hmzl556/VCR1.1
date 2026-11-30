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

#define _LPUART1_USART1_

#ifdef _LPUART1_USART1_
#define LPUARTy             LPUART1
#define LPUARTy_CLK         RCC_LPUART1CLK
#define LPUARTy_GPIO        GPIOB
#define LPUARTy_GPIO_CLK    RCC_APB2_PERIPH_GPIOB
#define LPUARTy_RxPin       GPIO_PIN_2
#define LPUARTy_TxPin       GPIO_PIN_1
#define LPUARTy_Rx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTy_Tx_GPIO_AF  GPIO_AF4_LPUART1
#define LPUARTy_IRQn        LPUART1_IRQn
#define LPUARTy_IRQHandler  LPUART1_IRQHandler

#define USARTz                  USART2
#define USARTz_CLK              RCC_APB1_PERIPH_USART2
#define USARTz_GPIO             GPIOB
#define USARTz_GPIO_CLK         RCC_APB2_PERIPH_GPIOB
#define USARTz_RxPin            GPIO_PIN_5
#define USARTz_TxPin            GPIO_PIN_4
#define USARTz_Rx_GPIO_AF       GPIO_AF3_USART2
#define USARTz_Tx_GPIO_AF       GPIO_AF3_USART2
#define USARTz_APBxClkCmd       RCC_EnableAPB1PeriphClk
#define USARTz_IRQn             USART2_IRQn
#define USARTz_IRQHandler       USART2_IRQHandler
#endif

typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} TestStatus;

void RCC_Configuration(uint32_t LPUART_CLK_SRC);
void GPIO_Configuration(void);
void NVIC_Configuration(void);
TestStatus Buffercmp(uint8_t* pBuffer1, uint8_t* pBuffer2, uint16_t BufferLength);
void Delay(__IO uint32_t nCount);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
