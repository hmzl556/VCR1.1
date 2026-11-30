/**
 * @file dev_sleep.h
 
  *
  */

/** @addtogroup 
 * @{
 */
#ifndef __DEV_SLEEP_H__
#define __DEV_SLEEP_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes -----------------------------------------------------------------*/
#include "global_func.h"
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/    
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/

/**
 * @brief  sleep task function, usually run after rwip_schedule function in main loop.
 * @param  
 * @return 
 * @note   
 */
void dev_sleep(void);

/**
 * @brief  Acquire a sleep lock, it will prevent the os enter sleep mode. 
 *         We should call dev_sleep_lock_release function when this lock can be release. 
 * @param  
 * @return 
 * @note   
 */
uint8_t dev_sleep_lock_acquire(void);

/**
 * @brief  Release a sleep lock, if all the lock has been released, os will enter sleep mode 
 *         when run out of task.
 * @param  
 * @return 
 * @note   
 */
uint8_t dev_sleep_lock_release(void);
/**
 * @brief  User code beofre enter sleep mode
 * @param  
 * @return 
 * @note   
 */
void app_sleep_prepare_proc(void);

/**
 * @brief  User code after out of sleep mode. This function run after interrupt
 *         handler function if any interrupt pending when sleep.
 * @param  
 * @return 
 * @note   
 */
void app_sleep_resume_proc(void);

#ifdef SLEEP_LP_TIMER_ENABLE
/**
 * @brief  low power timer initialization.
 * @param  period_ms: 1 - 0x7fff 
 * @param  func: low power timer callback, not suggest run over 2ms
 * @return void
 * @note   
 */
void dev_sleep_lp_timer_config(uint16_t period_ms, IRQ_HANNDLE_FUN func);

/**
 * @brief  active rwip in wakeup callback.
 * @param  
 * @return void
 * @note   
 */
void dev_sleep_lp_timer_wake_ble(void);
#endif

#endif /* __DEV_SLEEP_H__ */
