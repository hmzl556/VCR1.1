/**
 * @file app_tim.h
 
  *
  */
#ifndef __APP_TIM_H__
#define __APP_TIM_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

void TIM1_PWM_Configuration(void);
void TIM3_PWM_Configuration(void);
    
#ifdef __cplusplus
}
#endif

#endif /* __APP_TIM_H__ */
