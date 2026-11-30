/**
 * @file app_usart.h
 
 * @version v1.0.0
 *
  */
#ifndef __APP_USART_H__
#define __APP_USART_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

    
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/
#define _USART1_COM_
//#define _USART2_COM_

#ifdef _USART1_COM_
#define USARTx              USART1
#define USARTx_CLK          RCC_APB2_PERIPH_USART1
#define USARTx_GPIO         GPIOB
#define USARTx_GPIO_CLK     RCC_APB2_PERIPH_GPIOB
#define USARTx_RxPin        GPIO_PIN_7
#define USARTx_TxPin        GPIO_PIN_6
#define USARTx_Rx_GPIO_AF   GPIO_AF4_USART1
#define USARTx_Tx_GPIO_AF   GPIO_AF4_USART1
#define GPIO_APBxClkCmd     RCC_EnableAPB2PeriphClk
#define USART_APBxClkCmd    RCC_EnableAPB2PeriphClk

#define USARTx_DAT_Base         (USART1_BASE + 0x04)
#define USARTx_Tx_DMA_Channel   DMA_CH1
#define USARTx_Tx_DMA_FLAG      DMA_FLAG_TC1
#define USARTx_Rx_DMA_Channel   DMA_CH2
#define USARTx_Rx_DMA_FLAG      DMA_FLAG_TC2
#define USARTx_Tx_DMA_REMAP     DMA_REMAP_USART1_TX
#define USARTx_Rx_DMA_REMAP     DMA_REMAP_USART1_RX
#define USARTx_IRQn             USART1_IRQn
#define USARTx_IRQHandler       USART1_IRQHandler
#endif

#ifdef _USART2_COM_
#define USARTx              USART2
#define USARTx_CLK          RCC_APB1_PERIPH_USART2
#define USARTx_GPIO         GPIOB
#define USARTx_GPIO_CLK     RCC_APB2_PERIPH_GPIOB
#define USARTx_RxPin        GPIO_PIN_5
#define USARTx_TxPin        GPIO_PIN_4
#define USARTx_Rx_GPIO_AF   GPIO_AF3_USART2
#define USARTx_Tx_GPIO_AF   GPIO_AF3_USART2
#define GPIO_APBxClkCmd     RCC_EnableAPB2PeriphClk
#define USART_APBxClkCmd    RCC_EnableAPB1PeriphClk

#define USARTx_DAT_Base         (USART2_BASE + 0x04)
#define USARTx_Tx_DMA_Channel   DMA_CH1
#define USARTx_Tx_DMA_FLAG      DMA_FLAG_TC1 
#define USARTx_Rx_DMA_Channel   DMA_CH2
#define USARTx_Rx_DMA_FLAG      DMA_FLAG_TC2
#define USARTx_Tx_DMA_REMAP     DMA_REMAP_USART2_TX
#define USARTx_Rx_DMA_REMAP     DMA_REMAP_USART2_RX
#define USARTx_IRQn             USART2_IRQn
#define USARTx_IRQHandler       USART2_IRQHandler
#endif


#define USART_RX_DMA_SIZE  256
#define USART_RX_FIFO_SIZE 1000
#define USART_TX_FIFO_SIZE 1000


/* Public macro -------------------------------------------------------------*/
/* Public variables ---------------------------------------------------------*/

/* Public function prototypes -----------------------------------------------*/

void app_usart_configuration(void);
uint8_t app_usart_rx_data_fifo_enter(const uint8_t *p_data, uint16_t len);
uint8_t usart_tx_dma_send(uint8_t *p_data, uint16_t len);
void app_usart_tx_data_blocking(uint8_t *p_data, uint16_t len);

uint8_t app_usart_tx_fifo_enter(const uint8_t *p_data, uint16_t len);
void usart_forward_to_ble_loop(void);
void app_usart_dma_enable(FunctionalState Cmd);
void app_usart_tx_process(void);
#ifdef __cplusplus
}
#endif

#endif /* __APP_USART_H__ */
