/**
 * @file device_it.c
  *
  */
#include "device_it.h"

/** @addtogroup device_StdPeriph_Template
 * @{
 */

/******************************************************************************/
/*            Cortex-M4 Processor Exceptions Handlers                         */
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
 * @brief  This function handles External interrupt Line 0 request.
 */
extern uint8_t RxIndex;
extern uint8_t RxBuffer[32];
void LPUART1_IRQHandler(void)
{
    /* Clear EXTI Line22 Pending Bit */
	if(LPUART1->STS&LPUART_FLAG_FIFO_NE)
	{
		RxBuffer[RxIndex++] = LPUART_ReceiveData(LPUART1);
		LPUART_ClrIntPendingBit(LPUART1, LPUART_INT_FIFO_NE);
	}
}

void EXTI4_12_IRQHandler(void)
{
	if (RESET != EXTI_GetITStatus(EXTI_LINE10))
	{
		EXTI_ClrITPendBit(EXTI_LINE10);
		LPUART_ClrIntPendingBit(LPUART1, LPUART_INT_WUF);
	}
    
	/* NRST Wakeup Interrupt through EXTI line 12 */
	if (RESET != EXTI_GetITStatus(EXTI_LINE12))
    {
		NVIC_SystemReset();
        EXTI_ClrITPendBit(EXTI_LINE12);
	}
}

/**
 * @brief  This function handles PPP interrupt request.
 */
/*void PPP_IRQHandler(void)
{
}*/
