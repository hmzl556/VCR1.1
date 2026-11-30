/**
 * @file main.h
 
  *
  */
#ifndef __MAIN_H__
#define __MAIN_H__

#include "device.h"

#define SPI_SLAVE                SPI1
#define SPI_SLAVE_CLK            RCC_APB2_PERIPH_SPI1
#define SPI_SLAVE_GPIO           GPIOA
#define SPI_SLAVE_GPIO_AF         GPIO_AF1_SPI1
#define SPI_SLAVE_GPIO_CLK       RCC_APB2_PERIPH_GPIOA
#define SPI_SLAVE_PIN_SCK        GPIO_PIN_1
#define SPI_SLAVE_PIN_MISO       GPIO_PIN_3
#define SPI_SLAVE_PIN_MOSI       GPIO_PIN_2
#define SPI_SLAVE_DMA            DMA
#define SPI_SLAVE_DMA_CLK        RCC_AHB_PERIPH_DMA
#define SPI_SLAVE_RX_DMA_CHANNEL DMA_CH4
#define SPI_SLAVE_RX_DMA_FLAG    DMA_FLAG_TC4
#define SPI_SLAVE_RX_DMA_REMAP   DMA_REMAP_SPI1_RX
#define SPI_SLAVE_TX_DMA_CHANNEL DMA_CH5
#define SPI_SLAVE_TX_DMA_FLAG    DMA_FLAG_TC5
#define SPI_SLAVE_TX_DMA_REMAP     DMA_REMAP_SPI1_TX

#endif /* __MAIN_H__ */
