/**
 * @file app_usart.h
 
  *
  */
#ifndef __APP_USART_H__
#define __APP_USART_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"
void USART_Deinitializes(void);
void USART_Configuration(void);
void USART_EchoTask(void);
    
#ifdef __cplusplus
}
#endif

#endif /* __APP_USART_H__ */
