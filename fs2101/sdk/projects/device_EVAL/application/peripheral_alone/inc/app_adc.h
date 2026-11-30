/**
 * @file app_adc.h
 
  *
  */
#ifndef __APP_ADC_H__
#define __APP_ADC_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

void ADC_Configuration(void);
uint16_t ADC_GetDataBlocking(uint32_t ADC_Channel);
    
    
#ifdef __cplusplus
}
#endif

#endif /* __APP_ADC_H__ */
