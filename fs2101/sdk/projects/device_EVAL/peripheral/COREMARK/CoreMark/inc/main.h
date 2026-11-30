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

void SysTick_Init(uint32_t NUM);
void SysTick_Stop_time(void);
void USART_Config(void);
void Usart_SendByte(USART_Module* pUSARTx, uint8_t ch);
void Usart_SendString(USART_Module* pUSARTx, char* str);
void Usart_SendHalfWord(USART_Module* pUSARTx, uint16_t ch);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
