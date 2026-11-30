/**
 * @file app_gpio.c
  *
 */
#include "app_gpio.h"
#include <stdio.h>
#include "global_func.h"
#include "app_hid.h"
#include "dev_log.h"
#include "dev_timer.h"
#include "dev_delay.h"
#include "app_ble.h"
/** @addtogroup 
 * @{
 */
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
#define KEY_PRESS_DELAY 100
/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
uint8_t key1_irq_actived = 0;
uint8_t key2_irq_actived = 0;
uint8_t key3_irq_actived = 0;

/* Private function prototypes -----------------------------------------------*/

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  Configures LED GPIO.
 * @param Led Specifies the Led to be configured.
 *   This parameter can be GPIO_PIN_0~GPIO_PIN_13.
 */
void LedInit(GPIO_Module* GPIOx, uint16_t Pin)
{
    GPIO_InitType GPIO_InitStructure;

    /* Check the parameters */
    assert_param(IS_GPIO_ALL_PERIPH(GPIOx));

    /* Enable the GPIO Clock */
    if (GPIOx == GPIOA)
    {
        RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA, ENABLE);
    }
    else if (GPIOx == GPIOB)
    {
        RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB, ENABLE);
    }
    else
    {
        return;
    }

    /* Configure the GPIO pin as output push-pull */
    if (Pin <= GPIO_PIN_ALL)
    {
        GPIO_InitStruct(&GPIO_InitStructure);
        GPIO_InitStructure.Pin = Pin;
        GPIO_InitStructure.GPIO_Mode = GPIO_MODE_OUTPUT_PP;
        GPIO_InitPeripheral(GPIOx, &GPIO_InitStructure);
    }
}
/**
 * @brief  Turns selected Led on.
 * @param GPIOx x can be A to B to select the GPIO port.
 * @param Pin This parameter can be GPIO_PIN_0~GPIO_PIN_13.
 */
void LedOn(GPIO_Module* GPIOx, uint16_t Pin)
{    
    GPIO_SetBits(GPIOx, Pin);
}

/**
 * @brief  Turns selected Led Off.
 * @param GPIOx x can be A to B to select the GPIO port.
 * @param Pin This parameter can be GPIO_PIN_0~GPIO_PIN_13.
 */
void LedOff(GPIO_Module* GPIOx, uint16_t Pin)
{
    GPIO_ResetBits(GPIOx, Pin);
}

/**
 * @brief  Toggles the selected Led.
 * @param GPIOx x can be A to B to select the GPIO port.
 * @param Pin This parameter can be GPIO_PIN_0~GPIO_PIN_13.
 */
void LedBlink(GPIO_Module* GPIOx, uint16_t Pin)
{
    GPIO_TogglePin(GPIOx, Pin);
}

/**
 * @brief  Configures key port.
 */
void app_key_configuration(void)
{
    /* TODO 业务层移植时改为 KEYSCAN 硬件扫描，参考量产固件 bleuart\src\app_keyscan.c：
     *   GPIOA PA0~PA3,PA6 + GPIOB PB8~PB10，AF5 开漏，KEY_44。
     *
     * 不能沿用 SDK 例程的 EXTI 三键方案 —— 那是 EVAL 开发板的接法，
     * 其 KEY1/KEY2/KEY3 = PB1/PB2/PB4，分别与日志 TX、LTE_EN、红外发射冲突。
     */
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB, ENABLE);
}
/**
 * @brief  re-configures key port aafter sleep.
 */
void app_key_reinit_after_sleep(void)
{
    /* Enable the GPIO Clock */
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA | RCC_APB2_PERIPH_GPIOB | RCC_APB2_PERIPH_AFIO, ENABLE);

}

/**
 * @brief key press timer handler.
 */
void app_key_press_timeout_handler(void)
{

		// Send mouse report while pressing button 1
    if(key1_irq_actived == 1)
    {
        LedBlink(LED1_PORT, LED1_PIN);
        #if (CFG_APP_HID)
        //send move x y up
        struct ps2_mouse_msg msg = {0};
				msg.x = 5;
				msg.y = 5;
        app_hid_send_mouse_report(msg);

        #endif                        
        DEV_LOG_INFO("Button 1, mouse moving\r\n");
        key1_irq_actived = 0;
    }
    else if(key1_irq_actived == 2 ) 
    {
        //re-start timer if got irq after first created timer
        dev_timer_create(KEY_PRESS_DELAY,app_key_press_timeout_handler);
        key1_irq_actived = 1;
    }
    
		// Send Volum Down report while pressing button 2
    if(key2_irq_actived == 1)
    {
        LedBlink(LED1_PORT, LED1_PIN);
        #if (CFG_APP_HID)   

        uint8_t key = 0;
				//key = 0x01;
				//key = 0x04;
				key = 0x08; //Volume Down
//			key = 0x10; //Volume up
//			key = 0x20; //Mute
//			key = 0x40;	
			
        app_hid_send_consumer_report((uint8_t*)&key);              
        key = 0x0; //send release key
        app_hid_send_consumer_report((uint8_t*)&key); 
        #endif
			
        DEV_LOG_INFO("Button 2, Volume Down\r\n");
        key2_irq_actived = 0;
    }
    else if(key2_irq_actived == 2) 
    {
        //re-start timer if got irq after first created timer
        dev_timer_create(KEY_PRESS_DELAY,app_key_press_timeout_handler);
        key2_irq_actived = 1;
    }

    if(key3_irq_actived == 1)
    {
        LedBlink(LED1_PORT, LED1_PIN);
        #if (CFG_APP_HID)   

			  //send keyboard msg
				struct keyboard_msg msg = {0};
        app_hid_send_keyboard_report(msg);

        #endif
			
        DEV_LOG_INFO("Button 3, keyboard input\r\n");
        key3_irq_actived = 0;
    }
    else if(key3_irq_actived == 2) 
    {
        //re-start timer if got irq after first created timer
        dev_timer_create(KEY_PRESS_DELAY, app_key_press_timeout_handler);
        key3_irq_actived = 1;
    }
		
}
