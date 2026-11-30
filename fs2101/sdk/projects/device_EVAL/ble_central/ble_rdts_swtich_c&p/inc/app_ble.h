/**
 * @file dev_ble.h
 
 * @version v1.0.0
 *
  */
#ifndef __APP_BLE_H__
#define __APP_BLE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "dev_ble.h"
#include "dev_ble_task.h"   
    
/// User Task messages
enum user_msg_id
{
    APP_USER_DEMO_EVE = APP_FREE_EVE_FOR_USER,
    APP_UART_TX_EVT,
    APP_SWITCH_MODE,
    APP_SWITCH_CMD,
  
};

/* ble application initialization */
void app_ble_master_init(void);

void app_ble_slave_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_BLE_H__ */
