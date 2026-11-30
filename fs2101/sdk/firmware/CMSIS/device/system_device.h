/**
 * @file system_device.h
 
  *
  */
#ifndef __SYSTEM_device_H__
#define __SYSTEM_device_H__

#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/** @addtogroup device_System
 * @{
 */

extern uint32_t SystemCoreClock; /*!< System Clock Frequency (Core Clock) */

extern void SystemInit(void);
extern void SystemCoreClockUpdate(void);
#ifdef __cplusplus
}
#endif

#endif /*__SYSTEM_device_H__ */
