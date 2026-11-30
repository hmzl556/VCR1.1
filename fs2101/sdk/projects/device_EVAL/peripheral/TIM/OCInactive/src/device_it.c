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

/******************************************************************************/
/*                 device Peripherals Interrupt Handlers                     */
/*  Add here the Interrupt Handler for the used peripheral(s) (PPP), for the  */
/*  available peripheral interrupt handler's name please refer to the startup */
/*  file (startup_device.s).                                                 */
/******************************************************************************/

/**
 * @brief  This function handles TIM3 global interrupt request.
 */
void TIM3_IRQHandler(void)
{
    if (TIM_GetIntStatus(TIM3, TIM_INT_CC1) != RESET)
    {
        /* Clear TIM3 Capture Compare1 interrupt pending bit*/
        TIM_ClrIntPendingBit(TIM3, TIM_INT_CC1);

        /* PB4 turnoff after 1000 ms */
        GPIO_ResetBits(GPIOB, GPIO_PIN_4);
    }
    else if (TIM_GetIntStatus(TIM3, TIM_INT_CC2) != RESET)
    {
        /* Clear TIM3 Capture Compare2 interrupt pending bit*/
        TIM_ClrIntPendingBit(TIM3, TIM_INT_CC2);

        /* PB5 turnoff after 500 ms */
        GPIO_ResetBits(GPIOB, GPIO_PIN_5);
    }
    else if (TIM_GetIntStatus(TIM3, TIM_INT_CC3) != RESET)
    {
        /* Clear TIM3 Capture Compare3 interrupt pending bit*/
        TIM_ClrIntPendingBit(TIM3, TIM_INT_CC3);

        /* PB6 turnoff after 250 ms */
        GPIO_ResetBits(GPIOB, GPIO_PIN_6);
    }
    else
    {
        /* Clear TIM3 Capture Compare4 interrupt pending bit*/
        TIM_ClrIntPendingBit(TIM3, TIM_INT_CC4);

        /* PB7 turnoff after 125 ms */
        GPIO_ResetBits(GPIOB, GPIO_PIN_7);
    }
}
