/**
 * @file app_dev_ius.c
 *
 * RC 服务（机顶盒通用遥控，GY/T 407-2024 键值下载 / 双控）的属性表与事件处理。
 *
 * 角色说明：rc_svc_prf.c / rc_svc_prf_task.c（复刻自 SDK 的 dev_iuss）是通用骨架
 * （建库、读写分发、CCCD 管理、Notify 完成回收），本文件是它对应的「应用侧」，
 * 负责属性表内容与业务回调。骨架固定引用 app_dev_ius.h 与 dev_ius_att_db，故文件名沿用。
 */

/* Includes ------------------------------------------------------------------*/
#include "rwip_config.h"     // SW configuration

#if (APP_RC_SVC_ENABLE)

#include "app_dev_ius.h"
#include <string.h>
#include "rc_svc_prf.h"
#include "rc_svc_prf_task.h"
#include "attm.h"
#include "ke_task.h"
#include "ke_msg.h"
#include "gapc.h"
#include "gapc_task.h"
#include "gattc_task.h"
#include "attm_db.h"
#include "prf_utils.h"
#include "co_utils.h"
#include "dev_ble.h"
#include "dev_log.h"

/* Private variables ---------------------------------------------------------*/
/* 0x10 设备信息块 / 0x14 状态块，运行时由业务层通过 rc_svc_set_* 覆盖 */
static uint8_t s_rc_read[RC_READ_LEN];
static uint8_t s_rc_status[RC_STATUS_LEN];

/* 属性表。索引含义见 app_dev_ius.h。 */
struct attm_desc_128 dev_ius_att_db[DEV_IUS_IDX_NB] =
{
    [DEV_IUS_IDX_SVC]         = {{0x00,0x28}, PERM(RD, ENABLE), 0, 0},

    [DEV_IUS_IDX_READ_CHAR]   = {{0x03,0x28}, PERM(RD, ENABLE), 0, 0},
    [DEV_IUS_IDX_READ_VAL]    = {CHAR_RC_READ, PERM(RD, ENABLE),
                                 PERM_VAL(UUID_LEN, 0x02), RC_READ_LEN},

    [DEV_IUS_IDX_CONF_CHAR]   = {{0x03,0x28}, PERM(RD, ENABLE), 0, 0},
    [DEV_IUS_IDX_CONF_VAL]    = {CHAR_RC_CONF, PERM(WRITE_REQ, ENABLE),
                                 PERM_VAL(UUID_LEN, 0x02), RC_CONF_LEN},

    [DEV_IUS_IDX_TRANS_CHAR]  = {{0x03,0x28}, PERM(RD, ENABLE), 0, 0},
    [DEV_IUS_IDX_TRANS_VAL]   = {CHAR_RC_TRANS, PERM(WRITE_REQ, ENABLE),
                                 PERM_VAL(UUID_LEN, 0x02), RC_TRANS_FRAME_MAX},

    [DEV_IUS_IDX_STATUS_CHAR] = {{0x03,0x28}, PERM(RD, ENABLE), 0, 0},
    [DEV_IUS_IDX_STATUS_VAL]  = {CHAR_RC_STATUS, PERM(RD, ENABLE) | PERM(NTF, ENABLE),
                                 PERM_VAL(UUID_LEN, 0x02), RC_STATUS_LEN},
    [DEV_IUS_IDX_STATUS_CFG]  = {{0x02,0x29}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE), 0, 0},

    [DEV_IUS_IDX_KEY_CHAR]    = {{0x03,0x28}, PERM(RD, ENABLE), 0, 0},
    [DEV_IUS_IDX_KEY_VAL]     = {CHAR_RC_KEY, PERM(NTF, ENABLE),
                                 PERM_VAL(UUID_LEN, 0x02), RC_KEY_NOTIFY_LEN},
    [DEV_IUS_IDX_KEY_CFG]     = {{0x02,0x29}, PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE), 0, 0},
};

/* Private functions ---------------------------------------------------------*/
static void rc_svc_send_evt(uint16_t att_idx, const uint8_t *data, uint16_t len)
{
    struct dev_ius_env_tag *env = PRF_ENV_GET(DEV_IUS, dev_ius);
    struct gattc_send_evt_cmd *req;

    if (ke_state_get(dev_ble_ius_task) == DEV_IUS_BUSY)
    {
        DEV_LOG_WARNING("[RC] notify busy, drop\r\n");
        return;
    }
    ke_state_set(dev_ble_ius_task, DEV_IUS_BUSY);

    req = KE_MSG_ALLOC_DYN(GATTC_SEND_EVT_CMD,
                           KE_BUILD_ID(TASK_GATTC, app_env.conidx),
                           env->prf_env.prf_task,
                           gattc_send_evt_cmd, len);
    req->operation = GATTC_NOTIFY;
    req->handle    = env->shdl + att_idx;
    req->length    = len;
    memcpy(req->value, data, len);
    ke_msg_send(req);
}

