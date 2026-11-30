/**
 * @file app_user_config.h
  *
 */

#ifndef _APP_USER_CONFIG_H_
#define _APP_USER_CONFIG_H_

#include "dev_adv_data_def.h"

/* Device name */
#define CUSTOM_DEVICE_NAME                  "HID_MOUSE_KB"

/* adv configer*/
#define CUSTOM_ADV_FAST_INTERVAL               160                                        /**< Fast advertising interval (in units of 0.625 ms. This value corresponds to 100 ms.). */
#define CUSTOM_ADV_SLOW_INTERVAL               3200                                       /**< Slow advertising interval (in units of 0.625 ms. This value corresponds to 2 seconds). */

#define CUSTOM_ADV_FAST_DURATION               0//30                                         /**< The advertising duration of fast advertising in units of 1 seconds. maximum is 655 seconds */
#define CUSTOM_ADV_SLOW_DURATION               180                                        /**< The advertising duration of slow advertising in units of 1 seconds. maximum is 655 seconds */

#define CUSTOM_USER_ADVERTISE_DATA \
            "\x03"\
            ADV_TYPE_INCOMPLETE_LIST_16BIT_SERVICE_IDS\
            ADV_UUID_HUMAN_INTERFACE_DEVICE_SERVICE\
//						"\x03"\
//						ADV_TYPE_APPEARANCE\
//						ADV_APPEARANCE_HUMAN_INTERFACE_DEVICE_HID\

#define CUSTOM_USER_ADVERTISE_DATA_LEN (sizeof(CUSTOM_USER_ADVERTISE_DATA)-1)

/// Scan response data
#define CUSTOM_USER_ADV_SCNRSP_DATA  \
            "\x06"\
            ADV_TYPE_MANUFACTURER_SPECIFIC_DATA\
            "\xff\xffMFG"

/// Scan response data length- maximum 31 bytes
#define CUSTOM_USER_ADV_SCNRSP_DATA_LEN (sizeof(CUSTOM_USER_ADV_SCNRSP_DATA)-1)

/*  connection config  */
#define MIN_CONN_INTERVAL                   30                                         /**< Minimum connection interval (30 ms) */
#define MAX_CONN_INTERVAL                   50                                         /**< Maximum connection interval (50 ms). */
#define SLAVE_LATENCY                       5                                          /**< Slave latency. */
#define CONN_SUP_TIMEOUT                    5000                                        /**< Connection supervisory timeout (5000ms). */

#define FIRST_CONN_PARAMS_UPDATE_DELAY      0                                          /**<  Time of initiating event to update connection params. */

//sec config
/* Security：Just Works 配对（无配对码），与量产固件 bleuart\src\ble_gap.c 一致：
 *     gap_set_io_cap(IO_CAPABILITY_NOINPUTNOOUTPUT);
 *     gap_set_bondable(true);
 *     gap_set_sec_level(GAP_SECURITY_MODE1_LEVEL2);   // 加密但不强制 MITM
 *     gap_set_mitm_protect(false);                    // 禁用 PIN/确认交互
 * HID 特征要求加密链路，因此 SEC_MODE_LEVEL 必须是 SEC1_NOAUTH_PAIR_ENC（Mode1 Level2），
 * 若留在 GAP_NO_SEC 则 HID 服务无法访问；而 MITM=1 + DISPLAY_ONLY 会让手机弹配对码。 */
#define SEC_PARAM_IO_CAPABILITIES           GAP_IO_CAP_NO_INPUT_NO_OUTPUT               /**< Just Works：无输入输出能力 (@enum gap_io_cap) */
#define SEC_PARAM_OOB                       0                                           /**< Out Of Band data not available. */
#define SEC_PARAM_KEY_SIZE                  16                                          /**< Minimum encryption key size. 7 to 16 */
#define SEC_PARAM_BOND                      1                                           /**< Perform bonding. */
#define SEC_PARAM_MITM                      0                                           /**< 不强制 MITM，避免配对码交互 */
#define SEC_PARAM_LESC                      0                                           /**< LE Secure Connections not enabled. */
#define SEC_PARAM_KEYPRESS                  0                                           /**< Keypress notifications not enabled. */
#define SEC_PARAM_IKEY                      GAP_KDIST_NONE                              /**< Initiator Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_RKEY                      GAP_KDIST_ENCKEY                            /**< Responder Key Distribution. (@enum gap_kdist) */
#define SEC_PARAM_SEC_MODE_LEVEL            GAP_SEC1_NOAUTH_PAIR_ENC                    /**< Mode1 Level2：要求加密但不要求认证 (@enum gap_sec_req) */

//bond conifg
#define MAX_BOND_PEER                       5
#define BOND_STORE_ENABLE                   1
/* 必须与量产 flash 布局一致：BLE_BONDING_STORE_ADDR =
 *   FLASH_OTA_CFG_START(0x01072000) + FLASH_OTA_CFG_SIZE(0x1000) = 0x01073000
 * 见 bleuart\cat1\cat1\OTA\flash_layout.h。
 * 原值 0x0103B000 是 FLASH_APP2_START（OTA 暂存区），会把绑定信息写进固件镜像区。 */
#define BOND_DATA_BASE_ADDR                 0x01073000

/* profiles config  */
#define CFG_APP_DIS     1
#define CFG_PRF_DISS    1

#define CFG_APP_BATT    1
#define CFG_PRF_BASS    1 

#define CFG_PRF_HOGPD   1
#define CFG_APP_HID     1

/* RC 服务：机顶盒通用遥控（键值下载 / 双控）
 * 用独立开关，不用 SDK 的 CFG_APP_DEV_IUS —— 那个开关会让 dev_ble_task.c 牵进 DFU 模块 */
#define APP_RC_SVC_ENABLE 1

// enable this patch if your MTK phone pair fail
#define _PATCH_ENC_RESPONDSE_ 1 

/* User config  */

#define DEV_LOG_ERROR_ENABLE      1
#define DEV_LOG_WARNING_ENABLE    1
#define DEV_LOG_INFO_ENABLE       1
#define DEV_LOG_DEBUG_ENABLE      1

/* 日志输出通道：LPUART1 / PB1 (AF4) / 115200，与产品固件 bsp\common\src\co_printf.c
 * 的 BR1601A01 分支一致。USART1 默认走 PB6，与我们的串口线不匹配，故关闭。 */
#define DEV_LOG_LPUART_ENABLE     1
#define DEV_LOG_USART_ENABLE      0

#define DEV_TIMER_ENABLE          1

#define FIRMWARE_VERSION         "1.0.0"
#define HARDWARE_VERSION         "1.0.0"

#endif // _APP_USER_CONFIG_H_
