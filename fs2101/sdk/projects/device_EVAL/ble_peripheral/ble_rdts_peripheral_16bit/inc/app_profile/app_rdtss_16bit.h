/**
 * @file app_rdtss_16bit.h
 
  *
  */

#ifndef APP_RDTSS_16BIT_H_
#define APP_RDTSS_16BIT_H_

/**
 * @addtogroup APP
 * @ingroup RICOW
 *
 * @brief Battery Application Module entry point
 *
 * @{
 **/

/* Includes ------------------------------------------------------------------*/

#include "rwip_config.h"     // SW configuration

#if (BLE_RDTSS_16BIT_SERVER)

/// Manufacturer Name Value
#define APP_RDTSS_16BIT_MANUFACTURER_NAME       ("Manufacturer")
#define APP_RDTSS_16BIT_MANUFACTURER_NAME_LEN   (12)

#define ATT_SERVICE_AM_SPEED_16          0xAA11           /*!< Service UUID */
#define ATT_CHAR_AM_SPEED_WRITE_16       0xAA12           /*!< Characteristic value UUID */
#define ATT_CHAR_AM_SPEED_NTF_16         0xAA13           /*!< Characteristic value UUID */

/// rdtss 16bit uuid Service Attributes Indexes
enum
{
    RDTSS_16BIT_IDX_SVC,
    
    RDTSS_16BIT_IDX_WRITE_CHAR,
    RDTSS_16BIT_IDX_WRITE_VAL,
    RDTSS_16BIT_IDX_WRITE_CFG,
    
    RDTSS_16BIT_IDX_NTF_CHAR,
    RDTSS_16BIT_IDX_NTF_VAL,
    RDTSS_16BIT_IDX_NTF_CFG,
    
    RDTSS_16BIT_IDX_NB,
};

/**
 * @brief Initialize Device Information Service Application
 **/
void app_rdtss_16bit_init(void);

/**
 * @brief Add a Device Information Service instance in the DB
 **/
void app_rdtss_16bit_add_rdtss_16bit(void);

void rdtss_16bit_send_notify(uint8_t *data, uint16_t length);

#endif //BLE_RDTSS_16BIT_SERVER

/// @} APP

#endif // APP_RDTSS_16BIT_H_
