/**
 * @file app_rdtss.h
 
 * @version v1.0.1
 *
  */


#ifndef APP_RDTSS_H_
#define APP_RDTSS_H_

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

#if (BLE_RDTSS_SERVER)

/// Manufacturer Name Value
#define APP_RDTSS_MANUFACTURER_NAME       ("MFGCo1")
#define APP_RDTSS_MANUFACTURER_NAME_LEN   (6)



#define ATT_SERVICE_AM_SPEED_128          {0xAA,0xBB,0xCC,0xDD,0xEE,0xFF,  0x11,0x22,  0x33,0x44,  0x55,0x66,  0x77,0x88,0x99,0xAA}        /*!< Service UUID */
#define ATT_CHAR_AM_SPEED_WRITE_128       {0xAA,0x00,0xCC,0xDD,0xEE,0xFF,  0x11,0x22,  0x33,0x44,  0x55,0x66,  0x77,0x88,0x99,0xAA}     /*!< Characteristic value UUID */
#define ATT_CHAR_AM_SPEED_NTF_128         {0xBB,0x00,0xCC,0xDD,0xEE,0xFF,  0x11,0x22,  0x33,0x44,  0x55,0x66,  0x77,0x88,0x99,0xAA}        /*!< Characteristic value UUID */


/// rdtss Service Attributes Indexes
enum
{
    RDTSS_IDX_SVC,
    
    RDTSS_IDX_WRITE_CHAR,
    RDTSS_IDX_WRITE_VAL,
    RDTSS_IDX_WRITE_CFG,
    
    RDTSS_IDX_NTF_CHAR,
    RDTSS_IDX_NTF_VAL,
    RDTSS_IDX_NTF_CFG,
    
    RDTSS_IDX_NB,
};


/**
 * @brief Initialize Device Information Service Application
 **/
void app_rdtss_init(void);

/**
 * @brief Add a Device Information Service instance in the DB
 **/
void app_rdtss_add_rdts(void);

void rdtss_send_notify(uint8_t *data, uint16_t length);


#endif //BLE_RDTSS_SERVER

/// @} APP

#endif // APP_RDTSS_H_
