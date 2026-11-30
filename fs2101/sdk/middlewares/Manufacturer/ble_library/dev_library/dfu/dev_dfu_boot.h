/**
 * @file dev_dfu_boot.h
 
  *
  */

 /** @addtogroup 
 * @{
 */
#ifndef __DEV_DFU_BOOT_H__
#define __DEV_DFU_BOOT_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
typedef struct
{
    uint32_t start_address;
    uint32_t size;
    uint32_t crc;
    uint32_t version;
    uint32_t activation;
    uint32_t reserve[5];
}DEV_Bank_t;

typedef struct
{
    uint32_t crc;
    uint32_t master_boot_force_update;
    DEV_Bank_t app1;
    DEV_Bank_t app2;
    DEV_Bank_t ImageUpdate;
    uint8_t public_key[64];
}DEV_Bootsetting_t;
/* Public define ------------------------------------------------------------*/  
extern int Image$$ER_IROM1$$Base;
#define CURRENT_APP_START_ADDRESS                      (uint32_t)&Image$$ER_IROM1$$Base

#define DEV_MASTERBOOT_START_ADDRESS                    (0x01000000)
#define DEV_MASTERBOOT_SIZE                             (0x2000)                                                                 
#define DEV_BOOTSETTING_START_ADDRESS                   (0x01002000)
#define DEV_BOOTSETTING_SIZE                            (0x1000)
#define DEV_APP_DATA_START_ADDRESS                      (0x01003000)
#define DEV_APP_DATA_SIZE                               (0x1000)
#define DEV_APP1_START_ADDRESS                          (0x01004000)
#define DEV_APP1_DEFAULT_SIZE                           (0x1C000)
#define DEV_APP2_START_ADDRESS                          (0x01020000)
#define DEV_APP2_DEFAULT_SIZE                           (0x1C000)
#define DEV_IMAGE_UPDATE_START_ADDRESS                  (0x0103C000)
#define DEV_IMAGE_UPDATE_SIZE                           (0x4000)

#define DEV_BOOTSETTING_ACTIVATION_YES                       (0x00000001)
#define DEV_BOOTSETTING_ACTIVATION_NO                        (0xFFFFFFFF)
#define DEV_BOOTSETTING_MASTER_BOOT_FORCE_UPDATE_YES         (0x00000001)
#define DEV_BOOTSETTING_MASTER_BOOT_FORCE_UPDATE_NO          (0xFFFFFFFF)

/* Public variables ---------------------------------------------------------*/
extern DEV_Bootsetting_t dev_bootsetting;
/* Public function prototypes -----------------------------------------------*/
void dev_dfu_boot_jump(uint32_t address);
bool dev_dfu_boot_force_usart_dfu(void);

#ifdef __cplusplus
}
#endif

#endif //__DEV_DFU_BOOT_H__
