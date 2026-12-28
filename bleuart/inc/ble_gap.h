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

// 配对/APP 连接广播活跃标志：组合键触发后为 true，控制 LED2 闪烁与广播选择
extern volatile bool g_pairing_active;

/* 手机 APP 键值下载的“只连接不配对”模式（音量- K7 + 返回 K19 长按 3s 触发）：
 * 开启后广播可发现可连接，若当前连着机顶盒只断链不清绑定；等待期间已绑定机顶盒
 * 用旧 LTK 自动回连会被拒绝并继续等待手机；非绑定手机连接后拒绝 SMP 配对/绑定，
 * 不恢复旧 STB 的 RC CONF、不强制打开 HID/语音/RC CCCD；手机断开后自动退出本模式
 * 并按原绑定恢复机顶盒回连。 */
void ble_gap_app_connect_begin(void);
bool ble_gap_app_connect_active(void);
/* iPhone APP 退出下载页只取消 UPG 通知订阅；APP 只连接模式下请求任务上下文断开手机。 */
void ble_gap_app_connect_request_close(void);

// 获取当前已连接对端句柄；未连接时返回 NULL。
peer_t ble_gap_get_peer(void);

/** 获取协商后的 ATT MTU（未协商时为 23，键值下载要求 ≥139） */
uint16_t ble_gap_get_mtu(void);
/* 当前对端最近一次链路层数据长度事件的 TX octets；未收到事件时为 0。 */
uint16_t ble_gap_get_tx_octets(void);

/* 请求语音工作态参数，结果由 GAP 事件异步更新。 */
void ble_gap_request_voice_interval(void);
/* 休眠唤醒保留连接后由主循环延时恢复工作态参数（不在唤醒调用栈里直接发请求）。 */
void ble_gap_schedule_working_restore(void);
/* 已确认间隔 ≤23.75 ms（19 单位）才就绪；间隔未知(0)按未就绪等待；厂测始终就绪。 */
bool ble_gap_voice_interval_ready(void);

void ble_gap_process_disconnect_pending(void);

/** 休眠唤醒后重建 GATT 服务表 (触发 Service Changed, 使 STB 失效缓存重订阅) */

// LED 指示：STB 配对等待绑定/APP 等待手机时蓝灯持续快闪，绑定成功/手机连接后慢闪两下后熄灭；识别到厂测工装后熄灭
void ble_gap_led_indicate(void);
/* 重启配对/连接指示灯状态机（回到熄灭），供重复触发 STB 配对或 APP 连接模式时调用（详见 ble_gap.c 注释） */
void ble_gap_pairing_led_restart(void);
/* 厂测工装已发来 F7 56 46 厂测帧：停止快闪并熄灭，断开或重新触发后恢复 */
void ble_gap_pairing_led_hold(void);
/* 已连接+已绑定时再按 STB 配对组合键：保持原配对，蓝灯慢闪两下（同 §7.2 配对成功口径） */
void ble_gap_pairing_led_ok(void);

void ble_gap_clear_bonding_info(void);

extern void ble_rf_tx_power_set(ble_rf_tx_power_t pwr);

#endif

