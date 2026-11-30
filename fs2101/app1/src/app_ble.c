/**
 * @file app_ble.c
  *
 */
#include <string.h>
#include "device.h"
#include "gapm_task.h"               // GAP Manager Task API
#include "app_ble.h"
#include "app_gpio.h"
#include "dev_sec.h"
#include "app_hid.h"
#include "app_dis.h"
#include "app_batt.h"
#include "app_user_config.h"
#include "dev_log.h"
#if (APP_RC_SVC_ENABLE)
#include "app_dev_ius.h"
#endif //APP_RC_SVC_ENABLE
/** @addtogroup 
 * @{
 */
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/

/* Private functions ---------------------------------------------------------*/
void app_ble_connected(void);
void app_ble_disconnected(void);

/**
 * @brief  user message handler
 * @param  
 * @return 
 * @note   
 */
void app_user_msg_handler(ke_msg_id_t const msgid, void const *p_param)
{
    
    switch (msgid)
    {
    	case APP_HID_MOUSE_TIMEOUT_TIMER:
            app_hid_mouse_timeout_timer_handler(msgid,p_param);
    		break;
    	case  APP_KEY_DETECTED:
        {
            app_key_press_timeout_handler();
        }break;
    	default:
    		break;
    }
 

}

/**
 * @brief  ble message handler
 * @param  
 * @return 
 * @note   
 */
void app_ble_msg_handler(struct ble_msg_t const *p_ble_msg)
{
    switch (p_ble_msg->msg_id)
    {
        case APP_BLE_OS_READY:
            DEV_LOG_INFO("APP_BLE_OS_READY\r\n");
            break;
        case APP_BLE_GAP_CONNECTED:
            app_batt_enable_prf(app_env.conidx);
            app_hid_enable_prf(app_env.conidx);
        
            app_ble_connected();
            break;
        case APP_BLE_GAP_DISCONNECTED:
            app_ble_disconnected();
            break;

        default:
            break;
    }

}

/**
 * @brief  advertising message handler
 * @param  
 * @return 
 * @note   
 */
void app_ble_adv_msg_handler(enum app_adv_mode adv_mode)
{
    switch (adv_mode)
    {
        case APP_ADV_MODE_DIRECTED:
            
            break;
        case APP_ADV_MODE_FAST:
            
            break;
        case APP_ADV_MODE_SLOW:
            
            break;
        default:
            break;
    }

}

/**
 * @brief  advertising message handler
 * @param  
 * @return 
 * @note   
 */
void app_ble_sec_msg_handler(struct sec_msg_t const * p_msg)
{
    switch (p_msg->msg_id)
    {
        case DEV_SEC_PINCODE_DISPLAY:
            
            break;
        case DEV_SEC_PAIR_SUCCEED:
            ke_timer_set(APP_PARAMS_UPDATE_EVT, TASK_APP, FIRST_CONN_PARAMS_UPDATE_DELAY);
            break;
        case DEV_SEC_PAIR_FAILED:
            
            break;
        default:
            break;
    }

}
    

/**
 * @brief  ble GAP initialization
 * @param  
 * @return 
 * @note   
 */
void app_ble_gap_params_init(void)
{
    struct dev_gap_params_t dev_info = {0};
    uint8_t *p_mac = SystemGetMacAddr();
    //get UUID from trim stored
    if(p_mac != NULL)
    {
        //set the uuid as mac address
        memcpy(dev_info.mac_addr.addr, p_mac , BD_ADDR_LEN); 
    }
    else{
        memcpy(dev_info.mac_addr.addr, "\x01\x02\x03\x04\x05\x06" , BD_ADDR_LEN);
    }
    

    /* init params*/
    dev_info.dev_role       = GAP_ROLE_PERIPHERAL;
    dev_info.mac_addr_type  = GAPM_STATIC_ADDR;
    dev_info.appearance     = 0x03C0;							//ADV_APPEARANCE_HUMAN_INTERFACE_DEVICE_HID;
    
    dev_info.dev_name_len = sizeof(CUSTOM_DEVICE_NAME)-1;
    memcpy(dev_info.dev_name, CUSTOM_DEVICE_NAME, dev_info.dev_name_len); 
   
    dev_info.dev_conn_param.intv_min = MSECS_TO_UNIT(MIN_CONN_INTERVAL,MSECS_UNIT_1_25_MS);
    dev_info.dev_conn_param.intv_max = MSECS_TO_UNIT(MAX_CONN_INTERVAL,MSECS_UNIT_1_25_MS);
    dev_info.dev_conn_param.latency  = SLAVE_LATENCY;
    dev_info.dev_conn_param.time_out = MSECS_TO_UNIT(CONN_SUP_TIMEOUT,MSECS_UNIT_10_MS);
    dev_info.conn_param_update_delay = FIRST_CONN_PARAMS_UPDATE_DELAY;
    
    dev_ble_gap_init(&dev_info);
    
}

/**
 * @brief  ble advertising initialization
 * @param  
 * @return 
 * @note   
 */
