/**
 * @file device_qflash.h
 
  *
  */
#ifndef __DEVICE_QFLASH_H__
#define __DEVICE_QFLASH_H__

#ifdef __cplusplus
extern "C" {
#endif
    
#include "device.h"
/** @addtogroup device_StdPeriph_Driver
 * @{
 */

/** @addtogroup QFLASH
 * @{
 */
    
/** @addtogroup QFLASH_Defines
 * @{
 */ 
#define Qflash_Erase_Sector_Raw     Qflash_Erase_Sector 
#define Qflash_Write_Raw            Qflash_Write
 
#define FLASH_PAGE_SIZE             0x100
#define FLASH_SECTOR_SIZE           0x1000

#define OTP_SECTOR_SIZE                0x200
#define OTP_ADDRESS_SECTOR1            0x1000 //(Locked)
#define OTP_ADDRESS_SECTOR2            0x2000 
#define OTP_ADDRESS_SECTOR3            0x3000 
#define OTP_ADDRESS_TO_SECTOR(addr)    (addr&0x7000)
#define OTP_ADDRESS_CHECK(address) (((address>=0x1000)&&(address<0x1200))||\
                                    ((address>=0x2000)&&(address<0x2200))||\
                                    ((address>=0x3000)&&(address<0x3200)))
/** @addtogroup QFLASH_ReturnMsg
 * @{
 */
typedef enum{
    FlashOperationSuccess,
    FlashWriteRegFailed,
    FlashTimeOut,
    FlashIsBusy,
    FlashQuadNotEnable,
    FlashAddressInvalid,
}ReturnMsg; 
/** @addtogroup RCC_Exported_Functions
 * @{
 */
void Qflash_Init(void);
uint32_t Qflash_Erase_Sector(uint32_t address);
uint32_t Qflash_Write(uint32_t address, uint8_t* p_data, uint32_t len);
uint32_t Qflash_Read(uint32_t address, uint8_t* p_data, uint32_t len);

uint32_t OTPTrim_Read(uint32_t address, uint8_t* p_data, uint32_t byte_length);
uint32_t OTPTrim_Write(uint32_t address, uint8_t* p_data, uint32_t byte_length);
uint32_t OTPTrim_Erase(uint32_t address);
uint32_t OTPTrim_Lock(uint32_t address);
    
#ifdef __cplusplus
}
#endif

#endif /* __DEVICE_QFLASH_H__ */
