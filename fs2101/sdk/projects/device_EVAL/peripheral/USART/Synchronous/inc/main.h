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

#define _USART1_SPI1_
//#define _USART2_SPI2_

#ifdef _USART1_SPI1_
#define USARTy              USART1
#define USARTy_CLK          RCC_APB2_PERIPH_USART1
#define USARTy_GPIO         GPIOB
#define USARTy_Clk_GPIO     GPIOA
#define USARTy_GPIO_CLK     RCC_APB2_PERIPH_GPIOB
#define USARTy_RxPin        GPIO_PIN_7
#define USARTy_TxPin        GPIO_PIN_6
#define USARTy_ClkPin       GPIO_PIN_6
#define USARTy_Rx_GPIO_AF   GPIO_AF4_USART1
#define USARTy_Tx_GPIO_AF   GPIO_AF4_USART1
#define USARTy_Clk_GPIO_AF  GPIO_AF3_USART1
#define USARTy_APBxClkCmd   RCC_EnableAPB2PeriphClk

#define SPIy                SPI1
#define SPIy_CLK            RCC_APB2_PERIPH_SPI1
#define SPIy_GPIO           GPIOA
#define SPIy_GPIO_CLK       RCC_APB2_PERIPH_GPIOA
#define SPIy_SCKPin         GPIO_PIN_1
#define SPIy_MISOPin        GPIO_PIN_3
#define SPIy_MOSIPin        GPIO_PIN_2
#define SPIy_SCK_GPIO_AF    GPIO_AF1_SPI1
#define SPIy_MISO_GPIO_AF   GPIO_AF1_SPI1
#define SPIy_MOSI_GPIO_AF   GPIO_AF1_SPI1
#define SPIy_APBxClkCmd     RCC_EnableAPB2PeriphClk
#endif

#ifdef _USART2_SPI2_
#define USARTy              USART2
#define USARTy_CLK          RCC_APB1_PERIPH_USART2
#define USARTy_GPIO         GPIOB
#define USARTy_Clk_GPIO     GPIOB
#define USARTy_GPIO_CLK     RCC_APB2_PERIPH_GPIOB
#define USARTy_RxPin        GPIO_PIN_5
#define USARTy_TxPin        GPIO_PIN_4
#define USARTy_ClkPin       GPIO_PIN_13
#define USARTy_Rx_GPIO_AF   GPIO_AF3_USART1
#define USARTy_Tx_GPIO_AF   GPIO_AF3_USART1
#define USARTy_Clk_GPIO_AF  GPIO_AF3_USART1
#define USARTy_APBxClkCmd   RCC_EnableAPB1PeriphClk

#define SPIy                SPI2
#define SPIy_CLK            RCC_APB2_PERIPH_SPI2
#define SPIy_GPIO           GPIOB
#define SPIy_GPIO_CLK       RCC_APB2_PERIPH_GPIOB
#define SPIy_SCKPin         GPIO_PIN_1
#define SPIy_MISOPin        GPIO_PIN_3
#define SPIy_MOSIPin        GPIO_PIN_2
#define SPIy_SCK_GPIO_AF    GPIO_AF2_SPI2
#define SPIy_MISO_GPIO_AF   GPIO_AF2_SPI2
#define SPIy_MOSI_GPIO_AF   GPIO_AF2_SPI2
#define SPIy_APBxClkCmd     RCC_EnableAPB2PeriphClk
#endif
 
 
typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} TestStatus;

void RCC_Configuration(void);
void GPIO_Configuration(void);
void SPI_Configuration(void);
TestStatus Buffercmp(uint8_t* pBuffer1, uint8_t* pBuffer2, uint16_t BufferLength);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
