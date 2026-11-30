/**
 * @file app_dev_ius.c
  *
  */

/** 
 * @addtogroup APP
 * @{ 
 */
/* Includes ------------------------------------------------------------------*/
#include "rwip_config.h"     // SW configuration

#if (BLE_APP_DEV_IUS)

#include "app_dev_ius.h"
#include <stdio.h>
#include "dev_iuss.h"
#include "dev_iuss_task.h"
#include "dev_dfu_ble.h"
#include "attm.h"
#include "ke_task.h"
#include "gapc.h"
#include "gapc_task.h"
#include "gattc_task.h"
#include "attm_db.h"
#include "prf_utils.h"
#include "ke_mem.h"
#include "co_utils.h"
#include "ke_msg.h"
#include "dev_ble.h"
#include "dev_log.h"
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private constants ---------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

struct attm_desc_128 dev_ius_att_db[DEV_IUS_IDX_NB] =
{
    [DEV_IUS_IDX_SVC] = {{0x00,0x28}, PERM(RD, ENABLE),0,0},

    [DEV_IUS_IDX_RC_CHAR] = {{0x03,0x28}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE),0, 0},
    [DEV_IUS_IDX_RC_VAL] = {CHAR_DEV_IUS_RC, PERM(WRITE_COMMAND, ENABLE), PERM_VAL(UUID_LEN, 0x02), 247},
    [DEV_IUS_IDX_RC_CFG] = {{0x02,0x29}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE), 0, 0},

    [DEV_IUS_IDX_CC_CHAR] = {{0x03,0x28}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE), 0, 0 },
    [DEV_IUS_IDX_CC_VAL] = {CHAR_DEV_IUS_CC, PERM(WRITE_REQ, ENABLE) | PERM(NTF, ENABLE)  , PERM(RI, ENABLE)| PERM_VAL(UUID_LEN, 0x02), 20 },   
    [DEV_IUS_IDX_CC_CFG] = {{0x02,0x29}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE), 0, 0},
};

static bool notification_enable = false;

static int dev_ius_val_write_ind_handler(ke_msg_id_t const msgid, void const *param, ke_task_id_t const dest_id, ke_task_id_t const src_id)
{
    const struct dev_ius_val_write_ind *p_param = (const struct dev_ius_val_write_ind *)param;

    switch (p_param->handle)
    {
        case DEV_IUS_IDX_CC_CFG:{
            
            if(p_param->length == 2)
            {
                uint16_t cfg_value = p_param->value[0] + p_param->value[1];
                
                if(cfg_value == PRF_CLI_START_NTF)
                {
                    notification_enable = true;
                }
                else if(cfg_value == PRF_CLI_STOP_NTFIND)
                {
                    notification_enable = false;
                }
                DEV_LOG_DEBUG("notification_enable %d\r\n",notification_enable);
            }
            
        }break;
        
        
        case DEV_IUS_IDX_CC_VAL:{
            uint8_t output[20];
            uint8_t output_len = 0;
            dev_dfu_ble_handler_cc(p_param->value, p_param->length, output, &output_len);
            if(output_len)dev_ble_ius_app_cc_send(output, output_len);
        }break;        
        
        case DEV_IUS_IDX_RC_VAL:{
            dev_dfu_ble_handler_rc(p_param->value, p_param->length);
        }break;
        default:
            break;
        
    }    
    
    return KE_MSG_CONSUMED;
}

void dev_ble_ius_app_cc_send(uint8_t *p_data, uint16_t length)
{    
    uint8_t state = ke_state_get(dev_ble_ius_task);
    if (state == DEV_IUS_BUSY || notification_enable == false)
    {
            return;
    }    
    ke_state_set(dev_ble_ius_task, DEV_IUS_BUSY);    
    
    struct dev_ius_env_tag *dev_ius_env = PRF_ENV_GET(DEV_IUS, dev_ius);
  struct gattc_send_evt_cmd * req = KE_MSG_ALLOC_DYN(GATTC_SEND_EVT_CMD, KE_BUILD_ID(TASK_GATTC, app_env.conidx), dev_ius_env->prf_env.prf_task, gattc_send_evt_cmd, length);
    req->operation = GATTC_NOTIFY;
  req->handle = dev_ius_env->shdl + DEV_IUS_IDX_CC_VAL;
  req->length = length;
    memcpy(req->value, p_data, length);
    ke_msg_send(req);        
}

static int dev_ius_disconnect_handler(ke_msg_id_t const msgid, void const *param, ke_task_id_t const dest_id, ke_task_id_t const src_id)
{
    notification_enable = false;
  return KE_MSG_CONSUMED;
}

const struct ke_msg_handler dev_ius_app_msg_handler_list[] =
{
    {DEV_IUS_VAL_WRITE_IND,          dev_ius_val_write_ind_handler},
    {DEV_IUS_DISCONNECT,             dev_ius_disconnect_handler},    
};

const struct app_subtask_handlers dev_ius_app_handlers = APP_HANDLERS(dev_ius_app);

void app_dev_ius_add_dev_ius(void)
{
    Qflash_Init();
    
    struct dev_ius_db_cfg *db_cfg;
    struct gapm_profile_task_add_cmd *req = KE_MSG_ALLOC_DYN(GAPM_PROFILE_TASK_ADD_CMD,
                                                             TASK_GAPM,
                                                             TASK_APP,
                                                             gapm_profile_task_add_cmd,
                                                             sizeof(struct dev_ius_db_cfg));
    req->operation = GAPM_PROFILE_TASK_ADD;
    req->sec_lvl = PERM(SVC_AUTH, NO_AUTH);        
    req->prf_task_id = TASK_ID_DEV_IUS;
    req->app_task = TASK_APP;
    req->start_hdl = 0;
    db_cfg = (struct dev_ius_db_cfg *) req->param;
    db_cfg->att_tbl = NULL;
    db_cfg->cfg_flag = 0;
    db_cfg->features = 0;    
    ke_msg_send(req);

    app_dev_ius_init();
}

void app_dev_ius_init(void)
{
    //register application subtask to app task
    struct prf_task_t prf;
    prf.prf_task_id = TASK_ID_DEV_IUS;
    prf.prf_task_handler = &dev_ius_app_handlers;
    dev_ble_prf_task_register(&prf);
    
    //register get itf function to prf.c
    struct prf_get_func_t get_func;
    get_func.task_id = TASK_ID_DEV_IUS;
    get_func.prf_itf_get_func = dev_ius_prf_itf_get;
    prf_get_itf_func_register(&get_func);
}

#endif  //BLE_APP_DEV_IUS

/// @} APP
