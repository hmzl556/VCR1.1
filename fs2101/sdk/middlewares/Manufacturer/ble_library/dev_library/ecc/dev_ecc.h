/**
 * @file dev_ecc.h
 
  *
  */

 /** @addtogroup 
 * @{
 */
#ifndef __DEV_ECC_H__
#define __DEV_ECC_H__

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
/* Public define ------------------------------------------------------------*/  
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
uint32_t dev_lib_ecc_hash_sha256(uint8_t *p_data, uint32_t data_len, uint8_t *p_hash);
uint32_t dev_lib_ecc_ecdsa_verify(uint8_t *p_public_key, uint8_t *p_hash, uint32_t hash_size, uint8_t *p_signature);

#ifdef __cplusplus
}
#endif

#endif //__DEV_ECC_H__
