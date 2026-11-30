/**
 * @file app_rdtsc.h
 
 * @version v1.0.0
 *
  */


#ifndef APP_RDTSC_H_
#define APP_RDTSC_H_

/**
 * @addtogroup APP
 * @ingroup RICOW
 *
 * @brief
 *
 * @{
 **/

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"     // SW configuration

#if (BLE_RDTS_CLIENT)


/// Table of message handlers
extern const struct app_subtask_handlers app_rdtsc_handlers;

void app_rdtsc_init(void);
void app_rdtsc_add_rdts(void);
void app_rdtsc_enable_prf(uint8_t conidx);
void user_send_ble_data(const uint8_t *data, uint16_t length);

#endif //BLE_RDTS_CLIENT

/// @} APP

#endif // APP_RDTSC_H_
