/**
 * @file main.c
  *
  */

/** @addtogroup 
 * @{
 */
 
/* Includes ------------------------------------------------------------------*/
#include "device.h"
#include "rwip.h"
#include "dev_ble.h"
#include "dev_sleep.h"
#include "dev_delay.h"
#include "dev_log.h"
#include "app_ble.h"
#include "app_lpuart.h"
#include "app_gpio.h"
#include "app_rtc.h"
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
#define DEMO_STRING  "\r\n Device low power timer demo \r\n"
#define LPT_PERIOD_MS  100
void dev_sleep_lp_timer_config(uint16_t period_ms, IRQ_HANNDLE_FUN func);
/* Private constants ---------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

/**
 * @brief  Low power timer handler.
 * You can drive peripherals and run logic code, do not disable interrupt here.
 * You send message but not set up ke_timer or dev_timer here. The rwip_schedule not 
 * active yet, the message you sent will handle after the rwip_schedule wake-up. 
 * You can wake-up the rwip_schedule manully with function dev_sleep_lp_timer_wake_ble.
 */
void user_lpt_wakeup_cb(void)
{
    LedBlink(LED1_PORT,LED1_PIN);
    #if 0
    // active rwip_schedule if necessary     
    dev_sleep_lp_timer_wake_ble();
    #endif
}

/**
 * @brief  main function
 * @param   
 * @return 
 * @note   Note
 */
int main(void)
{
    //for hold the SWD before sleep
    delay_n_10us(200*1000);
 
    DEV_LOG_INIT();
    app_ble_init();
    
    DEV_LOG_INFO(DEMO_STRING);
    DEV_LOG_INFO("advertising interval:%dms\r\n",CUSTOM_ADV_FAST_INTERVAL*5/8);
    DEV_LOG_INFO("low power timer interval:%dms\r\n",LPT_PERIOD_MS);
    
    LedInit(LED1_PORT,LED1_PIN);
    LedInit(LED2_PORT,LED2_PIN);    
    app_key_configuration();
    app_lpuart_init();
    app_lpuart_send_data("lpuart_test\r\n",13);
    RTC_Configuration();    

    #ifdef SLEEP_LP_TIMER_ENABLE
    dev_sleep_lp_timer_config(LPT_PERIOD_MS,user_lpt_wakeup_cb);
    #endif

    while (1)
    {
        /*schedule all pending events*/
        rwip_schedule();
        dev_sleep();
    }
}

/**
 * @brief  user handle before enter sleep mode
 * @param  
 * @return 
 * @note   
 */
void app_sleep_prepare_proc(void)
{

}

/**
 * @brief  user handle after wake up from sleep mode
 * @param  
 * @return 
 * @note   
 */
void app_sleep_resume_proc(void)
{
    app_key_reinit_after_sleep();
}
