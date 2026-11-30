/**
 ****************************************************************************************
 *
 * @file dev_iuss.c
 *
 * @brief Custom Service profile source file.
 *
 *
 *
 ****************************************************************************************
 */

/*
 * INCLUDE FILES
 ****************************************************************************************
 */
#include "rwip_config.h"     // SW configuration

#if (APP_RC_SVC_ENABLE)
#include "rc_svc_prf.h"
#include "rc_svc_prf_task.h"
#include "app_dev_ius.h"

#include "prf_utils.h"
#include "prf.h"
#include "attm_db.h"
#include "ke_mem.h"
#include "att.h"
#include "co_utils.h"
#include "attm.h"
#include "ke_task.h"
#include "gapc.h"
#include "gapc_task.h"
#include "gattc_task.h"
#include "attm_db.h"
#include "dev_log.h"

/**
 * @brief Initialization of the DEV IUS module.
 * This function performs all the initializations of the Profile module.
 *  - Creation of database (if it's a service)
 *  - Allocation of profile required memory
 *  - Initialization of task descriptor to register application
 *      - Task State array
 *      - Number of tasks
 *      - Default task handler
 *
 * @param[out]    p_env         Collector or Service allocated environment data.
 * @param[in|out] p_start_hdl   Service start handle (0 - dynamically allocated), only applies for services.
 * @param[in]     app_task      Application task number.
 * @param[in]     sec_lvl       Security level (AUTH, EKS and MI field of @see enum attm_value_perm_mask)
 * @param[in]     p_params      Configuration parameters of profile collector or service (32 bits aligned)
 *
 * @return status code to know if profile initialization succeed or not.
 */
static uint8_t dev_ius_init(struct prf_task_env *env, uint16_t *start_hdl, uint16_t app_task, uint8_t sec_lvl, struct dev_ius_db_cfg *params)
{
	uint8_t status = ATT_ERR_NO_ERROR;
	uint8_t uuid_128[16] = SERVICE_DEV_IUS;
	uint32_t cfg_flag = ((1<<DEV_IUS_IDX_NB)-1);
		
	status = attm_svc_create_db_128(start_hdl, uuid_128, (uint8_t*)&cfg_flag,
            DEV_IUS_IDX_NB, NULL, env->task, dev_ius_att_db,
            (sec_lvl & PERM_MASK_SVC_AUTH) | (sec_lvl & PERM_MASK_SVC_EKS) | PERM(SVC_SECONDARY, DISABLE) | PERM_VAL(SVC_UUID_LEN,0x2));	

	DEV_LOG_INFO("[RC] create_db_128 status=%u shdl=0x%04X nb=%u\r\n",
	             (unsigned)status, *start_hdl, (unsigned)DEV_IUS_IDX_NB);
	
	
	if (status == ATT_ERR_NO_ERROR)
	{
		struct dev_ius_env_tag *dev_ius_env = (struct dev_ius_env_tag *) ke_malloc(sizeof(struct dev_ius_env_tag), KE_MEM_ATT_DB);
		env->env = (prf_env_t *)dev_ius_env;
		dev_ius_env->shdl = *start_hdl;
		dev_ius_env->max_nb_att = DEV_IUS_IDX_NB;
		dev_ius_env->prf_env.app_task = app_task | (PERM_GET(sec_lvl, SVC_MI) ? PERM(PRF_MI, ENABLE) : PERM(PRF_MI, DISABLE));
		dev_ius_env->prf_env.prf_task = env->task | PERM(PRF_MI, DISABLE);	
		env->id = TASK_ID_DEV_IUS;	
		dev_ius_task_init(&(env->desc));
		co_list_init(&(dev_ius_env->values));
		dev_ius_init_ccc_values(dev_ius_att_db, DEV_IUS_IDX_NB);
		dev_ble_ius_task = env->task;
		ke_state_set(dev_ble_ius_task, DEV_IUS_IDLE);

		DEV_LOG_INFO("[RC] svc created, shdl=0x%04X nb_att=%u\r\n",
		             *start_hdl, (unsigned)DEV_IUS_IDX_NB);
		DEV_LOG_INFO("[RC]  handle: 10=%04X 12=%04X 13=%04X 14=%04X(%04X) 15=%04X(%04X)\r\n",
		             *start_hdl + DEV_IUS_IDX_READ_VAL,
		             *start_hdl + DEV_IUS_IDX_CONF_VAL,
		             *start_hdl + DEV_IUS_IDX_TRANS_VAL,
		             *start_hdl + DEV_IUS_IDX_STATUS_VAL,
		             *start_hdl + DEV_IUS_IDX_STATUS_CFG,
		             *start_hdl + DEV_IUS_IDX_KEY_VAL,
		             *start_hdl + DEV_IUS_IDX_KEY_CFG);
	}
  return status;
}

