/**
 * @file dev_ble_task.h
 
  *
  */

#ifndef _DEV_BLE_TASK_H_
#define _DEV_BLE_TASK_H_

/**
 * @addtogroup APPTASK Task
 * @ingroup APP
 * @brief Routes ALL messages to/from APP block.
 *
 * The APPTASK is the block responsible for bridging the final application with the
 * RWBLE software host stack. It communicates with the different modules of the BLE host,
 * i.e. @ref SMP, @ref GAP and @ref GATT.
 *
 * @{
 **/

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"             // SW configuration

#if (BLE_APP_PRESENT)
#include "global_func.h"

/* Define ------------------------------------------------------------*/

/// Number of APP Task Instances
#define APP_IDX_MAX                 (1)

#ifndef DEV_LSI_CALIB_EN
#define DEV_LSI_CALIB_EN 1
#endif
#define LSI_CLOCK_CNT_CYCLES        (126)
#define LSI_CLOCK_EVENT_INTV        (5)  //1000/(32000/126)
#define LSI_CLOCK_CALIB_TIMES       (500)
/* Typedef -----------------------------------------------------------*/
 
 /// Process event response
enum process_event_response
{
    /// Handled
    PR_EVENT_HANDLED = 0,

    /// Unhandled
    PR_EVENT_UNHANDLED
};

/// States of APP task
enum app_state
{
    /// Initialization state
    APP_INIT,
    /// Database create state
    APP_CREATE_DB,
    /// Ready State
    APP_READY,
    /// Connected state
    APP_CONNECTED,

    /// Number of defined states.
    APP_STATE_MAX
};

/// APP Task messages
/*@TRACE*/
enum app_msg_id
{
    APP_DUMMY_MSG = TASK_FIRST_MSG(TASK_ID_APP),
    APP_LSI_CALIB_EVT,
    APP_PARAMS_UPDATE_EVT,
    APP_INIT_TIMEOUT_EVT,
    APP_BOND_STORE_EVT,
    #if (BLE_APP_DEV_IUS)    
    APP_DFU_BLE_RESET_TIMER,
    #endif
    #if (DEV_TIMER_ENABLE)
    /*ns timer*/
    APP_CANCEL_TIMER,
    APP_MODIFY_TIMER,
    //Do not alter the order of the next messages
    //they are considered a range
    DEV_TIMER_API_MES0,
    DEV_TIMER_API_MES1=DEV_TIMER_API_MES0+1,
    DEV_TIMER_API_MES2=DEV_TIMER_API_MES0+2,
    DEV_TIMER_API_MES3=DEV_TIMER_API_MES0+3,
    DEV_TIMER_API_MES4=DEV_TIMER_API_MES0+4,
    DEV_TIMER_API_MES5=DEV_TIMER_API_MES0+5,
    DEV_TIMER_API_MES6=DEV_TIMER_API_MES0+6,
    DEV_TIMER_API_MES7=DEV_TIMER_API_MES0+7,
    DEV_TIMER_API_MES8=DEV_TIMER_API_MES0+8,
    DEV_TIMER_API_MES9=DEV_TIMER_API_MES0+9,
    DEV_TIMER_API_LAST_MES=DEV_TIMER_API_MES9,
    #endif //DEV_TIMER_ENABLE
    
    #if (DEV_RF_CTRL_ENABLE)     
    APP_RF_TX_END_MSG       = 0xC0,
    APP_RF_RX_END_MSG       = 0xC1,
    APP_RF_RX_DATA_MSG      = 0xC2,
    APP_RF_INTV_TIMER       = 0xC3,
    //keep APP_FREE_EVE_FOR_USER as last event
    APP_RF_RX_WIND_TIMER    = 0xC4,
    #endif 
    APP_FREE_EVE_FOR_USER,
		
};

struct  app_rf_rx_msg
{
    int8_t  rssi;
    uint8_t length;
    uint8_t data[];
};

/* Public variables ---------------------------------------------------------*/

/// @} APPTASK

#endif //(BLE_APP_PRESENT)

#endif // _DEV_BLE_TASK_H_
