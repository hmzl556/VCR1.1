/**
 * @file app_hrps.h
 
  *
  */

#ifndef APP_HRPS_H_
#define APP_HRPS_H_

/**
 * @addtogroup APP
 *
 * @brief Heart Rate Application Module Entry point.
 *
 * @{
 **/

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"     // SW Configuration

#if (BLE_APP_HRPS)

#include <stdint.h>

/* Define ------------------------------------------------------------*/

#define APP_HRPS_FEATURES       (0x04)      //HRPS ALL FEATURES 0x07

#define HEART_RATE_SEND_DELAY   1000        

enum hrps_cfg
{
    HRPS_CFG_NTF_EN = 1,
};

/// Heart Rate Application Module Environment Structure
struct app_hrps_env_tag
{
    /// Connection handle
    uint8_t conidx;
    /// Heart Rate Value
    uint8_t hrps_value;
};

/// Heart Rate Application environment
extern struct app_hrps_env_tag app_hrps_env;

extern uint16_t heart_rate_timer_id;

/* Public variables ---------------------------------------------------------*/

/// Table of message handlers
extern const struct app_subtask_handlers app_hrps_handlers;

/* Public function prototypes -----------------------------------------------*/

/**
 * @brief Initialize Heart Rate Service Application
 **/
void app_hrps_init(void);

/**
 * @brief Add a Heart Rate Service in the DB
 **/
void app_hrps_add_hrps(void);

/**
 * @brief Enable the Heart Rate profile
 **/
void app_hrps_enable_prf(uint8_t conidx, uint8_t cfg);

/**
 * @brief Send heart rate value
 */
void app_heart_rate_send(uint16_t heart_rate);

/**
 * @brief Send heart rate value periodically
 */
void app_heart_rate_timeout_handler(void);

#endif //BLE_APP_HRPS

/// @} APP

#endif //APP_HRPS_H_
