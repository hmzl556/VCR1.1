/**
 * @file dev_timer.h
 
  *
  */

/** @addtogroup 
 * @{
 */

#ifndef _DEV_TIMER_H_
#define _DEV_TIMER_H_

/* Includes ------------------------------------------------------------------*/
#include "ke_msg.h"
/* Public typedef -----------------------------------------------------------*/
/// Timer handler type
typedef uint8_t timer_hnd_t;
/// Timer callback function type definition
typedef void (* timer_callback_t)(void);
/* Public define ------------------------------------------------------------*/    
/// Max timer delay 41943sec (41943000ms)
#define KE_TIMER_DELAY_MAX          (41943000)
/// Value indicating an invalide timer operation
#define DEV_TIMER_INVALID_HANDLER    (0xFF)
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/

/**
 * @brief     Process handler for the Timer messages.
 * @param msgid   Id of the message received
 * @param param   Pointer to the parameters of the message
 * @param dest_id ID of the receiving task instance (probably unused)
 * @param src_id  ID of the sending task instance
 * @param msg_ret Result of the message handler
 * @return    Returns if the message is handled by the process handler
 * @note   
 */

enum process_event_response dev_timer_api_process_handler(ke_msg_id_t const msgid,
                                                          void const *param,
                                                          ke_task_id_t const dest_id,
                                                          ke_task_id_t const src_id,
                                                          enum ke_msg_status_tag *msg_ret);

/**
 * @brief  Create a new timer.
 * @param  Param input
 * @brief Create a new timer.
 * @param delay The amount of timer value to wait (time resolution is 1ms)
 * @param fn    The callback to be called when the timer expires
 * @return The handler of the timer for future reference. If there are not timers available
 *         DEV_TIMER_INVALID_HANDLER will be returned
 */
timer_hnd_t dev_timer_create(const uint32_t delay, timer_callback_t fn);

/**
 * @brief Cancel an active timer.
 * @param timer_id The timer handler to cancel
 */
void dev_timer_cancel(const timer_hnd_t timer_id);

/**
 * @brief Modify the delay of an existing timer.
 * @param timer_id The timer handler to modify
 * @param delay    The new delay value (time resolution is 1ms)
 * @return The timer handler if everything is ok
 */
timer_hnd_t dev_timer_modify(const timer_hnd_t timer_id, const uint32_t delay);

/**
 * @brief Cancel all the active timers.
 */
void dev_timer_cancel_all(void);

#endif // _DEV_TIMER_H_
