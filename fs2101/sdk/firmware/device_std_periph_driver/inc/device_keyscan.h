/**
 * @file device_keyscan.h
 
  *
  */
#ifndef __DEVICE__KEYSCAN_H__
#define __DEVICE__KEYSCAN_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

/** @addtogroup device_StdPeriph_Driver
 * @{
 */

/** @addtogroup KEYSCAN
 * @{
 */

/** @addtogroup KEYSCAN_Exported_Types
 * @{
 */

/**
 * @brief  KEYSCAN Init Structure definition
 */
typedef struct
{
    uint32_t Mask; 
    uint16_t Mode; 
    uint16_t Wts; 
    uint16_t Dts; 
    uint16_t Int_en; 
    
} KEYSCAN_InitType;

/**
 * @brief  KEYSCAN NUM enumeration
 */
typedef enum 
{
    KEY_104,
    KEY_44,
    KEY_65,
}KEY_NUM;

/**
 * @brief  KEYSCAN NUM enumeration
 */
typedef enum 
{
    MODE_FIXED_INTV,
    MODE_SW_TRIG,
    MODE_PRESS_TRIG,
}KEY_MODE;

/**
 * @brief  KEYSCAN debounce time enumeration
 */
typedef enum 
{
    DTS_10MS,
    DTS_20MS,
    DTS_40MS,
    DTS_80MS,
    DTS_160MS,
    DTS_320MS,
    DTS_640MS,
    DTS_640MS_2,
}KEY_DTS;

/**
 * @brief  KEYSCAN scan wait time enumeration
 */
typedef enum 
{
    WTS_0MS,
    WTS_32MS,
    WTS_64MS,
    WTS_96MS,
    WTS_128MS,
    WTS_160MS,
    WTS_192MS,
    WTS_224MS,
}KEY_WTS;

/**
 * @brief  KEYSCAN INT trigger enumeration
 */
typedef enum 
{
    INT_DIS,
    INT_EN,
}KEY_INT_EN;
/** @addtogroup KEYSCAN_Exported_Constants
 * @{
 */

/** @addtogroup KEYSCAN_Prescaler
 * @{
 */
/** @addtogroup KEYSCAN_Exported_Macros
 * @{
 */

#define KEYSCAN_EN_POS            0
#define KEY_MODE_POS              2
#define KEY_DTS_POS               4
#define KEY_WTS_POS               7
#define KEY_MASK_POS              10
#define KEY_SW_START_POS          12
#define KEY_INFO_CLR_POS          13
#define KEY_INT_EN_POS            22
#define KEY_IRP_POS               23
/** @addtogroup KEYSCAN_Exported_Functions
 * @{
 */
void KEYSCAN_Init(KEYSCAN_InitType* KEYSCAN_InitStruct);
void KEYSCAN_Enable(FunctionalState Cmd);
void KEYSCAN_InfoClear(void);
void KEYSCAN_SoftwareStartScan(void);
FlagStatus KEYSCAN_GetInterruptState(void);
void KEYSCAN_ClearInterrupt(void);
void KEYSCAN_ReadKeyData(uint32_t *key_data);
#ifdef __cplusplus
}
#endif

#endif /* __DEVICE__KEYSCAN_H */
