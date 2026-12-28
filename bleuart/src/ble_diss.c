/*****************************************************************************
 * Copyright (c) 2023, Barrot Technology Co.,Ltd..
 *
 * All rights reserved.
 * ****************************************************************************
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the disclaimer below.
 *
 * Barrot's name may not be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * DISCLAIMER: THIS SOFTWARE IS PROVIDED BY BARROT'S "AS IS" AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT ARE
 * DISCLAIMED. IN NO EVENT SHALL BARROT'S BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA,
 * OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * ****************************************************************************/

/**
 * @file ble_diss.c
 * @author Barrot Firmware Team
 * @version v1.0.2
 *
 * @copyright Copyright (c) 2023, Barrot Technology Co.,Ltd.. All rights reserved.
 */

#include "ble_diss.h"
#include "rc_protocol.h"

gatt_svc_t device_info_svc = NULL;
/* DIS 精简为只保留 Firmware Revision String 与 PnP ID，减少常驻 GATT 堆占用。 */
gatt_chr_t device_info_chr3 = NULL;
gatt_chr_t device_info_chr8 = NULL;


void device_info_svc_cbk(gatt_event_t event, void *context, void *param)
{
    switch (event) {
        case GATTS_EV_SERVICE_START: {
            gatt_svc_start_t *in = (gatt_svc_start_t *)param;
            co_printf("[DISS ] svc start = %X\r\n", in->result);
            break;
        }
    }
}

void device_info_chr3_cbk(gatt_event_t event, void *context, void *param)
{
    co_printf("[DISS ] device_info_chr3_cbk event %d\n", event);
    switch (event) {
        case GATTS_EV_CHR_VALUE_READ_REQ: {
            gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
            uint8_t val[] = RC_READ_VAL_DEVICE_SW_VERSION;
            gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK, val, (uint16_t)(sizeof(val) - 1U));
            co_printf("[DISS ] Firmware Revision String value read successfully\n");
            break;
        }
    }
}

void device_info_chr8_cbk(gatt_event_t event, void *context, void *param)
{
    co_printf("[DISS ] device_info_chr8_cbk event %d\n", event);
    switch (event) {
        case GATTS_EV_CHR_VALUE_READ_REQ: {
            gatt_chr_val_read_req_t *in = (gatt_chr_val_read_req_t *)param;
            uint8_t val[] = {0x01, 0x45, 0x75, 0x71, 0x01, 0x00, 0x03};
            gatts_chr_val_read_rsp(in->peer, in->chr, GATT_OK, val, sizeof(val));
            co_printf("[DISS ] PnP ID value read successfully\n");
            break;
        }
    }
}

int ble_device_info_init(void)
{
    uuid_t svc_uuid = {
          UUID_LEN_16
        , UUID16_VAL_SET(0x180A)
    };
    device_info_svc = gatts_svc_create(&svc_uuid, device_info_svc_cbk, NULL);

    /*
     * 保留的两个只读特征走 gatts_chr_ro_add（GATTS_ChrAdd_Value 路径），
     * 规避 SDK 的 GATTS_ChrAdd 特征声明 UUID 偏移问题。
     * 其余 DIS 特征（System ID、Model/Serial/硬软件版本、厂商名、IEEE 11073、
     * 以及 Software Revision）均未注册，以节省 0x180A 常驻堆占用。
     */

    // chr3: Firmware Revision String (0x2A26)
    {
        uuid_t uuid = { UUID_LEN_16, UUID16_VAL_SET(0x2A26) };
        uint8_t val[] = RC_READ_VAL_DEVICE_SW_VERSION;
        device_info_chr3 = gatts_chr_ro_add(device_info_svc, &uuid,
                            GATT_CHR_PROP_READ,
                            ATT_PERM_READ,
                            device_info_chr3_cbk, NULL,
                            val, (uint8_t)(sizeof(val) - 1U));
    }

    // chr8: PnP ID (0x2A50)
    {
        uuid_t uuid = { UUID_LEN_16, UUID16_VAL_SET(0x2A50) };
        uint8_t val[] = {0x01, 0x45, 0x75, 0x71, 0x01, 0x00, 0x03};
        device_info_chr8 = gatts_chr_ro_add(device_info_svc, &uuid,
                            GATT_CHR_PROP_READ,
                            ATT_PERM_READ,
                            device_info_chr8_cbk, NULL,
                            val, sizeof(val));
    }
    gatts_svc_start(device_info_svc);
    return 0;
}
