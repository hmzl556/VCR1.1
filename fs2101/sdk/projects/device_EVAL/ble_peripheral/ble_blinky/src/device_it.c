/**
 * @file device_it.c
  *
  */
#include "device_it.h"
#include "dev_log.h"
#include "app_lpuart.h"
#include "app_gpio.h"
#include "app_rtc.h"
#include "app_ble.h"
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
 * @brief  This function handles PPP interrupt request.
 */
/*void PPP_IRQHandler(void)
{
}*/

/**
 * @brief  LPUART interrupt handler
 * @param  
 * @return 
 * @note   
 */
void LPUART1_IRQHandler(void)
{
    uint8_t data; 
    while (LPUART_GetFlagStatus(LPUART1, LPUART_FLAG_FIFO_NE) != RESET)
    {
        /* Read one byte from the receive data register */
        data = LPUART_ReceiveData(LPUART1);
        app_lpuart_receive_data(&data,1);
    }
}

/**
 * @brief  EXTI4_12 interrupt handler
 * @param  
 * @return 
 * @note   
 */
void EXTI4_12_IRQHandler(void)
{
    /* EXTI_LINE10 as LPUART Wakeup */
    if ( EXTI_GetITStatus(EXTI_LINE10)!= RESET)
    {
        EXTI_ClrITPendBit(EXTI_LINE10);
    }
}

/**
 * @brief  External lines 1 interrupt. It will avtive rwip_schedule.
 */
void EXTI0_1_IRQHandler(void)
{
    if ( EXTI_GetITStatus(KEY1_INPUT_EXTI_LINE)!= RESET)
    {
        ke_msg_send_basic(APP_BUTTON_1_EVT,TASK_APP,TASK_APP);
        EXTI_ClrITPendBit(KEY1_INPUT_EXTI_LINE);
    }
}

/**
 * @brief  External lines 2 interrupt. It will avtive rwip_schedule.
 */
void EXTI2_3_IRQHandler(void)
{
    if ( EXTI_GetITStatus(KEY2_INPUT_EXTI_LINE)!= RESET)
    {
        ke_msg_send_basic(APP_BUTTON_2_EVT,TASK_APP,TASK_APP);
        EXTI_ClrITPendBit(KEY2_INPUT_EXTI_LINE);
    }
}

/**
 * @brief  This function handles RTC interrupt request.
 */

void RTC_IRQHandler(void)
{
    if (RTC_GetITStatus(RTC_INT_ALRA) != RESET)
    {
        RTC_ClrIntPendingBit(RTC_INT_ALRA);
        DEV_LOG_INFO("%s->Alarm\r\n",__func__);
        RTC_TimeShow();
    }
    if (RESET != EXTI_GetITStatus(EXTI_LINE8))
    {
        EXTI_ClrITPendBit(EXTI_LINE8);
    }
    #ifndef SLEEP_LP_TIMER_ENABLE
    if (RTC_GetITStatus(RTC_INT_WUT) != RESET)
    {
        RTC_ClrIntPendingBit(RTC_INT_WUT);
        DEV_LOG_INFO("%s->WakeUp\r\n",__func__);
    }
    if (RESET != EXTI_GetITStatus(EXTI_LINE9))
    {
        EXTI_ClrITPendBit(EXTI_LINE9);
    }
    #endif
}
