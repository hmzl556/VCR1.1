/**
 * @file sha256.h
 
  *
  */

 /** @addtogroup 
 * @{
 */
#ifndef SHA256_H
#define SHA256_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Public define ------------------------------------------------------------*/
/* Public typedef -----------------------------------------------------------*/
typedef struct {
    uint8_t data[64];
    uint32_t datalen;
    uint64_t bitlen;
    uint32_t state[8];
} sha256_context_t;

/* Public define ------------------------------------------------------------*/  
/* Public constants ---------------------------------------------------------*/
/* Public function prototypes -----------------------------------------------*/
uint32_t sha256_init(sha256_context_t *ctx);
uint32_t sha256_update(sha256_context_t *ctx, const uint8_t * data, const size_t len);
uint32_t sha256_final(sha256_context_t *ctx, uint8_t * hash, uint8_t le);

#ifdef __cplusplus
}
#endif

#endif   // SHA256_H
