/**
 * @file app_lpuart.h
 
  *
  */
#ifndef __APP_LPUART_H__
#define __APP_LPUART_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes -----------------------------------------------------------------*/
#include "device.h"
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/    
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
void app_lpuart_init(void);
void app_lpuart_send_data(const uint8_t *data,uint16_t len);
void app_lpuart_receive_data(uint8_t *p_data,uint16_t len);

void app_lpuart_output_demo(void);
#ifdef __cplusplus
}
#endif

#endif /* __APP_LPUART_H__ */
