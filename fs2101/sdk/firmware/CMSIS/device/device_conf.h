/**
 * @file device_conf.h
 
  *
  */
#ifndef __DEVICE_CONF_H__
#define __DEVICE_CONF_H__

/* Uncomment/Comment the line below to enable/disable peripheral header file inclusion */

#include "device_adc.h"
#include "device_crc.h"
#include "device_dma.h"
#include "device_exti.h"
#include "device_gpio.h"
#include "device_i2c.h"
#include "device_iwdg.h"
#include "device_pwr.h"
#include "device_rcc.h"
#include "device_rtc.h"
#include "device_spi.h"
#include "device_tim.h"
#include "device_usart.h"
#include "device_lpuart.h"
#include "device_wwdg.h"
#include "device_irgen.h"
#include "device_keyscan.h"
#include "device_qflash.h"
#include "misc.h" /* High level functions for NVIC and SysTick (add-on to CMSIS functions) */

/* Uncomment the line below to expanse the "assert_param" macro in the
   Standard Peripheral Library drivers code */
/* #define USE_FULL_ASSERT    1  */

#ifdef USE_FULL_ASSERT

/**
 * @brief  The assert_param macro is used for function's parameters check.
 * @param expr If expr is false, it calls assert_failed function which reports
 *         the name of the source file and the source line number of the call
 *         that failed. If expr is true, it returns no value.
 */
#define assert_param(expr) ((expr) ? (void)0 : assert_failed((const uint8_t*)#expr, (const uint8_t*)__FILE__, __LINE__))

void assert_failed(const uint8_t* expr, const uint8_t* file, uint32_t line);
#else
#define assert_param(expr) ((void)0)
#endif /* USE_FULL_ASSERT */

#endif /* __DEVICE_CONF_H__ */
