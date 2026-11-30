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

#if 1
#define SPI_SLAVE                    SPI1
#define SPI_SLAVE_CLK                RCC_APB2_PERIPH_SPI1
#define SPI_SLAVE_GPIO               GPIOA
#define SPI_SLAVE_GPIO_AF            GPIO_AF1_SPI1
#define SPI_SLAVE_GPIO_CLK           RCC_APB2_PERIPH_GPIOA
#define SPI_SLAVE_PIN_SCK            GPIO_PIN_1
#define SPI_SLAVE_PIN_MISO           GPIO_PIN_3
#define SPI_SLAVE_PIN_MOSI           GPIO_PIN_2
#define SPI_SLAVE_IRQn               SPI1_IRQn
#else
#define SPI_SLAVE                    SPI2
#define SPI_SLAVE_CLK                RCC_APB2_PERIPH_SPI2
#define SPI_SLAVE_GPIO               GPIOB
#define SPI_SLAVE_GPIO_AF            GPIO_AF2_SPI2
#define SPI_SLAVE_GPIO_CLK           RCC_APB2_PERIPH_GPIOB
#define SPI_SLAVE_PIN_SCK            GPIO_PIN_1
#define SPI_SLAVE_PIN_MISO           GPIO_PIN_3
#define SPI_SLAVE_PIN_MOSI           GPIO_PIN_2
#define SPI_SLAVE_IRQn               SPI2_IRQn
#endif

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
