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

#define USARTy             USART1
#define USARTy_CLK         RCC_APB2_PERIPH_USART1
#define USARTy_GPIO        GPIOB
#define USARTy_GPIO_CLK    RCC_APB2_PERIPH_GPIOB
#define USARTy_RxPin       GPIO_PIN_7
#define USARTy_TxPin       GPIO_PIN_6
#define USARTy_RTSPin      GPIO_PIN_8
#define USARTy_CTSPin      GPIO_PIN_9                         
#define USARTy_Rx_GPIO_AF  GPIO_AF4_USART1
#define USARTy_Tx_GPIO_AF  GPIO_AF4_USART1
#define USARTy_RTS_GPIO_AF GPIO_AF3_USART1
#define USARTy_CTS_GPIO_AF GPIO_AF3_USART1
#define USARTy_APBxClkCmd  RCC_EnableAPB2PeriphClk
	

#define USARTz              USART2
#define USARTz_CLK          RCC_APB1_PERIPH_USART2
#define USARTz_GPIO         GPIOB
#define USARTz_RTS_GPIO     GPIOB
#define USARTz_CTS_GPIO     GPIOB
#define USARTz_GPIO_CLK     RCC_APB2_PERIPH_GPIOB
#define USARTz_RTS_GPIO_CLK RCC_APB2_PERIPH_GPIOB
#define USARTz_CTS_GPIO_CLK RCC_APB2_PERIPH_GPIOB
#define USARTz_RxPin        GPIO_PIN_5
#define USARTz_TxPin        GPIO_PIN_4
#define USARTz_RTSPin       GPIO_PIN_11
#define USARTz_CTSPin       GPIO_PIN_12
#define USARTz_Rx_GPIO_AF   GPIO_AF3_USART2
#define USARTz_Tx_GPIO_AF   GPIO_AF3_USART2
#define USARTz_RTS_GPIO_AF  GPIO_AF3_USART2
#define USARTz_CTS_GPIO_AF  GPIO_AF3_USART2
#define USARTz_APBxClkCmd  RCC_EnableAPB1PeriphClk

typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} TestStatus;

void RCC_Configuration(void);
void GPIO_Configuration(void);
TestStatus Buffercmp(uint8_t* pBuffer1, uint8_t* pBuffer2, uint16_t BufferLength);
void Delay(__IO uint32_t nCount);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
