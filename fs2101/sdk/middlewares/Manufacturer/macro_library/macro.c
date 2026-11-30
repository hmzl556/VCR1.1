#include <stdint.h>
#include <stdbool.h>
#include "app_user_config.h"


#ifdef SLEEP_LP_TIMER_ENABLE
    bool sleep_lp_timer_enable = 1;
#else
    bool sleep_lp_timer_enable = 0;
#endif

#if DEV_LOG_LPUART_ENABLE
    bool dev_log_lpuart_enable = 1;
#else
    bool dev_log_lpuart_enable = 0;
		void dev_log_lpuart_deinit(){};
			void dev_log_lpuart_init(){};
#endif

#if DEV_LOG_USART_ENABLE
    bool dev_log_usart_enable = 1;
#else
    bool dev_log_usart_enable = 0;
		
		void dev_log_usart_deinit(){};
		void dev_log_usart_init(){};
#endif

#if BLE_HOST_PRESENT
    bool ble_host_present = 1;
#else
    bool ble_host_present = 0;
#endif

#if BT_EMB_PRESENT
    bool bt_emb_present = 1;
#else
    bool bt_emb_present = 0;
#endif

#if BLE_EMB_PRESENT
    bool ble_emb_present = 1;
#else
    bool ble_emb_present = 0;
#endif

#if RW_DEBUG
    bool rw_debug = 1;
#else
    bool rw_debug = 0;
#endif

#if DISPLAY_SUPPORT
    bool display_support = 1;
#else
    bool display_support = 0;
#endif

#if BLE_ECC
    bool ble_ecc = 1;
#else
    bool ble_ecc = 0;
#endif

#if H4TL_SUPPORT
    bool h4tl_support = 1;
#else
    bool h4tl_support = 0;
#endif

#if H4TL_NB_CHANNEL
    bool h4tl_nb_channel = 1;
#else
    bool h4tl_nb_channel = 0;
#endif

#if HCI_PRESENT
    bool hci_present = 1;
#else
    bool hci_present = 0;
#endif

#if AHI_TL_SUPPORT
    bool ahi_tl_support = 1;
#else
    bool ahi_tl_support = 0;
#endif

#if RW_WLAN_COEX
    bool rw_wlan_coex = 1;
#else
    bool rw_wlan_coex = 0;
#endif

#if DEV_LSI_CALIB_EN
    bool dev_lsi_calib_en = 1;
#else
    bool dev_lsi_calib_en = 0;
#endif

#if ENABLE_FIRMWARE_AUTH
    bool enable_firmware_auth = 1;
#else
    bool enable_firmware_auth = 0;
#endif
