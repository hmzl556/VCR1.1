/**
 * @file app_dev_ius.h
 *
 * RC 服务（机顶盒通用遥控，GY/T 407-2024 键值下载 / 双控）的 GATT 定义。
 *
 * 文件名沿用 SDK 的 app_dev_ius：骨架 rc_svc_prf.c（复刻自 SDK dev_iuss.c）固定
 * #include "app_dev_ius.h"，并按 DEV_IUS_IDX_NB / SERVICE_DEV_IUS /
 * dev_ius_att_db 三个名字取用，改名会破坏骨架。语义含义见下面的编号注释。
 *
 * 服务/特征 UUID 与各特征载荷长度均取自产品固件
 * 20IWDG\bleuart\cat1\cat1\ble_rc_svc.c 与 rc_protocol.h。
 */

#ifndef __APP_DEV_IUS_H__
#define __APP_DEV_IUS_H__

/* Includes ------------------------------------------------------------------*/
#include "rwip_config.h"     // SW configuration

#include "prf_types.h"
#include "prf.h"

#if (APP_RC_SVC_ENABLE)

/* Public define ------------------------------------------------------------*/
/* 各特征载荷长度，与 bleuart\cat1\cat1\rc_protocol.h 一致 */
#define RC_READ_LEN             (61u)   /**< 0x10 设备信息块 */
#define RC_CONF_LEN             (16u)   /**< 0x12 配置帧 */
#define RC_TRANS_FRAME_MAX      (128u)  /**< 0x13 透传帧 */
#define RC_STATUS_LEN           (14u)   /**< 0x14 状态块 */
#define RC_KEY_NOTIFY_LEN       (4u)    /**< 0x15 键值上报 */

/* 128 位 UUID（LSB first），与 ble_rc_svc.c 的 gatts_* 定义逐字节对应 */
#define SERVICE_RC_SVC          {0x00,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}
#define CHAR_RC_READ            {0x10,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}
#define CHAR_RC_CONF            {0x12,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}
#define CHAR_RC_TRANS           {0x13,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}
#define CHAR_RC_STATUS          {0x14,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}
#define CHAR_RC_KEY             {0x15,0xa0,0x46,0x3f,0xc3,0xeb,0xe7,0xe4,0x6f,0x7e,0xd3,0x9a,0xa4,0x51,0xee,0x19}

/* 骨架 rc_svc_prf.c 固定读这个名字取服务 UUID */
#define SERVICE_DEV_IUS         SERVICE_RC_SVC

/* Public typedef -----------------------------------------------------------*/
/* 属性表索引。名字里的 DEV_IUS_IDX_ 是 SDK 骨架约定，后缀是 RC 服务语义。 */
enum
{
    DEV_IUS_IDX_SVC,            /**< 服务声明 */

    DEV_IUS_IDX_READ_CHAR,      /**< 0x10 特征声明 */
    DEV_IUS_IDX_READ_VAL,       /**< 0x10 设备信息（READ） */

    DEV_IUS_IDX_CONF_CHAR,      /**< 0x12 特征声明 */
    DEV_IUS_IDX_CONF_VAL,       /**< 0x12 配置帧（WRITE） */

    DEV_IUS_IDX_TRANS_CHAR,     /**< 0x13 特征声明 */
    DEV_IUS_IDX_TRANS_VAL,      /**< 0x13 透传帧（WRITE） */

    DEV_IUS_IDX_STATUS_CHAR,    /**< 0x14 特征声明 */
    DEV_IUS_IDX_STATUS_VAL,     /**< 0x14 状态块（READ + NOTIFY） */
    DEV_IUS_IDX_STATUS_CFG,     /**< 0x14 CCCD */

    DEV_IUS_IDX_KEY_CHAR,       /**< 0x15 特征声明 */
    DEV_IUS_IDX_KEY_VAL,        /**< 0x15 键值上报（NOTIFY） */
    DEV_IUS_IDX_KEY_CFG,        /**< 0x15 CCCD */

    DEV_IUS_IDX_NB,
};

/* Public variables ---------------------------------------------------------*/
extern struct attm_desc_128 dev_ius_att_db[DEV_IUS_IDX_NB];
extern const struct app_subtask_handlers dev_ius_app_handlers;

/* Public function prototypes -----------------------------------------------*/
void app_dev_ius_add_dev_ius(void);
void app_dev_ius_init(void);

/** 更新 0x10 可读块内容，len 必须为 RC_READ_LEN */
void rc_svc_set_read_block(const uint8_t *data, uint16_t len);
/** 更新 0x14 状态块内容，len 必须为 RC_STATUS_LEN */
void rc_svc_set_status_block(const uint8_t *data, uint16_t len);
/** 推送 0x14 状态块（Notify） */
void rc_svc_status_notify(void);
/** 推送 0x15 键值（Notify），载荷 4 字节 */
void rc_svc_key_notify(uint8_t key_type, uint8_t action, uint16_t key_value);

#endif //APP_RC_SVC_ENABLE

#endif //__APP_DEV_IUS_H__
