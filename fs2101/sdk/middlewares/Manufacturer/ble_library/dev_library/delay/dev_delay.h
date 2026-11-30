/**
 * @file dev_delay.h
 
  *
  */

#ifndef __DEV_DELAY_H__
#define __DEV_DELAY_H__

/* Includes ------------------------------------------------------------------*/
#include <stdbool.h> // standard boolean definitions
#include <stdint.h>  // standard integer functions
/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/ 
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/

/**
 * @brief  delay in cycles which is running 4 asm instructions in (10/110) us 
 * @param  ui32Cycles delay time in (10/110) us 
 * @return 
 * @note   
 */
void delay_cycles(uint32_t ui32Cycles);

/**
 * @brief  delay in 10us
 * @param  val delay time in 10us 
 * @return 
 * @note   
 */
void delay_n_10us(uint32_t val);

/**
 * @brief  delay in ms
 * @param  val delay time in ms 
 * @return 
 * @note   
 */
void delay_n_ms(uint32_t val);

/**
 * @brief  delay in us
 * @param  val delay time in us 
 * @return 
 * @note   
 */
void delay_n_us(uint32_t val);

#endif //__DEV_DELAY_H__
