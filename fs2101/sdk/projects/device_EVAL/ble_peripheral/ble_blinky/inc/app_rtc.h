/**
 * @file app_rtc.h
 
  *
  */
#ifndef __APP_RTC_H__
#define __APP_RTC_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

void RTC_Configuration(void);
    
void RTC_TimeShow(void);
void RTC_DateShow(void);
void RTC_AlarmShow(void);
#ifdef __cplusplus
}
#endif

#endif /* __APP_RTC_H__ */
