/**
 * @file device_it.h
 
  *
  */
#ifndef __DEVICE_IT_H__
#define __DEVICE_IT_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

void NMI_Handler(void);
void HardFault_Handler(void);
void SVC_Handler(void);
void DebugMon_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void DMA1_Channel6_IRQHandler(void);

#ifdef __cplusplus
}
#endif

#endif /* __DEVICE_IT_H__ */
