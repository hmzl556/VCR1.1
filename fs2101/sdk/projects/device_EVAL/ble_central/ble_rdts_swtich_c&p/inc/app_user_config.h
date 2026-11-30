/**
 * @file app_user_config.h
 
 * @version v1.0.0
 *
  */

#ifndef _APP_USER_CONFIG_H_
#define _APP_USER_CONFIG_H_
#include "dev_adv_data_def.h"
/* Device name */
#define CUSTOM_DEVICE_NAME                  "DEV_RDTS_P"                                  /**<The device name of this device*/

/* adv configer*/
#define CUSTOM_ADV_FAST_INTERVAL               160                                        /**< Fast advertising interval (in units of 0.625 ms. This value corresponds to 100 ms.). */
#define CUSTOM_ADV_SLOW_INTERVAL               3200                                       /**< Slow advertising interval (in units of 0.625 ms. This value corresponds to 2 seconds). */

#define CUSTOM_ADV_FAST_DURATION               0//30                                         /**< The advertising duration of fast advertising in units of 1 seconds. maximum is 655 seconds */
#define CUSTOM_ADV_SLOW_DURATION               180                                        /**< The advertising duration of slow advertising in units of 1 seconds. maximum is 655 seconds */

// Advertise data
#define CUSTOM_USER_ADVERTISE_DATA \
            "\x03" \
            ADV_TYPE_SERVICE_DATA_16BIT_UUID \
            ADV_UUID_DEVICE_INFORMATION_SERVICE


#define CUSTOM_USER_ADVERTISE_DATA_LEN (sizeof(CUSTOM_USER_ADVERTISE_DATA)-1)

// Scan response data
#define CUSTOM_USER_ADV_SCNRSP_DATA  \
            "\x06"\
            ADV_TYPE_MANUFACTURER_SPECIFIC_DATA\
            "\xff\xffMFG"

// Scan response data length- maximum 31 bytes
#define CUSTOM_USER_ADV_SCNRSP_DATA_LEN (sizeof(CUSTOM_USER_ADV_SCNRSP_DATA)-1)



/*  connection config  */
#define MIN_CONN_INTERVAL                   15                                        /**< Minimum connection interval (15 ms) */
#define MAX_CONN_INTERVAL                   30                                         /**< Maximum connection interval (30 ms). */
#define SLAVE_LATENCY                       0                                          /**< Slave latency. */
#define CONN_SUP_TIMEOUT                    5000                                       /**< Connection supervisory timeout (5000ms). */

#define FIRST_CONN_PARAMS_UPDATE_DELAY      (5000)                                     /**<  Time of initiating event to update connection params (5 seconds). */

//sec config
#define SEC_PARAM_IO_CAPABILITIES           GAP_IO_CAP_NO_INPUT_NO_OUTPUT               /**< No I/O capabilities. (@enum gap_io_cap) */
#define SEC_PARAM_OOB                       0                                           /**< Out Of Band data not available. */
#define SEC_PARAM_KEY_SIZE                  16                                          /**< Minimum encryption key size. 7 to 16 */
#define SEC_PARAM_BOND                      1                                           /**< Perform bonding. */
#define SEC_PARAM_MITM                      1                                           /**< Man In The Middle protection not required. */
#define SEC_PARAM_LESC                      0                                           /**< LE Secure Connections not enabled. */
#define SEC_PARAM_KEYPRESS                  0                                           /**< Keypress notifications not enabled. */
#define SEC_PARAM_IKEY                      GAP_KDIST_NONE                              /**< Initiator Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_RKEY                      GAP_KDIST_ENCKEY                            /**< Responder Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_SEC_MODE_LEVEL            GAP_NO_SEC                                  /**< Device security requirements (minimum security level). (@enum see gap_sec_req) */

/* bond conifg */
#define MAX_BOND_PEER                       5
#define BOND_STORE_ENABLE                   0
#define BOND_DATA_BASE_ADDR                 0x0103B000

/* profiles config  */
#define CFG_PRF_RDTSC                       1
#define CFG_PRF_RDTSS                       1


/* scan config */
#define SCAN_PARAM_TYPE                     GAPM_SCAN_TYPE_OBSERVER                     /**< scan type (@enum gapm_scan_type) */ 
#define SCAN_PARAM_PROP_ACTIVE              1                                           /**< if requre scan respond data. 1:active, 0:passive*/ 
#define SCAN_PARAM_DUP_FILT_POL             GAPM_DUP_FILT_DIS                           /**< (@enum gapm_dup_filter_pol) */ 
#define SCAN_PARAM_INTV                     160                                         /**< scan interval, unit:0.625ms */ 
#define SCAN_PARAM_WD                       150                                         /**< scan window, unit:0.625ms */ 
#define SCAN_PARAM_DURATION                 0                                           /**< scan duration, unit:10ms, 0 mean forever */ 
#define SCAN_PARAM_CONNECT_EN               true 

/* User config  */
#define DEV_LOG_ERROR_ENABLE                 1
#define DEV_LOG_WARNING_ENABLE               1
#define DEV_LOG_INFO_ENABLE                  1
#define DEV_LOG_DEBUG_ENABLE                 0

#define DEV_LOG_LPUART_ENABLE                1
#define DEV_TIMER_ENABLE                     1

#define FIRMWARE_VERSION                    "1.0.0"
#define HARDWARE_VERSION                    "1.0.0"

#endif // _APP_USER_CONFIG_H_
