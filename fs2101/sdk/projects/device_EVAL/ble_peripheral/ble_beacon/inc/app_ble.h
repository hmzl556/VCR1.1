/**
 * @file dev_ble.h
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
	APP_KEY_DETECTED,
    APP_CUSTS_TEST_EVT,
  
};

/* ble application initialization */
void app_ble_init(void);
void app_ble_gap_params_init(void);
void app_ble_adv_init(void);

void app_key1_press_handler(void);
void app_key2_press_handler(void);
//void app_keyAB_press_handler(void);
void app_keyA_press_handler(void);
void app_keyB_press_handler(void);
#ifdef __cplusplus
}
#endif

#endif /* __APP_BLE_H__ */
