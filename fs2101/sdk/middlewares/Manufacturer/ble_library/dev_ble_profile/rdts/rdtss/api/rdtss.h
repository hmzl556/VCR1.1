/**
 * @file rdtss.h
 
  *
  */
#ifndef _RDTSS_H_
#define _RDTSS_H_

#include "rwip_config.h"              // SW configuration

#if (BLE_RDTSS_SERVER)

 /* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "prf_types.h"
#include "prf.h"
#include "attm.h" 

#include "rdts_common.h"

#define RDTSS_IDX_MAX        (1)

/* Public typedef -----------------------------------------------------------*/
/// Parameters for the database creation
struct rdtss_db_cfg
{
    ///max number of casts1 service characteristics
    uint8_t max_nb_att;
    const struct attm_desc_128 *att_tbl;
    const uint8_t *svc_uuid;

};

/// Value element
struct rdtss_val_elmt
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
struct rdtss_env_tag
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
    /// RDTSS task state
    ke_state_t state[RDTSS_IDX_MAX];
    /// RDTSS data base configer
    struct rdtss_db_cfg db_cfg;
};

//extern struct rdtss_db_cfg db_cfg;
/* Private functions ---------------------------------------------------------*/

/** 
 * @brief Disable actions grouped in getting back to IDLE and sending configuration to requester task
 * @param[in] conhdl    Connection Handle 
 */
void rdtss_disable(uint16_t conhdl);

const struct prf_task_cbs *rdtss_prf_itf_get(void);
    
/** 
 * Initialize task handler
 *
 * @param p_task_desc Task descriptor to fill 
 */
void rdtss_task_init(struct ke_task_desc *p_task_desc);

#endif // (BLE_RDTSS_SERVER)

#endif // _RDTSS_H_
