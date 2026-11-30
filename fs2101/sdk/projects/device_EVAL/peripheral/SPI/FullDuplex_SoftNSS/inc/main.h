/**
 * @file main.h
 
  *
  */
#ifndef __MAIN_H__
#define __MAIN_H__

#include "device.h"
#include "device_conf.h"

#define SPIy          SPI1
#define SPIy_CLK      RCC_APB2_PERIPH_SPI1
#define SPIy_GPIO     GPIOA
#define SPIy_GPIO_AF  GPIO_AF1_SPI1
#define SPIy_GPIO_CLK RCC_APB2_PERIPH_GPIOA
#define SPIy_PIN_SCK  GPIO_PIN_1
#define SPIy_PIN_MISO GPIO_PIN_3
#define SPIy_PIN_MOSI GPIO_PIN_2

#define SPIz          SPI2
#define SPIz_CLK      RCC_APB2_PERIPH_SPI2
#define SPIz_GPIO     GPIOB
#define SPIz_GPIO_AF  GPIO_AF2_SPI2
#define SPIz_GPIO_CLK RCC_APB2_PERIPH_GPIOB
#define SPIz_PIN_SCK  GPIO_PIN_1
#define SPIz_PIN_MISO GPIO_PIN_3
#define SPIz_PIN_MOSI GPIO_PIN_2

#endif /* __MAIN_H__ */