/**
 * @brief Destruction of the DEV IUS module - due to a reset for instance.
 * This function clean-up allocated memory (attribute database is destroyed by another
 * procedure)
 *
 * @param[in|out]    p_env        Collector or Service allocated environment data.
 */
static void dev_ius_destroy(struct prf_task_env *env)
{
    struct dev_ius_env_tag *dev_ius_env = (struct dev_ius_env_tag *)env->env;
    while (!co_list_is_empty(&(dev_ius_env->values)))
    {
        struct co_list_hdr *hdr = co_list_pop_front(&(dev_ius_env->values));
        ke_free(hdr);
    }
    env->env = NULL;
    ke_free(dev_ius_env);
}
/**
 * @brief Handles Connection creation
 *
 * @param[in|out]    p_env        Collector or Service allocated environment data.
 * @param[in]        conidx       Connection index
 */
static void dev_ius_create(struct prf_task_env *env, uint8_t conidx)
{
    int att_idx;
    for (att_idx = 1; att_idx < DEV_IUS_IDX_NB; att_idx++)
    {
			if( PERM_GET(dev_ius_att_db[att_idx].perm, UUID_LEN) == 0 && (dev_ius_att_db[att_idx].uuid[0] + (dev_ius_att_db[att_idx].uuid[1]<<8) ) == ATT_DESC_CLIENT_CHAR_CFG)
			{
				dev_ius_set_ccc_value(conidx, att_idx, 0);
			}
	}
}
/**
 * @brief Handles Disconnection
 *
 * @param[in|out]    p_env      Collector or Service allocated environment data.
 * @param[in]        conidx     Connection index
 * @param[in]        reason     Detach reason
 */
static void dev_ius_cleanup(struct prf_task_env *env, uint8_t conidx, uint8_t reason)
{
  int att_idx;
	struct dev_ius_env_tag *dev_ius_env = (struct dev_ius_env_tag *)env->env;
	for (att_idx = 1; att_idx < DEV_IUS_IDX_NB; att_idx++)
	{
	if( PERM_GET(dev_ius_att_db[att_idx].perm, UUID_LEN) == 0 && (dev_ius_att_db[att_idx].uuid[0] + (dev_ius_att_db[att_idx].uuid[1]<<8) ) == ATT_DESC_CLIENT_CHAR_CFG
	)
			dev_ius_set_ccc_value(conidx, att_idx, 0);
	}
	ke_state_set(prf_src_task_get(&(dev_ius_env->prf_env), conidx), DEV_IUS_IDLE);
}

/// DEV IUS Task interface required by profile manager
const struct prf_task_cbs dev_ius_itf =
{
       (prf_init_fnct) dev_ius_init,
        dev_ius_destroy,
        dev_ius_create,
        dev_ius_cleanup,
};

/*
 * FUNCTION DEFINITIONS
 ****************************************************************************************
 */
const struct prf_task_cbs* dev_ius_prf_itf_get(void)
{
    return &dev_ius_itf;
}

#endif  //APP_RC_SVC_ENABLE
