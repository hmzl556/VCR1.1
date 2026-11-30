/**
 * @file app_dis.h
 
  *
  */

#ifndef APP_DIS_H_
#define APP_DIS_H_

/**
 * @addtogroup APP
 *
 * @brief Device Information Application Module Entry point.
 *
 * @{
 **/

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"     // SW Configuration

#if (BLE_APP_DIS)

#include <stdint.h>

/* Define ------------------------------------------------------------*/

/// Manufacturer Name Value
#define APP_DIS_MANUFACTURER_NAME       ("Manufacturer")
#define APP_DIS_MANUFACTURER_NAME_LEN   (12)

/// Model Number String Value
#define APP_DIS_MODEL_NB_STR            ("DEV-BLE-10")
#define APP_DIS_MODEL_NB_STR_LEN        (10)

/// Serial Number
#define APP_DIS_SERIAL_NB_STR           ("1.0.0.0-LE")
#define APP_DIS_SERIAL_NB_STR_LEN       (10)

/// Firmware Revision
#define APP_DIS_FIRM_REV_STR            ("1.0.0")
#define APP_DIS_FIRM_REV_STR_LEN        (5)

/// System ID Value - LSB -> MSB
#define APP_DIS_SYSTEM_ID               ("\x00\x00\x00\x00\x00\x00\x00\x00")
#define APP_DIS_SYSTEM_ID_LEN           (8)

/// Hardware Revision String
#define APP_DIS_HARD_REV_STR           ("1.0.0")
#define APP_DIS_HARD_REV_STR_LEN       (5)

/// Software Revision String
#define APP_DIS_SW_REV_STR              ("1.0.0")
#define APP_DIS_SW_REV_STR_LEN          (5)

/// IEEE
#define APP_DIS_IEEE                    ("\x00\x00\x00\x00\x00\x00")
#define APP_DIS_IEEE_LEN                (6)

/**
 * PNP ID Value - LSB -> MSB
 *      Vendor ID Source : 0x01 (Bluetooth SIG assigned Vendor ID value)
 *      Vendor ID : 0x1234      (Generic Vendor)
 *      Product ID : 0x0078
 *      Product Version : 0x0001
 */
#define APP_DIS_PNP_ID               ("\x00\x00\x00\x00\x00\x00\x00")
#define APP_DIS_PNP_ID_LEN           (7)

#if (BLE_APP_HID)
#define APP_DIS_FEATURES             (DIS_MANUFACTURER_NAME_CHAR_SUP_BIT |\
                                      DIS_MODEL_NB_STR_CHAR_SUP_BIT      |\
                                      DIS_SYSTEM_ID_CHAR_SUP_BIT         |\
                                      DIS_PNP_ID_CHAR_SUP_BIT)
    
#else
#define APP_DIS_FEATURES             (DIS_ALL_FEAT_SUP)
#endif //(BLE_APP_HID)

/* Public variables ---------------------------------------------------------*/

/// Table of message handlers
extern const struct app_subtask_handlers app_dis_handlers;

/* Public function prototypes -----------------------------------------------*/

/**
 * @brief Initialize Device Information Service Application
 **/
void app_dis_init(void);

/**
 * @brief Add a Device Information Service instance in the DB
 **/
void app_dis_add_dis(void);

/**
 * @brief Enable the Device Information Service
 **/
void app_dis_enable_prf(uint16_t conhdl);

#endif //BLE_APP_DIS

/// @} APP

#endif //APP_DIS_H_
