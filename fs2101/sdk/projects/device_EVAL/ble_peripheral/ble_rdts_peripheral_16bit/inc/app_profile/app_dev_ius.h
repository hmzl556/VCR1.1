/**
 * @file app_dev_ius.h
 
  *
  */

#ifndef __APP_DEV_IUS_H__
#define __APP_DEV_IUS_H__

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"     // SW configuration

#include "prf_types.h"
#include "prf.h"

#if (BLE_APP_DEV_IUS)
/* Public typedef -----------------------------------------------------------*/
enum
{
    DEV_IUS_IDX_SVC,
        
    DEV_IUS_IDX_RC_CHAR,
    DEV_IUS_IDX_RC_VAL,
      DEV_IUS_IDX_RC_CFG,
        
      DEV_IUS_IDX_CC_CHAR,
    DEV_IUS_IDX_CC_VAL,
    DEV_IUS_IDX_CC_CFG,
        
    DEV_IUS_IDX_NB,
};

/* Public define ------------------------------------------------------------*/
#define SERVICE_DEV_IUS       {0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,  0x01,0x00,  0x11,0x11}        
#define CHAR_DEV_IUS_RC       {0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11  ,0x02,0x00,  0x11,0x11}     
#define CHAR_DEV_IUS_CC       {0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11  ,0x03,0x00,  0x11,0x11}        

/* Public macro -------------------------------------------------------------*/
/* Public variables ---------------------------------------------------------*/
extern struct attm_desc_128 dev_ius_att_db[DEV_IUS_IDX_NB];
/* Public function prototypes -----------------------------------------------*/
extern const struct app_subtask_handlers dev_ius_app_handlers;

void dev_ble_ius_app_cc_send(uint8_t *p_data, uint16_t length);
void app_dev_ius_add_dev_ius(void);
void app_dev_ius_init(void);

#endif //BLE_APP_DEV_IUS

#endif //__APP_DEV_IUS_H__