void app_ble_adv_init(void)
{
    struct dev_adv_params_t user_adv = {0};
    
    //init advertising data 
    user_adv.adv_data_len = CUSTOM_USER_ADVERTISE_DATA_LEN;
    memcpy(user_adv.adv_data,CUSTOM_USER_ADVERTISE_DATA,CUSTOM_USER_ADVERTISE_DATA_LEN);
    user_adv.scan_rsp_data_len = CUSTOM_USER_ADV_SCNRSP_DATA_LEN;
    memcpy(user_adv.scan_rsp_data,CUSTOM_USER_ADV_SCNRSP_DATA,CUSTOM_USER_ADV_SCNRSP_DATA_LEN);
    
    user_adv.attach_appearance  = true;
    user_adv.attach_name        = true;
    user_adv.ex_adv_enable      = false;
    user_adv.adv_phy            = PHY_1MBPS_VALUE;
    
    //init advertising params
    user_adv.directed_adv.enable = false;

    user_adv.fast_adv.enable    = true;
    user_adv.fast_adv.duration  = CUSTOM_ADV_FAST_DURATION;
    user_adv.fast_adv.adv_intv  = CUSTOM_ADV_FAST_INTERVAL;
    
    user_adv.slow_adv.enable    = true;  
    user_adv.slow_adv.duration  = CUSTOM_ADV_SLOW_DURATION;
    user_adv.slow_adv.adv_intv  = CUSTOM_ADV_SLOW_INTERVAL;
    
    user_adv.ble_adv_msg_handler = app_ble_adv_msg_handler;
    
    dev_ble_adv_init(&user_adv);
    

}

void app_ble_sec_init(void)
{
    struct dev_sec_init_t sec_init = {0};
    
    sec_init.rand_pin_enable = false;
    sec_init.pin_code = 123456;
    
    sec_init.pairing_feat.auth      = ( SEC_PARAM_BOND | (SEC_PARAM_MITM<<2) | (SEC_PARAM_LESC<<3) | (SEC_PARAM_KEYPRESS<<4) );
    sec_init.pairing_feat.iocap     = SEC_PARAM_IO_CAPABILITIES;
    sec_init.pairing_feat.key_size  = SEC_PARAM_KEY_SIZE;
    sec_init.pairing_feat.oob       = SEC_PARAM_OOB;
    sec_init.pairing_feat.ikey_dist = SEC_PARAM_IKEY;
    sec_init.pairing_feat.rkey_dist = SEC_PARAM_RKEY;
    sec_init.pairing_feat.sec_req   = SEC_PARAM_SEC_MODE_LEVEL;
    
    sec_init.bond_enable            = BOND_STORE_ENABLE;
    sec_init.bond_db_addr           = BOND_DATA_BASE_ADDR;
    sec_init.bond_max_peer          = MAX_BOND_PEER;
    sec_init.bond_sync_delay        = 5000;
    
    sec_init.dev_sec_msg_handler     = app_ble_sec_msg_handler;
    
    dev_sec_init(&sec_init);

    /* 绑定库诊断：直接读 flash 里的 valid_flag / num，避免把「已绑定但读不到」
     * 误判成「未绑定」。BOND_DATA_BASE_ADDR 必须与量产 flash 布局一致。 */
    {
        volatile const uint16_t *p_valid = (volatile const uint16_t *)BOND_DATA_BASE_ADDR;
        volatile const uint8_t  *p_num   = (volatile const uint8_t  *)(BOND_DATA_BASE_ADDR + 2u);
        /* valid=0xFFFF 表示该扇区还是擦除态（从未绑定过）；0x1234 才是有效标记 */
        DEV_LOG_INFO("[BOND] addr=0x%08X valid=0x%04X(need 0x1234) num=%u\r\n",
                     (unsigned)BOND_DATA_BASE_ADDR,
                     (unsigned)*p_valid, (unsigned)*p_num);
    }
}

void app_ble_prf_init(void)
{
    //add device informaiton server
    dev_ble_add_prf_func_register(app_dis_add_dis);    
    //add battery level server
    dev_ble_add_prf_func_register(app_batt_add_bas);
    //add raw data transmit server(rdts)
    dev_ble_add_prf_func_register(app_hid_add_hids);
#if (APP_RC_SVC_ENABLE)
    //add RC service(GY/T 407 remote control)
    {
        bool ok = dev_ble_add_prf_func_register(app_dev_ius_add_dev_ius);
        DEV_LOG_INFO("[RC] prf register=%u\r\n", (unsigned)ok);
    }
#endif //APP_RC_SVC_ENABLE

    
    
}

/**
 * @brief  ble initialization
 * @param  
 * @return 
 * @note   
 */
void app_ble_init(void)
{
    struct dev_stack_cfg_t app_handler = {0};
    app_handler.ble_msg_handler  = app_ble_msg_handler;
    app_handler.user_msg_handler = app_user_msg_handler;
    app_handler.lsc_cfg          = BLE_LSC_LSI_32000HZ;
    //initialization ble stack
    dev_ble_stack_init(&app_handler);
    
    app_ble_gap_params_init();
    app_ble_sec_init();
    app_ble_adv_init();
    app_ble_prf_init();
    //start adv
    dev_ble_adv_start();
}

/**
 * @brief  ble connected
 * @param  
 * @return 
 * @note   
 */
void app_ble_connected(void)
{
    LedOn(LED2_PORT,LED2_PIN);   
    
}

/**
 * @brief  ble disconnected
 * @param  
 * @return 
 * @note   
 */
void app_ble_disconnected(void)
{
    // Restart Advertising
    dev_ble_adv_start();
    
    LedOff(LED2_PORT,LED2_PIN);
}
