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

typedef enum
{
    FAILED = 0,
    PASSED = !FAILED
} Status;

#define DMA_CHANNEL_USED DMA1_CH1
#define DMA_IRQ_HANDLER  DMA1_Channel1_IRQHandler
#define DMA_IT_FLAG_TC   DMA1_INT_TXC1
#define DMA_IT_FLAG_GL   DMA1_INT_GLB1
#define DMA_IRQN         DMA1_Channel1_IRQn

#define LOG_USARTx      USART2
#define LOG_PERIPH      RCC_APB1_PERIPH_USART2
#define LOG_GPIO        GPIOB
#define LOG_PERIPH_GPIO RCC_APB2_PERIPH_GPIOB
#define LOG_TX_PIN      GPIO_PIN_4
#define LOG_RX_PIN      GPIO_PIN_5
#define LOG_GPIO_AF     GPIO_AF3_USART2            //GPIO_AF4_USART1

#define log_info(...)     printf(__VA_ARGS__)
#define log_error(...)    printf(__VA_ARGS__)
void log_init(void);
void log_buff(uint8_t *data, int len);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
