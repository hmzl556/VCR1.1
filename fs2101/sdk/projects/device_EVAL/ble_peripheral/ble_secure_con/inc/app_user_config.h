/**
 * @file app_user_config.h
 
  *
  */

#ifndef _APP_USER_CONFIG_H_
#define _APP_USER_CONFIG_H_

#include "dev_adv_data_def.h"

/* Device name */
#define CUSTOM_DEVICE_NAME                  "DEV_SEC"

/* adv configer*/
#define CUSTOM_ADV_FAST_INTERVAL               160                                        /**< Fast advertising interval (in units of 0.625 ms. This value corresponds to 100 ms.). */
#define CUSTOM_ADV_SLOW_INTERVAL               3200                                       /**< Slow advertising interval (in units of 0.625 ms. This value corresponds to 2 seconds). */

#define CUSTOM_ADV_FAST_DURATION               0//30                                         /**< The advertising duration of fast advertising in units of 1 seconds. maximum is 655 seconds */
#define CUSTOM_ADV_SLOW_DURATION               180                                        /**< The advertising duration of slow advertising in units of 1 seconds. maximum is 655 seconds */

// Advertise data
#define CUSTOM_USER_ADVERTISE_DATA \
            "\x03"\
            ADV_TYPE_SERVICE_DATA_16BIT_UUID\
            ADV_UUID_DEVICE_INFORMATION_SERVICE\

#define CUSTOM_USER_ADVERTISE_DATA_LEN (sizeof(CUSTOM_USER_ADVERTISE_DATA)-1)

// Scan response data
#define CUSTOM_USER_ADV_SCNRSP_DATA  \
            "\x06"\
            ADV_TYPE_MANUFACTURER_SPECIFIC_DATA\
            "\xff\xffMFG"

// Scan response data length- maximum 31 bytes
#define CUSTOM_USER_ADV_SCNRSP_DATA_LEN (sizeof(CUSTOM_USER_ADV_SCNRSP_DATA)-1)

/*  connection config  */
#define MIN_CONN_INTERVAL                   15                                         /**< Minimum connection interval (15 ms) */
#define MAX_CONN_INTERVAL                   30                                         /**< Maximum connection interval (30 ms). */
#define SLAVE_LATENCY                       0                                          /**< Slave latency. */
#define CONN_SUP_TIMEOUT                    5000                                       /**< Connection supervisory timeout (5000ms). */

#define FIRST_CONN_PARAMS_UPDATE_DELAY      (5000)                                     /**<  Time of initiating event to update connection params (5 seconds). */

//sec config
#define SEC_PARAM_IO_CAPABILITIES           GAP_IO_CAP_DISPLAY_ONLY                     /**< No I/O capabilities. (@enum gap_io_cap) */
#define SEC_PARAM_OOB                       0                                           /**< Out Of Band data not available. */
#define SEC_PARAM_KEY_SIZE                  16                                          /**< Minimum encryption key size. 7 to 16 */
#define SEC_PARAM_BOND                      1                                           /**< Perform bonding. */
#define SEC_PARAM_MITM                      1                                           /**< Man In The Middle protection not required. */
#define SEC_PARAM_LESC                      1                                           /**< LE Secure Connections not enabled. */
#define SEC_PARAM_KEYPRESS                  0                                           /**< Keypress notifications not enabled. */
#define SEC_PARAM_IKEY                      GAP_KDIST_IDKEY                             /**< Initiator Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_RKEY                      GAP_KDIST_ENCKEY                            /**< Responder Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_SEC_MODE_LEVEL            GAP_SEC1_SEC_CON_PAIR_ENC                   /**< Device security requirements (minimum security level). (@enum see gap_sec_req) */

//bond conifg
#define MAX_BOND_PEER                       5
#define BOND_STORE_ENABLE                   1
#define BOND_DATA_BASE_ADDR                 0x0103B000

//LESC
#define CFG_ECCH                (1)
#define BLE_APP_SEC_CON         (1)  
#define _PATCH_ENC_RESPONDSE_   (1)

#define AES_DECRYPT_ENABLE      (1)

/* profiles config  */
#define CFG_APP_DIS       1
#define CFG_PRF_DISS      1
//#define CFG_APP_BATT    1
//#define CFG_PRF_BASS    1 
#define CFG_PRF_RDTSS     1

#ifdef BLE_OTA_ENABLE
#define CFG_APP_DEV_IUS     1
#endif

/* User config  */

#define DEV_LOG_ERROR_ENABLE      1
#define DEV_LOG_WARNING_ENABLE    1
#define DEV_LOG_INFO_ENABLE       1
#define DEV_LOG_DEBUG_ENABLE      0

#define DEV_LOG_LPUART_ENABLE     1

#define DEV_TIMER_ENABLE          1

#define FIRMWARE_VERSION         "1.0.0"
#define HARDWARE_VERSION         "1.0.0"

#endif // _APP_USER_CONFIG_H_
