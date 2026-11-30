/**
 * @file device_it.c
  *
  */
#include "device_it.h"
#include "main.h"
#include "app_adc.h"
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

/******************************************************************************/
/*                 device Peripherals Interrupt Handlers                     */
/*  Add here the Interrupt Handler for the used peripheral(s) (PPP), for the  */
/*  available peripheral interrupt handler's name please refer to the startup */
/*  file (startup_device.s).                                                 */
/******************************************************************************/

/**
 * @brief  External lines 0 to 1 interrupt.
 */
void EXTI0_1_IRQHandler(void)
{
    extern uint8_t key1_flag;
    if (RESET != EXTI_GetITStatus(KEY1_INPUT_EXTI_LINE))
    {
        key1_flag = 1;
        EXTI_ClrITPendBit(KEY1_INPUT_EXTI_LINE);
    }
}

/**
 * @brief  External lines 2 to 3 interrupt.
 */
void EXTI2_3_IRQHandler(void)
{

    extern uint8_t key2_flag;
    if (RESET != EXTI_GetITStatus(KEY2_INPUT_EXTI_LINE))
    {
        key2_flag = 1;
        EXTI_ClrITPendBit(KEY2_INPUT_EXTI_LINE);
    }
}

/**
 * @brief  This function handles RTC WakeUp interrupt request.
 */

void RTC_IRQHandler(void)
{
   
    if (RESET != EXTI_GetITStatus(EXTI_LINE9))
    {
        if (RTC_GetITStatus(RTC_INT_WUT) != RESET)
        {
            RTC_ClrIntPendingBit(RTC_INT_WUT);
        }
        EXTI_ClrITPendBit(EXTI_LINE9);
    }
}

/**
 * @brief  This function handles PPP interrupt request.
 */
/*void PPP_IRQHandler(void)
{
}*/
