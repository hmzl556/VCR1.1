/**
 * @file main.h
 
  *
  */
#ifndef __MAIN_H__
#define __MAIN_H__

#include "device.h"
#include "device_conf.h"

#define I2S_SLAVE                       SPI1
#define I2S_SLAVE_CLK                   RCC_APB2_PERIPH_SPI1
#define I2S_SLAVE_PIN_CK                GPIO_PIN_1
#define I2S_SLAVE_PIN_SD                GPIO_PIN_2
#define I2S_SLAVE_PIN_WS                GPIO_PIN_0
#define I2S_SLAVE_PIN_PORT              GPIOA
#define I2S_SLAVE_PIN_AF                GPIO_AF1_SPI1

#define I2S_SLAVE_DMA            DMA
#define I2S_SLAVE_DMA_CLK        RCC_AHB_PERIPH_DMA
#define I2S_SLAVE_Rx_DMA_Channel DMA_CH2
#define I2S_SLAVE_Rx_DMA_FLAG    DMA_FLAG_TC2
#define I2S_SLAVE_Tx_DMA_Channel DMA_CH3
#define I2S_SLAVE_Tx_DMA_FLAG    DMA_FLAG_TC3

#endif /* __MAIN_H__ */
