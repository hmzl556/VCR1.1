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
#include "app_gpio.h"
#include "app_ble.h"
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
#define DEMO_STRING  "\r\n HID mouse demo \r\n"
/* Private constants ---------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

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

    // periph init 
    app_key_configuration();
    LedInit(LED1_PORT, LED1_PIN); //power led
    LedInit(LED2_PORT, LED2_PIN); //connection state
    LedOn(LED1_PORT, LED1_PIN);
    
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
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA, ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
    
}