/* 骨架收到读请求后转成 DEV_IUS_VALUE_REQ_IND 交给应用侧，这里回 GATTC_READ_CFM */
static int dev_ius_value_req_ind_handler(ke_msg_id_t const msgid, void const *param,
                                         ke_task_id_t const dest_id, ke_task_id_t const src_id)
{
    const struct dev_ius_value_req_ind *p = (const struct dev_ius_value_req_ind *)param;
    struct dev_ius_env_tag *env = PRF_ENV_GET(DEV_IUS, dev_ius);
    struct gattc_read_cfm *cfm;
    const uint8_t *data = NULL;
    uint16_t len = 0;

    switch (p->att_idx)
    {
        case DEV_IUS_IDX_READ_VAL:
            data = s_rc_read;
            len  = RC_READ_LEN;
            break;

        case DEV_IUS_IDX_STATUS_VAL:
            data = s_rc_status;
            len  = RC_STATUS_LEN;
            break;

        default:
            break;
    }

    cfm = KE_MSG_ALLOC_DYN(GATTC_READ_CFM,
                           KE_BUILD_ID(TASK_GATTC, p->conidx),
                           src_id,
                           gattc_read_cfm, len);
    cfm->handle = env->shdl + p->att_idx;
    cfm->length = len;
    if (data != NULL)
    {
        cfm->status = ATT_ERR_NO_ERROR;
        memcpy(cfm->value, data, len);
    }
    else
    {
        cfm->status = ATT_ERR_ATTRIBUTE_NOT_FOUND;
    }
    ke_msg_send(cfm);

    ke_state_set(dev_ble_ius_task, DEV_IUS_IDLE);
    return KE_MSG_CONSUMED;
}

static int dev_ius_val_write_ind_handler(ke_msg_id_t const msgid, void const *param,
                                         ke_task_id_t const dest_id, ke_task_id_t const src_id)
{
    const struct dev_ius_val_write_ind *p = (const struct dev_ius_val_write_ind *)param;

    switch (p->handle)
    {
        case DEV_IUS_IDX_CONF_VAL:
            DEV_LOG_INFO("[RC] 0x12 CONF  write len=%u\r\n", p->length);
            break;

        case DEV_IUS_IDX_TRANS_VAL:
            DEV_LOG_INFO("[RC] 0x13 TRANS write len=%u\r\n", p->length);
            break;

        case DEV_IUS_IDX_STATUS_CFG:
        case DEV_IUS_IDX_KEY_CFG:
            if (p->length == 2u)
            {
                DEV_LOG_INFO("[RC] CCCD idx=%u val=%02x %02x\r\n",
                             p->handle, p->value[0], p->value[1]);
            }
            break;

        default:
            break;
    }

    return KE_MSG_CONSUMED;
}

static int dev_ius_disconnect_handler(ke_msg_id_t const msgid, void const *param,
                                      ke_task_id_t const dest_id, ke_task_id_t const src_id)
{
    ke_state_set(dev_ble_ius_task, DEV_IUS_IDLE);
    return KE_MSG_CONSUMED;
}

const struct ke_msg_handler dev_ius_app_msg_handler_list[] =
{
    {DEV_IUS_VALUE_REQ_IND, dev_ius_value_req_ind_handler},
    {DEV_IUS_VAL_WRITE_IND, dev_ius_val_write_ind_handler},
    {DEV_IUS_DISCONNECT,    dev_ius_disconnect_handler},
};

const struct app_subtask_handlers dev_ius_app_handlers = APP_HANDLERS(dev_ius_app);

/* Public functions ----------------------------------------------------------*/
void rc_svc_set_read_block(const uint8_t *data, uint16_t len)
{
    if (data != NULL && len == RC_READ_LEN)
    {
        memcpy(s_rc_read, data, RC_READ_LEN);
    }
}

void rc_svc_set_status_block(const uint8_t *data, uint16_t len)
{
    if (data != NULL && len == RC_STATUS_LEN)
    {
        memcpy(s_rc_status, data, RC_STATUS_LEN);
    }
}

void rc_svc_status_notify(void)
{
    rc_svc_send_evt(DEV_IUS_IDX_STATUS_VAL, s_rc_status, RC_STATUS_LEN);
}

void rc_svc_key_notify(uint8_t key_type, uint8_t action, uint16_t key_value)
{
    uint8_t buf[RC_KEY_NOTIFY_LEN];

    buf[0] = key_type;
    buf[1] = action;
    buf[2] = (uint8_t)(key_value >> 8);
    buf[3] = (uint8_t)(key_value);
    rc_svc_send_evt(DEV_IUS_IDX_KEY_VAL, buf, RC_KEY_NOTIFY_LEN);
}

void app_dev_ius_add_dev_ius(void)
{
    struct dev_ius_db_cfg *db_cfg;
    struct gapm_profile_task_add_cmd *req;

    DEV_LOG_INFO("[RC] add_dev_ius called\r\n");

    req = KE_MSG_ALLOC_DYN(GAPM_PROFILE_TASK_ADD_CMD,
                           TASK_GAPM,
                           TASK_APP,
                           gapm_profile_task_add_cmd,
                           sizeof(struct dev_ius_db_cfg));
    if (req == NULL)
    {
        DEV_LOG_ERROR("[RC] add_dev_ius: msg alloc failed\r\n");
        return;
    }
    req->operation   = GAPM_PROFILE_TASK_ADD;
    req->sec_lvl     = PERM(SVC_AUTH, NO_AUTH);
    req->prf_task_id = TASK_ID_DEV_IUS;
    req->app_task    = TASK_APP;
    req->start_hdl   = 0;
    db_cfg = (struct dev_ius_db_cfg *)req->param;
    db_cfg->att_tbl  = NULL;
    db_cfg->cfg_flag = 0;
    db_cfg->features = 0;
    ke_msg_send(req);

    app_dev_ius_init();
}

void app_dev_ius_init(void)
{
    struct prf_task_t prf;
    struct prf_get_func_t get_func;

    prf.prf_task_id      = TASK_ID_DEV_IUS;
    prf.prf_task_handler = &dev_ius_app_handlers;
    dev_ble_prf_task_register(&prf);

    get_func.task_id           = TASK_ID_DEV_IUS;
    get_func.prf_itf_get_func  = dev_ius_prf_itf_get;
    prf_get_itf_func_register(&get_func);
}

#endif  //APP_RC_SVC_ENABLE
