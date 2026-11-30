/**
 * @file rdtss_16bit.h
 
  *
  */

#ifndef _RDTSS_16BIT_H_
#define _RDTSS_16BIT_H_

#include "rwip_config.h"              // SW configuration

#if (BLE_RDTSS_16BIT_SERVER)

 /* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "prf_types.h"
#include "prf.h"
#include "attm.h"

#include "rdts_common.h"

#define RDTSS_16BIT_IDX_MAX        (1)

/* Public typedef -----------------------------------------------------------*/

/// Parameters for the database creation
struct rdtss_16bit_db_cfg
{
    ///max number of service characteristics
    uint8_t max_nb_att;
    const struct attm_desc* att_tbl;
    const uint16_t *svc_uuid;

};

/// Value element
struct rdtss_16bit_val_elmt
{
    /// list element header
    struct co_list_hdr hdr;
    /// value identifier
    uint8_t att_idx;
    /// value length
    uint8_t length;
    /// value data
    uint8_t data[__ARRAY_EMPTY];
};

/// rdtss environment variable
struct rdtss_16bit_env_tag
{
    /// profile environment
    prf_env_t prf_env;
    /// Service Start Handle
    uint16_t shdl;
    /// To store the DB max number of attributes
    uint8_t max_nb_att;
    /// On-going operation
    struct ke_msg *operation;

    /// Cursor on connection used to notify peer devices
    uint8_t cursor;
    /// CCC handle index, used during notification/indication busy state
    uint8_t ccc_idx;

    /// List of values set by application
    struct co_list values;
    /// rdtss_16bit task state
    ke_state_t state[RDTSS_16BIT_IDX_MAX];
    /// rdtss_16bit db configer
    struct rdtss_16bit_db_cfg db_cfg;
};

/* Private functions ---------------------------------------------------------*/

/** 
 * @brief Disable actions grouped in getting back to IDLE and sending configuration to requester task
 * @param[in] conhdl    Connection Handle 
 */
void rdtss_16bit_disable(uint16_t conhdl);

const struct prf_task_cbs *rdtss_16bit_prf_itf_get(void);
    
/** 
 * Initialize task handler
 *
 * @param p_task_desc Task descriptor to fill 
 */
void rdtss_16bit_task_init(struct ke_task_desc *p_task_desc);

#endif // (BLE_RDTSS_16BIT_SERVER)

#endif // _RDTSS_16BIT_H_
