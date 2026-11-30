/**
 * @file dev_log_lpuart.h
 
  *
  */

 /** @addtogroup 
 * @{
 */

#ifndef __DEV_LOG_LPUART_H__
#define __DEV_LOG_LPUART_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdio.h>
/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/
#define DEV_LOG_LPUART_OUTPUT(color, ...) \
do{                                      \
    if(PRINTF_COLOR_ENABLE)              \
    {                                    \
        printf("%s",color );             \
    }                                    \
    printf(__VA_ARGS__);                 \
}while(0)

    
#define DEV_LOG_LPUART_INIT()           \
do{                                    \
    dev_log_lpuart_init();              \
}while(0)

#define DEV_LOG_LPUART_DEINIT()        \
do{                                   \
    dev_log_lpuart_deinit();           \
}while(0)
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
void dev_log_lpuart_init(void);
void dev_log_lpuart_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __DEV_LOG_LPUART_H__ */
