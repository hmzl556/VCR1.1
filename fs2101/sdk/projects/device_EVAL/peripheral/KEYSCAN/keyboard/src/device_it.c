/**
 * @file device_it.c
  *
  */
#include "device_it.h"
#include "main.h"

/** @addtogroup device_StdPeriph_Template
 * @{
 */

/******************************************************************************/
/*            Cortex-M0 Processor Exceptions Handlers                         */
/******************************************************************************/

/**
 * @brief  This function handles NMI exception.
 */
void NMI_Handler(void)
{
}

/**
 * @brief  This function handles Hard Fault exception.
 */
void HardFault_Handler(void)
{
    /* Go to infinite loop when Hard Fault exception occurs */
    while (1)
    {
    }
}

/**
 * @brief  This function handles SVCall exception.
 */
void SVC_Handler(void)
{
}

/**
 * @brief  This function handles PendSV_Handler exception.
 */
void PendSV_Handler(void)
{
}

/**
 * @brief  This function handles SysTick Handler.
 */
void SysTick_Handler(void)
{
}

/**
 * @brief  This function handles DMA interrupt request defined in main.h .
 */
void DMA_IRQ_HANDLER(void)
{
}

/******************************************************************************/
/*                 device Peripherals Interrupt Handlers                     */
/*  Add here the Interrupt Handler for the used peripheral(s) (PPP), for the  */
/*  available peripheral interrupt handler's name please refer to the startup */
/*  file (startup_device.s).                                                 */
/******************************************************************************/

/**
 * @brief  This function handles PPP interrupt request.
 */
/*void PPP_IRQHandler(void)
{
}*/

void KEYSCAN_IRQHandler(void)
{
    uint32_t key_data[5] = {0};
    uint8_t  num;
    if(KEYSCAN_GetInterruptState() == SET)
    {
        KEYSCAN_ClearInterrupt();
    }
    
    if(EXTI_GetITStatus(EXTI_LINE13))
    {
        EXTI_ClrITPendBit(EXTI_LINE13);
    }
    
    KEYSCAN_ReadKeyData(key_data);
    #if 0
    log_info("REG data: ");
    log_info("0x%08x,", key_data[0]);
    log_info("0x%08x,", key_data[1]);
    log_info("0x%08x,", key_data[2]);
    log_info("0x%08x,", key_data[3]);
    log_info("0x%08x ", key_data[4]);
    log_info("\r\n");
    #endif
    
    for(num = 1; num < KEYSCAN_KEY_MAX; num++)
    {
        if(memcmp(key_data,&keyscan_map[num][0],(KEYSCAN_INFO_CHECK<<2)) == 0)
        {
            break;
        }
    }
    
    if(num != KEYSCAN_KEY_MAX)
    {
        #if 1
        extern uint16_t key_receive ;
        key_receive = num;
        #else
        log_info("Detect key %d Pressed!\r\n", num);
        #endif
    }
}
