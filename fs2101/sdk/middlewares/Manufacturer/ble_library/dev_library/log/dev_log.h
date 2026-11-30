/**
 * @file dev_log.h
 
  *
  */

#ifndef __DEV_LOG_H__
#define __DEV_LOG_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "app_user_config.h"

#if   (DEV_LOG_LPUART_ENABLE)
#include "dev_log_lpuart.h" 
#elif (DEV_LOG_USART_ENABLE)
#include "dev_log_usart.h"
#elif (DEV_LOG_RTT_ENABLE)
#include "dev_log_rtt.h"       
#endif

/* Private define ------------------------------------------------------------*/
#ifndef DEV_LOG_ERROR_ENABLE
#define DEV_LOG_ERROR_ENABLE      0
#endif
#ifndef DEV_LOG_WARNING_ENABLE
#define DEV_LOG_WARNING_ENABLE    0
#endif
#ifndef DEV_LOG_INFO_ENABLE
#define DEV_LOG_INFO_ENABLE       0
#endif
#ifndef DEV_LOG_DEBUG_ENABLE
#define DEV_LOG_DEBUG_ENABLE      0
#endif
#ifndef DEV_LOG_LPUART_ENABLE
#define DEV_LOG_LPUART_ENABLE     0
#endif
#ifndef DEV_LOG_USART_ENABLE
#define DEV_LOG_USART_ENABLE      0
#endif
#ifndef DEV_LOG_RTT_ENABLE
#define DEV_LOG_RTT_ENABLE        0
#endif

#ifndef PRINTF_COLOR_ENABLE
#define PRINTF_COLOR_ENABLE      0
#endif
#define LOG_COLOR_RED            "\033[0;31m"
#define LOG_COLOR_YELLOW         "\033[0;33m"
#define LOG_COLOR_CYAN           "\033[0;36m"
#define LOG_COLOR_GREEN          "\033[0;32m"

#if   (DEV_LOG_LPUART_ENABLE)
#define DEV_LOG_INTERNAL_OUTPUT(color, ...)  DEV_LOG_LPUART_OUTPUT(color, __VA_ARGS__)
#define DEV_LOG_INTERNAL_INIT()              DEV_LOG_LPUART_INIT() 
#define DEV_LOG_INTERNAL_DEINIT()           
#elif (DEV_LOG_USART_ENABLE)
#define DEV_LOG_INTERNAL_OUTPUT(color, ...)  DEV_LOG_USART_OUTPUT(color, __VA_ARGS__)
#define DEV_LOG_INTERNAL_INIT()              DEV_LOG_USART_INIT()
#define DEV_LOG_INTERNAL_DEINIT()            DEV_LOG_USART_DEINIT()
#elif (DEV_LOG_RTT_ENABLE)
#define DEV_LOG_INTERNAL_OUTPUT(color, ...)  DEV_LOG_RTT_OUTPUT(color, __VA_ARGS__)
#define DEV_LOG_INTERNAL_INIT()              DEV_LOG_RTT_INIT()
#define DEV_LOG_INTERNAL_DEINIT()            DEV_LOG_RTT_DEINIT()
#else
#define DEV_LOG_INTERNAL_OUTPUT(color, ...)  
#define DEV_LOG_INTERNAL_INIT() 
#define DEV_LOG_INTERNAL_DEINIT()
#endif
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/
#if  DEV_LOG_ERROR_ENABLE
#define DEV_LOG_ERROR(...)        DEV_LOG_INTERNAL_OUTPUT(LOG_COLOR_RED, __VA_ARGS__)
#else
#define DEV_LOG_ERROR( ...) 
#endif

#if DEV_LOG_WARNING_ENABLE
#define DEV_LOG_WARNING(...)      DEV_LOG_INTERNAL_OUTPUT(LOG_COLOR_YELLOW, __VA_ARGS__)
#else
#define DEV_LOG_WARNING( ...) 
#endif

#if  DEV_LOG_INFO_ENABLE
#define DEV_LOG_INFO(...)         DEV_LOG_INTERNAL_OUTPUT(LOG_COLOR_CYAN, __VA_ARGS__)
#else
#define DEV_LOG_INFO( ...) 
#endif

#if  DEV_LOG_DEBUG_ENABLE
#define DEV_LOG_DEBUG(...)        DEV_LOG_INTERNAL_OUTPUT(LOG_COLOR_GREEN, __VA_ARGS__)
#else
#define DEV_LOG_DEBUG( ...) 
#endif

/**
 * @brief   Initialization the log module
 * @param  
 * @return 
 * @note   
 */
#define DEV_LOG_INIT()              DEV_LOG_INTERNAL_INIT()

/**
 * @brief   Deinitialize the log module
 * @param  
 * @return 
 * @note   
 */
#define DEV_LOG_DEINIT()            DEV_LOG_INTERNAL_DEINIT()
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/

#ifdef __cplusplus
}
#endif

#endif /* __DEV_LOG_H__ */
