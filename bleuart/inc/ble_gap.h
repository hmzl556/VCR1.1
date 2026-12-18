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
 * @file ble_gap.h
 * @author Barrot Firmware Team
 * @version v1.0.2
 *
 * @copyright Copyright (c) 2023, Barrot Technology Co.,Ltd.. All rights reserved.
 */
#ifndef _BLE_GAP_H_
#define _BLE_GAP_H_
#include "gap.h"
int ble_gap_init(void);

// 配对广播活跃标志：仅 音量- K7 + 机顶盒业务 K23 组合键触发后为 true，控制 LED2 闪烁
extern volatile bool g_pairing_active;

// 获取当前已连接对端句柄；未连接时返回 NULL。
peer_t ble_gap_get_peer(void);

/** 获取协商后的 ATT MTU（未协商时为 23，键值下载要求 ≥139） */
uint16_t ble_gap_get_mtu(void);

void ble_gap_process_disconnect_pending(void);

/** 休眠唤醒后重建 GATT 服务表 (触发 Service Changed, 使 STB 失效缓存重订阅) */

// LED 指示：配对中蓝灯持续快闪，配对成功后慢闪三下（外壳背面说明）
void ble_gap_led_indicate(void);
/* 重启配对指示灯状态机（回到熄灭），供重复配对时调用（详见 ble_gap.c 注释） */
void ble_gap_pairing_led_restart(void);
/* 已连接+已绑定时再按配对组合键的反馈：蓝灯慢闪两下（保持原配对，同 §7.2 配对成功口径） */
void ble_gap_pairing_led_ok(void);

void ble_gap_clear_bonding_info(void);

extern void ble_rf_tx_power_set(ble_rf_tx_power_t pwr);

#endif

