/**
 * @file app_ble.c
 * @version v1.0.4
 *
  */
#include <string.h>
#include "device.h"
#include "gapm_task.h"               // GAP Manager Task API
#include "app_ble.h"
#include "app_usart.h"
#include "app_gpio.h"
#include "dev_sec.h"
#include "app_rdtsc.h"
#include "app_user_config.h"
#include "app_rdtss.h"
#include "ke_timer.h"
/** @addtogroup 
 * @{
 */
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
uint8_t fw_mode = 1;  // 0: master  1: slave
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
    	case APP_UART_TX_EVT:
            app_usart_tx_process();
    		break;
    	case APP_SWITCH_CMD:
            DEV_LOG_DEBUG("APP_SWITCH_CMD\r\n");
            if(ke_state_get(TASK_APP) == APP_CONNECTED)
            {
                dev_ble_disconnect();
            }else{
                //disconnect mode, stop adv or scan
                if(fw_mode == 0)
                {
                    //Stop scan
                    dev_ble_stop_scan();
                }
                else {
                    // Stop Advertising
                    dev_ble_adv_stop();
                }                
            }
            //switch mode
            if(fw_mode)
                fw_mode = 0;
            else fw_mode = 1;
            ke_timer_set(APP_SWITCH_MODE, TASK_APP, 50);
    		break;
       case APP_SWITCH_MODE:
           LedOn(LED1_PORT, LED1_PIN);           
           DEV_LOG_DEBUG("APP_SWITCH_MODE\r\n");
           if(fw_mode == 0)
            {
                DEV_LOG_INFO("Master mode\r\n");
                //Sstart scan
                dev_ble_start_scan();
            }
            else {
                DEV_LOG_INFO("Slave mode\r\n");
                // Start Advertising
                dev_ble_adv_start();
            }
           break;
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
            DEV_LOG_INFO("Connected\r\n");
            if(fw_mode == 0)
            {
                //master
                app_rdtsc_enable_prf(app_env.conidx); 
            }        
            else if(fw_mode == 1)
            {
                //slave
            }
            app_ble_connected();
            break;
        case APP_BLE_GAP_DISCONNECTED:
            if(fw_mode == 0)
            {
                // Restart scan
                dev_ble_start_scan();
            }
            else if(fw_mode == 1)
            {
                // Restart Advertising
                dev_ble_adv_start();
            }
            app_ble_disconnected();
            break;

        default:
            break;
    }

}

/**
 * @brief  scan data handler
 * @param  
 * @return 
 * @note   
 */
void app_ble_scan_data_handler(struct gapm_ext_adv_report_ind const* p_param)
{
    #if (DEV_LOG_DEBUG_ENABLE == 0)
    DEV_LOG_INFO("Found:%02x%02x%02x%02x%02x%02x, rssi:%d \r\n",
                              p_param->trans_addr.addr.addr[0],
                              p_param->trans_addr.addr.addr[1],
                              p_param->trans_addr.addr.addr[2],
                              p_param->trans_addr.addr.addr[3],
                              p_param->trans_addr.addr.addr[4],
                              p_param->trans_addr.addr.addr[5],
                              p_param->rssi);
    #endif

}

/**
 * @brief  scan state handler
 * @param  
 * @return 
 * @note   
 */
void app_ble_scan_state_handler(enum scan_state_t state)
{
    switch (state)
    {
        case SCAN_STATE_SCANING:
            DEV_LOG_INFO("Scaning.\r\n");
            break;
        case SCAN_STATE_FOUND:
            DEV_LOG_INFO("Found target.\r\n");
            break;
        case SCAN_STATE_CONN_TIMEOUT:
            DEV_LOG_INFO("Connect timeout.\r\n");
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
        case APP_ADV_MODE_FAST:
        case APP_ADV_MODE_SLOW:
            DEV_LOG_INFO("Advertising\r\n");
            break;
        case APP_ADV_MODE_STOP:
            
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
    dev_info.mac_addr_type = GAPM_STATIC_ADDR;
    dev_info.appearance = 0;
    dev_info.dev_role = GAP_ROLE_ALL;
    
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
static void app_ble_adv_init(void)
{
    struct dev_adv_params_t user_adv = {0};
    
    //init advertising data 
    user_adv.adv_data_len = CUSTOM_USER_ADVERTISE_DATA_LEN;
    memcpy(user_adv.adv_data,CUSTOM_USER_ADVERTISE_DATA,CUSTOM_USER_ADVERTISE_DATA_LEN);
    user_adv.scan_rsp_data_len = CUSTOM_USER_ADV_SCNRSP_DATA_LEN;
    memcpy(user_adv.scan_rsp_data,CUSTOM_USER_ADV_SCNRSP_DATA,CUSTOM_USER_ADV_SCNRSP_DATA_LEN);
    
    user_adv.attach_appearance  = false;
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


/**
 * @brief  ble scan initialization
 * @param  
 * @return 
 * @note   
 */
void app_ble_scan_init(void)
{
    struct dev_scan_params_t init = {0};
//    static const uint8_t target_addr[] = {"\x11\x11\x11\x11\x11\x11"};
    static const uint8_t target_name[] = "DEV_RDTS_P";
//    static const uint16_t target_uuid16 = 0x180A;
    
    init.type               = SCAN_PARAM_TYPE;
    init.dup_filt_pol       = SCAN_PARAM_DUP_FILT_POL;
    init.connect_enable     = SCAN_PARAM_CONNECT_EN;
    init.prop_active_enable = SCAN_PARAM_PROP_ACTIVE;
    init.scan_intv          = SCAN_PARAM_INTV;
    init.scan_wd            = SCAN_PARAM_WD;
    init.duration           = SCAN_PARAM_DURATION;
    init.initiating_timeout = 3000;
    
    init.filter_type    = SCAN_FILTER_BY_NAME;//SCAN_FILTER_BY_ADDRESS;
    init.filter_data    = (uint8_t*)target_name;
    
    init.ble_scan_data_handler  = app_ble_scan_data_handler;
    init.ble_scan_state_handler = app_ble_scan_state_handler;
    
    dev_ble_scan_init(&init);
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
    sec_init.bond_sync_delay        = 2000;
    
    sec_init.dev_sec_msg_handler     = NULL;
    
    dev_sec_init(&sec_init);
}

void app_ble_prf_init(void)
{
    
    //add raw data transmit server(rdts)
    dev_ble_add_prf_func_register(app_rdtsc_add_rdts);
    
    //add raw data transmit server(rdts)
    dev_ble_add_prf_func_register(app_rdtss_add_rdts);
    
}


/**
 * @brief  ble initialization
 * @param  
 * @return 
 * @note   
 */
void app_ble_master_init(void)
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
    app_ble_scan_init();
    app_ble_prf_init();

    if(fw_mode == 0)
    {
        // Restart scan
        dev_ble_start_scan();
    }
    else if(fw_mode == 1)
    {
        // Restart Advertising
        dev_ble_adv_start();
    }
}

/**
 * @brief  ble connected
 * @param  
 * @return 
 * @note   
 */
void app_ble_connected(void)
{
    //enable usart receive
    app_usart_dma_enable(ENABLE);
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
    //disable usart receive
    app_usart_dma_enable(DISABLE);
    LedOff(LED2_PORT,LED2_PIN);
}
