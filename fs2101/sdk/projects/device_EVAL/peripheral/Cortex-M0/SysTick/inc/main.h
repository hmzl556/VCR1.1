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

void USART_Config(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H__ */
