/**
 * @file dev_log_usart.h
 
  *
  */

 /** @addtogroup 
 * @{
 */

#ifndef __DEV_LOG_USART_H__
#define __DEV_LOG_USART_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdio.h>
/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/
#define DEV_LOG_USART_OUTPUT(color, ...)  \
do{                                      \
    if(PRINTF_COLOR_ENABLE)              \
    {                                    \
        printf("%s",color );             \
    }                                    \
    printf(__VA_ARGS__);                 \
}while(0)                            

    
#define DEV_LOG_USART_INIT()           \
do{                                   \
    dev_log_usart_init();              \
}while(0)                            

#define DEV_LOG_USART_DEINIT()           \
do{                                   \
    dev_log_usart_deinit();            \
}while(0)    
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
void dev_log_usart_init(void);
void dev_log_usart_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __DEV_LOG_USART_H__ */
