/**
 * @file device_crc.h
 
  *
  */
#ifndef __DEVICE_CRC_H__
#define __DEVICE_CRC_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

/** @addtogroup device_StdPeriph_Driver
 * @{
 */

/** @addtogroup CRC
 * @{
 */

/** @addtogroup CRC_Exported_Types
 * @{
 */
/** @addtogroup CRC_Exported_Constants
 * @{
 */
/** @addtogroup CRC_Exported_Macros
 * @{
 */
/** @addtogroup CRC_Exported_Functions
 * @{
 */

void CRC32_ResetCrc(void);
uint32_t CRC32_CalcCrc(uint32_t Data);
uint32_t CRC32_CalcBufCrc(uint32_t pBuffer[], uint32_t BufferLength);
uint32_t CRC32_GetCrc(void);
void CRC32_SetIDat(uint8_t IDValue);
uint8_t CRC32_GetIDat(void);

uint16_t CRC16_CalcBufCrc(uint8_t pBuffer[], uint32_t BufferLength);
uint16_t CRC16_CalcCRC(uint8_t Data);

#ifdef __cplusplus
}
#endif

#endif /* __DEVICE_CRC_H__ */
