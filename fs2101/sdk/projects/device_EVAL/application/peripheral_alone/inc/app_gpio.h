/**
 * @file app_gpio.h
 
  *
  */
#ifndef __APP_GPIO_H__
#define __APP_GPIO_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

void LedInit(GPIO_Module* GPIOx, uint16_t Pin);
void KeyInputExtiInit(void);
    
#ifdef __cplusplus
}
#endif

#endif /* __APP_GPIO_H__ */
