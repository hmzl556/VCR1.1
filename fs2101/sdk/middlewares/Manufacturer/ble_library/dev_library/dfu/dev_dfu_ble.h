/**
 * @file dev_dfu_ble.h
 
  *
  */

 /** @addtogroup 
 * @{
 */
#ifndef __DEV_DFU_BLE_H__
#define __DEV_DFU_BLE_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
typedef struct{
    uint32_t start_address;
    uint32_t size;
    uint32_t crc;
    uint32_t version;
}Dfu_setting_bank_t;

typedef struct{

    uint32_t crc;
    Dfu_setting_bank_t app1;
    Dfu_setting_bank_t app2;
    Dfu_setting_bank_t image_update;
    uint8_t signature[64];
}Dfu_setting_t;
/* Public define ------------------------------------------------------------*/  
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
void dev_dfu_ble_handler_cc(uint8_t const *input, uint8_t input_len, uint8_t *output, uint8_t *output_len);
void dev_dfu_ble_handler_rc(uint8_t const  *input, uint32_t input_len);
void dev_dfu_ble_handler_conn_param_update(uint8_t status);
void dev_dfu_ble_handler_mtu_update(uint8_t status);

#ifdef __cplusplus
}
#endif

#endif //__DEV_DFU_BLE_H__
