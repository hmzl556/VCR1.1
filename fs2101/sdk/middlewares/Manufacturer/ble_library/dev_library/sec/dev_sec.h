/**
 * @file dev_sec.h
 
  *
  */

/** @addtogroup DEV_SEC
 * @{
 */

#ifndef DEV_SEC_H_
#define DEV_SEC_H_

/* Includes ------------------------------------------------------------------*/
#include "rwip_config.h"

#if (BLE_APP_SEC)
#include "global_func.h"
/* Public define ------------------------------------------------------------*/
#ifndef MAX_BOND_PEER
#define MAX_BOND_PEER                       8
#endif
/* Public typedef -----------------------------------------------------------*/

enum sec_msg_id
{
    DEV_SEC_NULL_MSG = 0,
    DEV_SEC_BOND_STATE,
    DEV_SEC_PAIRING_RSP,
    DEV_SEC_PINCODE_DISPLAY,
    DEV_SEC_PINCODE_ENTER,
    DEV_SEC_PAIR_SUCCEED,
    DEV_SEC_PAIR_FAILED,
    DEV_SEC_LTK_FOUND,
    DEV_SEC_LTK_MISSING,
    DEV_SEC_ENC_SUCCEED,
    
};

struct sec_msg_t
{
    enum sec_msg_id msg_id;
    //income message
    union 
    {
        uint8_t const*  peer_num;
        uint32_t const* pincode;
        struct gapc_bond_cfm* cfm;
    }msg;
    
};

/// Application Security Bond Data environment structure
struct app_sec_bond_data_env_tag
{
    // LTK
    struct gap_sec_key ltk;
    
    // Random Number
    rand_nb_t rand_nb;
    
    // EDIV
    uint16_t ediv;
    
    // Remote IRK
    struct gapc_irk irk;

    // LTK key size
    uint8_t key_size;

    // Last paired peer address type
    uint8_t peer_addr_type;
    
    // Last paired peer address
    bd_addr_t peer_addr;

    // authentication level
    uint8_t auth;
};

/* bonding structure
 * --------------------------------------------------------------------------------
 * |         ADDR            |                 FIELD                   |   SIZE   |
 * --------------------------|-----------------------------------------|----------|
 * | BOND_DATA_BASE_ADDR+0   | Bond space valid flag                   |    2     |
 * --------------------------|-----------------------------------------|----------|
 * | BOND_DATA_BASE_ADDR+2   | Bonded peer device numbers              |    1     |
 * --------------------------------------------------------------------------------
 * | BOND_DATA_BASE_ADDR+4   | Bond data0(@ app_sec_bond_data_env_tag) |          |
 * --------------------------------------------------------------------------------
 * |                         | Bond data1(@ app_sec_bond_data_env_tag) |          |
 * --------------------------------------------------------------------------------
 * |                         |               ......                    |          |
 * --------------------------------------------------------------------------------
 */  
struct local_device_bond_data_tag
{
    uint16_t valid_flag;
    uint8_t num;
    struct app_sec_bond_data_env_tag single_peer_bond_data[MAX_BOND_PEER];
};

struct dev_sec_init_t
{
    //Pairing Features 
    struct gapc_pairing pairing_feat;
    
    //pin code for pairing
    uint32_t pin_code;
    bool     rand_pin_enable;
    
    //config bond
    uint8_t  bond_enable;
    uint8_t  bond_max_peer;
    uint16_t bond_sync_delay;
    uint32_t bond_db_addr;
    
    //sec msg hanlder
    void (*dev_sec_msg_handler)(struct sec_msg_t const*);    
    
};

struct app_sec_env_tag
{
    // Bond status
    uint8_t  bonded;
    uint16_t store_latency;
    //Pairing Features 
    struct dev_sec_init_t sec_init;
};

/* Public define ------------------------------------------------------------*/ 
/* Public constants ---------------------------------------------------------*/
/* Public variables ---------------------------------------------------------*/
extern const struct app_subtask_handlers app_sec_handlers;
/* Public function prototypes -----------------------------------------------*/

/**
 * @brief  Initialize the Application Security Module
 */
void dev_sec_init(struct dev_sec_init_t const* init);

/**
 * @brief Send a security request to the peer device. This function is used to require the
 * central to start the encryption with a LTK that would have shared during a previous
 * bond procedure.
 *
 * @param[in]   - conidx: Connection Index
 */
void dev_sec_send_security_req(uint8_t conidx);

/**
 * @brief  start bond by central 
 */
void dev_sec_send_bond_start(uint8_t conidx);

/**
 * @brief  start encrypt request by central
 */
void dev_sec_send_encrypt_req(uint8_t conidx);

/**
 * @brief  respond the pincode to remote when get GAPC_TK_EXCH message 
 *         and the tk_type is GAP_TK_KEY_ENTRY.
 */
void dev_sec_pincode_respond(uint8_t conidx, uint32_t pincode);
/**
 * @brief  get the bond status
 */
bool dev_sec_get_bond_status(void);
/**
 * @brief  erase all bond information
 */
void dev_sec_bond_db_erase_all(void);

/**
 * @brief  store bond information event hander
 */
int  dev_sec_bond_store_evt_handler(ke_msg_id_t const msgid, void *p_param, \
                                  ke_task_id_t const dest_id, ke_task_id_t const src_id);

uint8_t dev_sec_get_iocap(void);

void dev_bond_last_bonded_addr(struct gap_bdaddr *p_addr);
void dev_bond_last_bonded_peer_id(struct gap_bdaddr *p_addr);
void dev_bond_last_bonded_ral_info(struct gap_ral_dev_info *ral_list);
void dev_bond_resolv_addr_start(struct bd_addr* addr, uint8_t idx);
void dev_bond_search_addr_irk(struct bd_addr* addr,uint8_t addr_type);
#endif //(BLE_APP_SEC)

#endif // APP_SEC_H_

/// @} DEV_SEC
