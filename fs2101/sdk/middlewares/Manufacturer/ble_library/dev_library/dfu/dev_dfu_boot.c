/**
 * @file dev_dfu_boot.c
  *
  */

/** @addtogroup 
 * @{
 */

 /* Includes ------------------------------------------------------------------*/
#include "dev_dfu_boot.h"
#include "device.h"
#include "dfu_crc.h"
#include "dev_error.h"
/* Private typedef -----------------------------------------------------------*/
typedef void (*func_ptr_t)(void);
/* Private define ------------------------------------------------------------*/
/* Private constants ---------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
DEV_Bootsetting_t dev_bootsetting __attribute__((at(DEV_BOOTSETTING_START_ADDRESS))) __attribute__((used));
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

/**
 * @brief Inter program jump function.
 * @param[in] address program flash address.
 * @return none, function will not return
 */
void dev_dfu_boot_jump(uint32_t address)
{
    
    uint32_t JumpAddress;
    func_ptr_t JumpToApplication;
    JumpAddress = *(__IO uint32_t *)(address + 4);
    JumpToApplication = (func_ptr_t)JumpAddress;
    __set_MSP(*(__IO uint32_t *)address);
    JumpToApplication();

}

/**
 * @brief Write force usart image update variable in bootsetting.
 * @param[in] none.
 * @return none
 */
bool dev_dfu_boot_force_usart_dfu(void)
{
    DEV_Bootsetting_t dev_bootsetting_tmp;
    memcpy(&dev_bootsetting_tmp,&dev_bootsetting,sizeof(DEV_Bootsetting_t));
    dev_bootsetting_tmp.master_boot_force_update = DEV_BOOTSETTING_MASTER_BOOT_FORCE_UPDATE_YES;
    dev_bootsetting_tmp.crc = dfu_crc32((uint8_t *)&dev_bootsetting_tmp.crc + 4, sizeof(DEV_Bootsetting_t) - 4);
    Qflash_Erase_Sector(DEV_BOOTSETTING_START_ADDRESS);
    Qflash_Write(DEV_BOOTSETTING_START_ADDRESS, (uint8_t *)&dev_bootsetting_tmp, sizeof(DEV_Bootsetting_t));            
    
    if(dev_bootsetting_tmp.crc == dfu_crc32((uint8_t *)((uint32_t *)(DEV_BOOTSETTING_START_ADDRESS + 4)), sizeof(DEV_Bootsetting_t) - 4))
    {
        NVIC_SystemReset();
        return ERROR_SUCCESS;
    }
    else
    {
        return ERROR_INTERNAL;
    }
}
