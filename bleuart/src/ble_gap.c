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
 * @file ble_gap.c
 * @author Barrot Firmware Team
 * @version v1.0.2
 *
 * @copyright Copyright (c) 2023, Barrot Technology Co.,Ltd.. All rights reserved.
 */
#include <stdio.h>
#include "gap.h"
#include "gatt.h"
#include "co_printf.h"
#include "ble_gap.h"
#include "ble_adv.h"
#include "br_timer.h"
#include "gmem.h"
#include "app_voice_ctrl.h"
#include "ble_dtss.h"
#include "userhard.h"
#include "task_keyscan.h"
#include "ble_hid_kbd.h"
#include "rc_trans_assembly.h"
#include "ble_rc_svc.h"
#include "ble_bas.h"
#include "rc_cat1_bridge.h"
#include "pm_standby.h"
#include "pm_config.h"
#include "pm_state.h"       /* 电源管理状态机 — 连接/断连通知 */
#include "combo_key.h"      /* 组合键管理器 — 解配进行中判断     */
#include "udp_ota.h"
#ifndef BLE_CONN_PARAM_PERSIST_ENABLE
#define BLE_CONN_PARAM_PERSIST_ENABLE 0 // 默认不启用连接参数持久化，避免误操作导致 Flash 损耗
#endif

#if BLE_CONN_PARAM_PERSIST_ENABLE
#include "qflash.h"
#include "br_dfu_boot.h"
#endif

// ====== 配对信息持久化（Bonding Info Persistence）======
// 将首次连接后的配对信息（LTK/IRK等）保存到Flash，
// 保证重新上电后机顶盒可以根据保存的绑定信息自动连接遥控器
#ifndef BLE_BONDING_PERSIST_ENABLE
#define BLE_BONDING_PERSIST_ENABLE  1  // 默认使能配对信息持久化
#endif

// #if BLE_BONDING_PERSIST_ENABLE
// // 需要包含qflash和地址定义（无论连接参数持久化是否开启）
// #include "qflash.h"
// #include "br_dfu_boot.h"

// // 绑定数据存储在 APP1 区域末尾的最后一个扇区
// // APP1: 0x01004000 ~ 0x01020000 (112KB)，遥控器固件通常 < 60KB，末尾安全
// // 固件占用 0x01000000~0x0101F428（含 RW 初始化数据），APP1 末尾无空闲
// // 使用 APP2 末尾扇区（0x0103B000），与固件/OTA 区均不重叠
// #ifndef BLE_BONDING_STORE_ADDR
// #define BLE_BONDING_STORE_ADDR      (BR_APP2_START_ADDRESS + BR_APP2_DEFAULT_SIZE - FLASH_SECTOR_SIZE)
// #endif
// #define BLE_BONDING_STORE_MAGIC     0x424F4E44  // "BOND"
// #define BLE_BONDING_STORE_VER       2           // v2: 新增对端地址字段
// #define BLE_BONDING_MAX_DATA_SZ     256         // 最大绑定数据大小（实际通常<100字节）
#if BLE_BONDING_PERSIST_ENABLE
#include "qflash.h"
#include "flash_layout.h"//回连绑定信息存储在FLASH中，在此文件中定义了BLE_BONDING_STORE_ADDR
/* BLE 绑定扇区 @ 0x01069000（OTA 配置扇区 + 4KB） */
#define BLE_BONDING_STORE_MAGIC     0x424F4E44  // "BOND"
#define BLE_BONDING_STORE_VER       2           // v2: 新增对端地址字段
#define BLE_BONDING_MAX_DATA_SZ     256         // 最大绑定数据大小（实际通常<100字节）


// 绑定信息Flash存储头部（后面紧跟实际绑定数据）
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t data_sz;           // 有效绑定数据大小（字节）
    uint8_t  peer_addr_type;    // 对端身份地址类型（用于白名单）
    uint8_t  peer_addr[6];      // 对端 BD_ADDR（用于白名单回连过滤）
    uint32_t checksum;          // 对data的简单求和校验
    // 紧接着: uint8_t data[data_sz];
} ble_bonding_store_hdr_t;
#endif

peer_t g_peer = NULL; // 当前连接的 Peer 设备句柄，NULL 表示未连接
uint32_t conn_update_timer_id = BR_TIMER_INVALID_HANDLER;

static volatile uint8_t s_disconnect_work_pending = 0U;

#if BLE_CONN_PARAM_PERSIST_ENABLE
#ifndef BLE_CONN_PARAM_STORE_ADDR
#define BLE_CONN_PARAM_STORE_ADDR BR_APP_DATA_START_ADDRESS
#endif
#endif

// 连接参数持久化数据的魔数/版本
#define BLE_CONN_PARAM_STORE_MAGIC 0x434F4E4E
#define BLE_CONN_PARAM_STORE_VER   1

// 连接间隔范围（单位 1.25ms）
#define BLE_CONN_INTV_MIN_5MS      0x0004//最小连接间隔 5ms
#define BLE_CONN_INTV_MAX_50MS     0x0028//最大连接间隔 50ms
#define BLE_CONN_INTV_MIN_LL       0x0001
#define BLE_CONN_INTV_MAX_LL       0x0004

// 从机延迟范围（单位：连接事件个数）；无符号字段允许 0，工作态 A/B 首选也为 0
#define BLE_CONN_LATENCY_MAX       100// 最大从机延迟 100 个连接事件（非强制要求，按 BLE 5.0 通用推荐值保留）

// 首选工作态参数（固定请求 10ms / latency 0；待机/休眠仍为 50ms / latency 100）
#define BLE_CONN_WORK_INTV         0x0008// 首选连接间隔 10ms，符合GY/T 407-2024 条款
#define BLE_CONN_WORK_INTV_MAX     0x0009U// 对端可回退 11.25ms；本次仍按有效快链路使用
#define BLE_CONN_WORK_LATENCY      0    // A/B：工作态从机延迟 0，取消跳过连接事件
#define BLE_CONN_WORK_TIMEOUT      800
#define BLE_CONN_VOICE_READY_MAX_INTV 19U /* 19 × 1.25ms = 23.75ms */

typedef struct {
	uint32_t magic;
	uint16_t version;
	uint16_t reserved;
	uint16_t intv_min;
	uint16_t intv_max;
	uint16_t latency;
	uint16_t timeout;
	uint32_t checksum;
} ble_conn_param_store_t;

// 最近一次合规的连接参数（默认从持久化或内置值恢复）
static ble_conn_param_store_t g_last_good_params = {0};

static uint32_t ble_conn_param_checksum(const ble_conn_param_store_t *p)
{
	// 简单校验：异或字段，便于检测读写错误
	uint32_t sum = 0;
	sum ^= p->magic;
	sum ^= p->version;
	sum ^= p->intv_min;
	sum ^= p->intv_max;
	sum ^= p->latency;
	sum ^= p->timeout;
	return sum;
}

static bool ble_conn_params_is_work_range(uint16_t intv_min, uint16_t intv_max, uint16_t latency)
{
	// 强制范围检查：连接间隔 + 延迟数必须在规范区间内
	if (intv_min < BLE_CONN_INTV_MIN_5MS || intv_max > BLE_CONN_INTV_MAX_50MS) {
		return false;
	}
	if (intv_min > intv_max) {
		return false;
	}
	if (latency > BLE_CONN_LATENCY_MAX) {
		return false;
	}
	return true;
}

static void ble_conn_params_set_default(ble_conn_param_store_t *out)
{
	// 默认工作态参数（合规）
	out->magic = BLE_CONN_PARAM_STORE_MAGIC;
	out->version = BLE_CONN_PARAM_STORE_VER;
	out->reserved = 0;
	out->intv_min = BLE_CONN_WORK_INTV;   // 符合GY/T 407-2024 条款5.1.2.3：10ms 在 5ms~50ms 范围内
	out->intv_max = BLE_CONN_WORK_INTV;   // 符合GY/T 407-2024 条款5.1.2.3：10ms 在 5ms~50ms 范围内
	out->latency = BLE_CONN_WORK_LATENCY; // 工作态首选从机延迟 0（A/B）
	out->timeout = BLE_CONN_WORK_TIMEOUT; // 非强制参数：按 BLE 5.0 通用推荐值保留
	out->checksum = ble_conn_param_checksum(out);
}

static void ble_conn_params_save(const ble_conn_param_store_t *params)
{
#if BLE_CONN_PARAM_PERSIST_ENABLE
	// 写入 Flash（注意：仅在开启持久化且地址安全时使用）
	ble_conn_param_store_t tmp = *params;
	tmp.checksum = ble_conn_param_checksum(&tmp);
	Qflash_Erase_Sector(BLE_CONN_PARAM_STORE_ADDR);
	Qflash_Write(BLE_CONN_PARAM_STORE_ADDR, (uint8_t *)&tmp, sizeof(tmp));
#else
	(void)params;
#endif
}

static bool ble_conn_params_load(ble_conn_param_store_t *out)
{
#if BLE_CONN_PARAM_PERSIST_ENABLE
	// 从 Flash 读取并做完整性与范围校验
	Qflash_Read(BLE_CONN_PARAM_STORE_ADDR, (uint8_t *)out, sizeof(*out));
	if (out->magic != BLE_CONN_PARAM_STORE_MAGIC || out->version != BLE_CONN_PARAM_STORE_VER) {
		return false;
	}
	if (out->checksum != ble_conn_param_checksum(out)) {
		return false;
	}
	if (!ble_conn_params_is_work_range(out->intv_min, out->intv_max, out->latency)) {
		return false;
	}
	return true;
#else
	(void)out;
	return false;
#endif
}

static void ble_conn_params_apply(peer_t peer, const ble_conn_param_store_t *params)
{
	// 向控制器发起连接参数更新请求
	le_conn_update_t par;
	par.peer = peer;
	par.intv_min = params->intv_min;
	par.intv_max = params->intv_max;
	par.latency_max = params->latency;
	par.timeout = params->timeout;
	par.ce_len_min = 0;
	par.ce_len_max = 0;
	le_conn_update(&par);
}

// CCCD 自旋重试：连接建立时立即起，每 500ms 检查一次，最多 6 次（约 2.5s），STB 写了就停
#define CCCD_RETRY_INTERVAL_MS  500
#define CCCD_RETRY_MAX          6

static uint32_t s_cccd_retry_tid = BR_TIMER_INVALID_HANDLER;
static uint8_t s_cccd_retry_count, s_connection_generation;
static uint16_t s_conn_interval;
/* 组合键触发的 BLE 会话标志：g_pairing_active 控制连接广播与 LED 提示，
 * s_app_link_only 区分非 APP 会话（0）与手机 APP 键值下载的“只连接不配对”模式：
 *   0=非 APP 模式，1=已触发等待手机连接（不配对、不绑定），2=非绑定手机已连接（连接期间仍拒绝配对），
 *   3=iPhone APP 退出下载页取消 UPG 订阅，等待下一轮任务上下文主动断链。 */
#define APP_LINK_NONE     0u
#define APP_LINK_WAIT     1u
#define APP_LINK_CONNECTED 2u
#define APP_LINK_CLOSING   3u
static uint8_t s_app_link_only;
/* APP 等待期连续拒绝已绑定 STB 回连的次数：前 3 次逐条打印，之后每 10 次或结束时汇总。 */
static uint16_t s_app_reject_count;
volatile bool g_pairing_active = false;

static void app_reject_log_end(void)
{
    if (s_app_reject_count > 3u && (s_app_reject_count % 10u) != 0u) {
        co_printf("[GAP  ] APP connect-only: bonded STB reconnect rejected total %u times\r\n",
                  (unsigned)s_app_reject_count);
    }
    s_app_reject_count = 0u;
}

static void app_reject_note(void)
{
    ++s_app_reject_count;
    if (s_app_reject_count <= 3u) {
        co_printf("[GAP  ] APP connect-only: reject bonded STB reconnect, keep waiting\r\n");
    } else if ((s_app_reject_count % 10u) == 0u) {
        co_printf("[GAP  ] APP connect-only: bonded STB reconnect rejected %u times (throttled)\r\n",
                  (unsigned)s_app_reject_count);
    }
}
/* 新会话从默认 ATT MTU 开始，只接收当前对端的协商结果。 */
static uint16_t s_att_mtu = 23U;
static uint16_t s_tx_octets;
/* 工作态参数恢复：待机/休眠改为语音可用的 18.75ms/lat100 后，唤醒时若 GAP 已确认的
 * 间隔 ≤23.75ms，可直接按该间隔开录，同时仍由主循环延时请求 10ms/lat0 升级吞吐。
 * 缓存为 0（未知）或 >23.75ms 时清 0，等新的 GAP 成功回报后才允许语音。
 * 请求挂起期间不重复发送；超过 CONN_UPDATE_RETRY_MS 无回报才允许语音路径重发一次。
 * 实机证明每 900ms 连续发 le_conn_update 会让 STB 始终不回报，因此不做周期重发。 */
#define WAKE_CONN_RESTORE_DELAY_MS  50U
#define CONN_UPDATE_RETRY_MS        900U
static uint8_t s_conn_update_pending;
static uint8_t s_wake_restore_armed;
static uint32_t s_conn_update_pending_ms;
static void conn_parm_updata_handle(uint8_t event, void *arg);

void ble_gap_schedule_working_restore(void)
{
    if (g_peer == NULL || vcr_factory_active()) return;
    /* 休眠参数本身已≤23.75ms时保留缓存供立即开录；慢链路/未知仍清0等待新回报。 */
    if (s_conn_interval == 0u || s_conn_interval > BLE_CONN_VOICE_READY_MAX_INTV) {
        s_conn_interval = 0u;
    }
    s_wake_restore_armed = 0u;
    s_conn_update_pending = 0u;
    if (conn_update_timer_id != BR_TIMER_INVALID_HANDLER) {
        (void)sdk_timer_del(conn_update_timer_id);
        conn_update_timer_id = BR_TIMER_INVALID_HANDLER;
    }
    /* 只保留一个待执行的恢复请求，50ms 后由主循环上下文的 sdk 定时器回调发出。 */
    s_conn_update_pending = 1u;
    s_conn_update_pending_ms = app_now_ms();
    s_wake_restore_armed = 1u;
    conn_update_timer_id = sdk_timer_add(WAKE_CONN_RESTORE_DELAY_MS,
                                         s_connection_generation, conn_parm_updata_handle, NULL);
    if (conn_update_timer_id == BR_TIMER_INVALID_HANDLER) {
        s_conn_update_pending = 0u;
        s_wake_restore_armed = 0u;
    }
}

bool ble_gap_voice_interval_ready(void)
{
    /* 19 × 1.25 ms = 23.75 ms；常规 3 帧包每 24 ms 产生一包。
     * s_conn_interval == 0：本次连接尚无成功的更新回报，初始间隔未知（可能仍是
     * 慢链路），按未就绪等待首次 [GAP] conn upd 成功且 ≤19 再开录；厂测沿用
     * 工装 Dongle 设置的间隔，不等待。 */
    if (vcr_factory_active()) return true;
    return s_conn_interval != 0U && s_conn_interval <= BLE_CONN_VOICE_READY_MAX_INTV;
}

/* HID / 语音(chr0+chr2 双通道) / RC(订阅+本会话 CONF) 全部就绪才停自旋 */
static int cccd_all_channels_ready(void)
{
    return hid_kbd_is_any_cccd_enabled() &&
           ble_dtss_ready_channels() == (BLE_DTSS_DATA_READY | BLE_DTSS_CTRL_READY) &&
           ble_rc_svc_is_subscribed() && !ble_rc_svc_needs_restore();
}

static void cccd_retry_handle(uint8_t event, void *arg)
{
    (void)arg;
    if (event != s_connection_generation || g_peer == NULL) return;
    s_cccd_retry_tid = BR_TIMER_INVALID_HANDLER;
    /* APP 只连接模式是手机键值下载，不是 STB 语音/RC/HID 会话：不强制打开任何 CCCD。 */
    if (ble_gap_app_connect_active()) {
        s_cccd_retry_count = 0u;
        return;
    }
    /* 这里不能要求 peer_bonded_count() > 0：恢复出厂后首次配对时，绑定/加密在连接之后才完成，
     * 旧逻辑在未绑定时直接 return 且不再重排定时器，绑定完成后再也没人打开 CCCD →
     * 按键被 hid_kbd_send_report() 静默丢弃
     * （现场：恢复出厂→组合键重配→已连接，按键只亮蓝灯、机顶盒收不到键值）。 */
    if (cccd_all_channels_ready()) {
        s_cccd_retry_count = 0u;
        return;
    }
    if (++s_cccd_retry_count >= CCCD_RETRY_MAX) {
        /*
         * 距离断联回连后 STB 带旧缓存随机跳过订阅, 或只完成部分
         * 初始化 (实测出现过: chr0/RC-KEY-NOTIFY 已订阅, 但 chr2/
         * 能力协商/CONF 缺失, 语音与按键上报双挂, 见
         * doc/回连语音RC失效问题追踪.md)。与 HID 既有策略一致:
         * 连上后 2.5s 内未就绪的通道强制打开; RC 会话用上次有效 CONF 恢复
         * READY 并推送 STATUS。
         */
        if (!hid_kbd_is_any_cccd_enabled()) hid_kbd_force_cccd_enable(g_peer);
        if (ble_dtss_ready_channels() != (BLE_DTSS_DATA_READY | BLE_DTSS_CTRL_READY))
            ble_dtss_force_cccd_enable(g_peer);
        if (!ble_rc_svc_is_subscribed() || ble_rc_svc_needs_restore())
            ble_rc_svc_force_cccd_enable(g_peer);
        s_cccd_retry_count = 0u;
    } else s_cccd_retry_tid = sdk_timer_add(CCCD_RETRY_INTERVAL_MS,
                         s_connection_generation, cccd_retry_handle, NULL);
}

static void conn_parm_updata_handle(uint8_t event,void *arg)
{
    (void)arg;
    if (event != s_connection_generation || g_peer == NULL ||
        conn_update_timer_id == BR_TIMER_INVALID_HANDLER) return;
    conn_update_timer_id = BR_TIMER_INVALID_HANDLER;
    s_wake_restore_armed = 0u;
    s_conn_update_pending_ms = app_now_ms();
    ble_conn_params_apply(g_peer, &g_last_good_params);
}

void ble_gap_request_voice_interval(void)
{
    if (g_peer == NULL || vcr_factory_active()) return;
    if (s_conn_update_pending) {
        if ((uint32_t)(app_now_ms() - s_conn_update_pending_ms) < CONN_UPDATE_RETRY_MS) return;
        s_conn_update_pending = 0u;
    }
    /* 避免连接初期或唤醒后的延时更新在语音请求后套用历史连接参数。 */
    if (conn_update_timer_id != BR_TIMER_INVALID_HANDLER) {
        sdk_timer_del(conn_update_timer_id);
        conn_update_timer_id = BR_TIMER_INVALID_HANDLER;
    }
    s_wake_restore_armed = 0u;
    if (s_conn_interval < BLE_CONN_WORK_INTV || s_conn_interval > BLE_CONN_WORK_INTV_MAX) {
        s_conn_update_pending = 1u;
        s_conn_update_pending_ms = app_now_ms();
        pm_conn_params_set_working();
    }
}

// 连接参数更新完成回调，成功时保存参数，失败时保持之前的好参数不变
#if BLE_BONDING_PERSIST_ENABLE 
static void ble_gap_peer_bonded(gap_event_t ev, void *ctx, peer_inf_update_t *arg)
{
    /* Do not persist a factory fixture's temporary pairing. */
    if (vcr_factory_active()) return;
    /* 手机 APP 键值下载连接模式只允许连接，不保存任何配对/绑定信息。 */
    if (g_pairing_active && s_app_link_only != APP_LINK_NONE) return;
    co_printf("peer bonded! inf_sz:%d", (int)arg->inf_sz);
    if (arg->inf != NULL && arg->inf_sz > 0 && arg->inf_sz <= BLE_BONDING_MAX_DATA_SZ)
    {
        uint32_t hdr_sz = sizeof(ble_bonding_store_hdr_t);
        uint32_t total_sz = hdr_sz + arg->inf_sz;
        uint8_t buf[sizeof(ble_bonding_store_hdr_t) + BLE_BONDING_MAX_DATA_SZ] = {0};

        ble_bonding_store_hdr_t *hdr = (ble_bonding_store_hdr_t *)buf;
        hdr->magic = BLE_BONDING_STORE_MAGIC;
        hdr->version = BLE_BONDING_STORE_VER;
        hdr->reserved = 0;
        hdr->data_sz = arg->inf_sz;

        // 获取对端身份地址，回连广播白名单过滤使用
        uint8_t addr_type = ADDR_TYPE_PUBLIC;
        bd_addr_t addr = {0};
        if (smp_get_ident_addr(arg->peer, &addr_type, addr) ||
            peer_addr_get(arg->peer, &addr_type, addr)) {
            hdr->peer_addr_type = addr_type;
            memcpy(hdr->peer_addr, addr, 6);
            co_printf("peer ident addr: type=%d %02X:%02X:%02X:%02X:%02X:%02X",
                addr_type, addr[5], addr[4], addr[3], addr[2], addr[1], addr[0]);
        } else {
            co_printf("bonding address unavailable, not persisted");
            return;
        }

        memcpy(buf + hdr_sz, arg->inf, arg->inf_sz);

        uint32_t sum = 0;
        for (uint32_t i = 0; i < arg->inf_sz; i++) {
            sum += arg->inf[i];
        }
        hdr->checksum = sum;

        if (Qflash_Erase_Sector(BLE_BONDING_STORE_ADDR) != FlashOperationSuccess ||
            Qflash_Write(BLE_BONDING_STORE_ADDR, buf, total_sz) != FlashOperationSuccess) {
            co_printf("bonding flash write failed");
        } else co_printf("bonding info saved to flash");
    }
}


static void ble_gap_peer_recover_cmpl(gap_event_t ev, void *ctx, peer_recover_cmpl_t *arg)
{
    
    co_printf("peer recover result:%d", arg->result);
}
#endif

void ble_gap_connected(gap_event_t ev, void *ctx, gap_conn_cmpl_t *arg)
{
    bool app_link = false;

    if (arg == NULL || arg->result != GAP_HCI_STATUS_OK || arg->peer == NULL) {
        co_printf("[GAP  ] failed connection ignored\r\n");
        return;
    }
    /* 休眠期间保持的是已建立连接；入睡前广播竞态产生的新连接直接拒绝 */
    if (pm_state_get() == PM_STATE_SLEEP) {
        le_conn_destory(arg->peer);
        return;
    }
    /* APP 只连接等待手机期间，已绑定的 STB 会用旧 LTK 自动回连，不发起 SMP，
     * ble_peer_pair_req() 拦不住。连接建立时按“已绑定”拒绝，保持等待手机。 */
    if (g_pairing_active && s_app_link_only == APP_LINK_WAIT && peer_is_bonded(arg->peer)) {
        app_reject_note();
        ble_adv_app_wait_reject();
        le_conn_destory(arg->peer);
        return;
    }
    ++s_connection_generation;
    s_cccd_retry_count = 0u;
    s_conn_interval = 0u;
    s_att_mtu = 23U;
    s_tx_octets = 0U;
    s_conn_update_pending = 0U;
    s_wake_restore_armed = 0U;
	//app_usart_dma_enable(ENABLE);
	co_printf("conn complete, %08X, %02X", (uint32_t)arg->peer, arg->result);
	bleConnectOk = 0xa6;	// 连接成功标志，语音notify需要！！！！！！
	g_peer = arg->peer;
	/* APP 连接模式下收到非绑定手机连接：记录已连接（仍按只连接不配对处理 LED/配对请求）。 */
	if (g_pairing_active && s_app_link_only == APP_LINK_WAIT) {
		s_app_link_only = APP_LINK_CONNECTED;
		app_link = true;
		app_reject_log_end();
	}
	co_printf("Connected peer: %08X", (uint32_t)g_peer);		
	ble_adv_stop(); // 符合GY/T 407-2024 条款附录C.2
	/* APP 只连接模式不恢复旧 STB 的 RC CONF，也不强制打开 HID/语音/RC CCCD；
	 * 手机下载键值只用 UPG 服务；手机断开后原 STB 绑定与 RC 缓存仍保留。 */
	if (!app_link) {
		ble_rc_svc_on_connect(g_peer);
	} else {
		co_printf("[GAP  ] APP connect-only: skip RC restore\r\n");
	}
	// 通知电源管理状态机：连接建立，由配对/回连态切换到工作态
	pm_notify_connected();
	// 连接后延时触发参数更新，避免刚连接时立即修改导致失败
	conn_update_timer_id = sdk_timer_add(3000, s_connection_generation, conn_parm_updata_handle, NULL); // 符合GY/T 407-2024 条款5.1.2.3
	/* CCCD 自旋与参数更新定时器解耦：连上即起（每 500ms 一次，第 6 次约 2.5s 强制打开），
	 * 不再搭 3s 参数定时器的车等 3s+2.5s=5.5s。APP 手机链路不启动自旋也不强制使能。 */
	if (!app_link) {
		cccd_retry_handle(s_connection_generation, NULL);
	} else {
		co_printf("[GAP  ] APP connect-only: skip CCCD force-enable\r\n");
	}
}

void ble_gap_disconnected(gap_event_t ev, void *ctx, gap_disc_cmpl_t *arg)
{
	(void)ev;
	(void)ctx;

	/*
	 * 诊断: 记录断开时语音 chr0 是否处于已订阅状态。
	 * 回连后 STB 不重写 CCCD 的失败场景, 需要知道上次会话是否
	 * 带着活跃订阅被异常断开(距离断联), 用于关联 CCCD 残留假说。
	 */
	co_printf("[DISCONNECT] voice_was_sub=%d\r\n", ble_dtss_is_subscribed());

    ++s_connection_generation;
    s_cccd_retry_count = 0u;
    s_conn_update_pending = 0u;
    s_wake_restore_armed = 0u;
    s_conn_interval = 0u;
    if (s_cccd_retry_tid != BR_TIMER_INVALID_HANDLER) {
        (void)sdk_timer_del(s_cccd_retry_tid);
        s_cccd_retry_tid = BR_TIMER_INVALID_HANDLER;
    }
	//app_usart_dma_enable(DISABLE);
	// 断开后清理定时器
	if (conn_update_timer_id != BR_TIMER_INVALID_HANDLER) {
		sdk_timer_del(conn_update_timer_id);
		conn_update_timer_id = BR_TIMER_INVALID_HANDLER;
	}

	/*
	 * APP 连接模式：若手机已连接后断开，退出该模式，后续按已有 STB 绑定恢复回连；
	 * 若只是触发时主动断开的原 STB 连接（仍在等待手机），保持等待状态不退出。
	 */
	if (g_pairing_active && (s_app_link_only == APP_LINK_CONNECTED ||
	                         s_app_link_only == APP_LINK_CLOSING)) {
		s_app_link_only = APP_LINK_NONE;
		g_pairing_active = false;
		co_printf("[GAP  ] APP link closed, exit connect-only mode\r\n");
	}
	/*
	 * 通知电源管理状态机：连接断开。
	 * PM 根据是否有绑定记录自动决定进入回连态或配对态。
	 * 注意：此调用必须在 bleConnectOk/g_peer 清零之前执行，
	 *       因为 pm_notify_disconnected 内部需要查询 peer_bonded_count()。
	 */
	g_peer = NULL; /* Do not update connection parameters through a dead peer. */
	pm_notify_disconnected();

	//ble_adv_start_by_bonding();

	(void)voice_ctrl_post_stop();
	bleConnectOk = 0U;
	bleSendEn = 0U;
	dtss_peer = NULL;
	dtss_chr = NULL;
	ble_dtss_on_disconnect();
	g_peer = NULL;
	s_disconnect_work_pending = 1U;
	co_printf("\r\n[DISCONNECT] OK! %08X, %02X\r\n\r\n", (uint32_t)arg->peer, arg->result);
}

/* iPhone APP 退出下载页时只取消 UPG 通知订阅（send start type=0），不会主动断链；
 * 在 APP 只连接模式下把这次取消订阅视为退出请求：由任务上下文断开手机链路，
 * 走正常断连收尾恢复公共地址并按原 STB 绑定回连。 */
void ble_gap_app_connect_request_close(void)
{
	if (g_pairing_active && s_app_link_only == APP_LINK_CONNECTED) {
		s_app_link_only = APP_LINK_CLOSING;
	}
}

static void ble_gap_app_close_poll(void)
{
	if (g_pairing_active && s_app_link_only == APP_LINK_CLOSING) {
		peer_t peer = g_peer;
		s_app_link_only = APP_LINK_CONNECTED;
		if (peer != NULL) {
			co_printf("[GAP  ] APP link close: UPG unsubscribed, disconnect phone\r\n");
			le_conn_destory(peer);
		} else {
			g_pairing_active = false;
			s_app_link_only = APP_LINK_NONE;
		}
	}
}

/**
* @brief 处理 BLE 断开连接的 pending 事件
*/
void ble_gap_process_disconnect_pending(void)
{
	ble_gap_app_close_poll();
	if (s_disconnect_work_pending == 0U) {
		return;
	}
	s_disconnect_work_pending = 0U;
    {
        uint16_t wake_key = key_receive;
        task_keyscan_reset_on_ble_disconnect();
        if (pm_state_get() == PM_STATE_SLEEP) key_receive = wake_key;
    }
	hid_kbd_on_disconnect();
	rc_trans_reset();
	rc_cat1_cancel_pending();
	ble_rc_svc_on_disconnect();
	ble_bas_on_disconnect();
    if (pm_state_get() == PM_STATE_SLEEP) return;

	// 解配进行中时跳过广播重启，由 combo_key 状态机处理后续
	if (combo_key_unpair_in_progress()) {
		co_printf("Unpair in progress, skip advertising restart.\r\n");
		return;
	}

	/* OTA 会话期间禁止断连后重启广播（广播干扰 Cat.1 OTA 接收） */
	if (udp_ota_session_busy() != 0u) {
		co_printf("[GAP  ] OTA session busy, skip advertising restart.\r\n");
		return;
	}

	ble_adv_start_by_bonding();
}

static void ble_conn_read_rssi(gap_event_t ev, void *ctx, rssi_t *arg)
{
	co_printf("%s %d rssi:%d state:%02x peer:%08x\r\n",__FUNCTION__,__LINE__,arg->rssi,arg->status,arg->peer);
}

static void ble_gap_peer_conn_par_req(gap_event_t ev, void *ctx, le_peer_conn_par_req_t *arg)
{
	// USART1_Init(ENABLE);//
	// printf("_le_peer_conn_par_req, %08X\n", (uint32_t)arg->peer);
	// USART1_Init(DISABLE);
	//co_printf("_le_peer_conn_par_req, %08X\r\n", (uint32_t)arg->peer);
	// 对端请求的连接参数，先按请求值回应
	le_conn_update_t par = {
		.peer = arg->peer,
		.intv_min = arg->intv_min,
		.intv_max = arg->intv_max,
		.latency_max = arg->lantency_max,
		.timeout = arg->timeout,
		.ce_len_min = 0,
		.ce_len_max = 0,
	};
	if (!ble_conn_params_is_work_range(par.intv_min, par.intv_max, par.latency_max)) {
		// 请求超出规范范围：回退为最近一次合规参数
		//co_printf("conn param req out of range, use last good params\r\n");
		par.intv_min = g_last_good_params.intv_min;
		par.intv_max = g_last_good_params.intv_max;
		par.latency_max = g_last_good_params.latency;
		par.timeout = g_last_good_params.timeout;
	}
	le_peer_conn_par_reply(&par, NULL, NULL);
	le_conn_read_rssi(arg->peer);
	/* 对端已协商 MTU 时保留有效结果，连接参数更新无需再次交换。 */
	if (s_att_mtu == 23U) gatts_exchange_mtu(arg->peer,515);
}

static void ble_gap_encrypt_cmpl(gap_event_t ev, void *ctx, encrypt_cmpl_t *arg)
{
    co_printf("encrypt complete, peer:%08X status:%02X", (uint32_t)arg->peer, arg->status);
}

void ble_peer_pair_req(gap_event_t ev, void *ctx, pairing_req_t *arg)
{
	/* 手机 APP 键值下载连接模式：只连接不配对，拒绝对端发起的 SMP 配对/绑定。 */
	if (g_pairing_active && s_app_link_only != APP_LINK_NONE) {
		co_printf("APP connect-only, reject pairing\r\n");
		smp_pair_accept(arg->peer, false);
		return;
	}
	#if 1
	co_printf("Just Works pairing, auto accept\r\n");
	smp_pair_accept(arg->peer,true);
	#else
	co_printf("User key confirmation \n");
	smp_pair_accept(arg->peer,?);
	#endif
}

void ble_gap_mtu_exchange(gap_event_t ev, void *ctx, att_mtu_ntf_t *arg)
{
	if (arg != NULL && g_peer != NULL && arg->peer == g_peer) {
		s_att_mtu = arg->mtu;
		co_printf("[MTU] mtu_exchange_complete: %d\r\n", arg->mtu);
	}
}

uint16_t ble_gap_get_mtu(void)
{
	return s_att_mtu;
}

static void ble_gap_data_len_change(gap_event_t ev, void *ctx, data_len_change_t *arg)
{
	(void)ev;
	(void)ctx;
	if (arg != NULL && g_peer != NULL && arg->peer == g_peer) {
		s_tx_octets = arg->maxtxoctets;
	}
}

uint16_t ble_gap_get_tx_octets(void)
{
	return s_tx_octets;
}

static void ble_gap_conn_update_cmpl(gap_event_t ev, void *ctx, le_peer_conn_update_cmpl_t *arg)
{
	if (arg == NULL || g_peer == NULL || arg->peer != g_peer) return;
	/* 唤醒后的工作参数请求尚未由定时器发出；此时到达的回报只能属于休眠前请求，
	 * 不能据此认定唤醒后的链路已是快链路，也不能清掉待发出的恢复请求。 */
	if (s_wake_restore_armed) {
		co_printf("[GAP] pre-wake conn upd ignored: result=0x%02X intv=%u lat=%u\r\n",
		          (unsigned)arg->result, (unsigned)arg->conn_intv, (unsigned)arg->lantency_max);
		return;
	}
	s_conn_update_pending = 0U;
	// 连接参数更新结果处理：成功则保存为“最新合规参数”
	if (arg->result == GAP_HCI_STATUS_OK) {
		s_conn_interval = arg->conn_intv;
		/* 待机参数 18.75ms/lat100 不能记进 last_good。只有对端接受首选 10ms + latency 0
		 * 才更新 last_good；若对端回退 11.25ms 或更高 latency，本次会话仍用
		 * s_conn_interval 判定就绪，但不把回退值保存成下次 3s/唤醒恢复的首选目标，
		 * 后续仍重新请求 10ms + latency 0。 */
		if (arg->conn_intv == BLE_CONN_WORK_INTV
		    && ble_conn_params_is_work_range(arg->conn_intv, arg->conn_intv, arg->lantency_max)
		    && arg->lantency_max <= BLE_CONN_WORK_LATENCY) {
			g_last_good_params.intv_min = arg->conn_intv;
			g_last_good_params.intv_max = arg->conn_intv;
			g_last_good_params.latency = arg->lantency_max;
			g_last_good_params.timeout = arg->timeout;
			g_last_good_params.checksum = ble_conn_param_checksum(&g_last_good_params);
			ble_conn_params_save(&g_last_good_params); // 符合GY/T 407-2024 条款7.2：参数持久化
		}
	} else {
		// 更新失败：保留上一次合规参数，不做越界配置
		co_printf("conn param update failed:%02X, keep last good params", arg->result);
	}
	/* 协商结果以前完全看不到（盲点）：语音 125 帧/s 能不能发出去取决于这个间隔
	 * 和每连接事件能带几包。1 单位 = 1.25ms，timeout 1 单位 = 10ms。 */
	{
		uint32_t intv_centi_ms = (uint32_t)arg->conn_intv * 125U;
		co_printf("[GAP] conn upd result=0x%02X intv=%u(%u.%02u ms) lat=%u timeout=%u\r\n",
		          (unsigned)arg->result, (unsigned)arg->conn_intv,
		          (unsigned)(intv_centi_ms / 100U), (unsigned)(intv_centi_ms % 100U),
		          (unsigned)arg->lantency_max, (unsigned)arg->timeout);
	}
}

static gap_ev_cbk_t ble_gap_ev_cbk[] = {
    {GAP_EV_CONN_CMPL,              (gap_cbk_t *)ble_gap_connected        },//连接成功
    {GAP_EV_DISC_CMPL,              (gap_cbk_t *)ble_gap_disconnected     },// 连接断开
    {GAP_EV_LE_PEER_CONN_PAR_REQ,   (gap_cbk_t *)ble_gap_peer_conn_par_req},// 对端发来的参数
    {GAP_EV_READ_RSSI_CMPL,         (gap_cbk_t *)ble_conn_read_rssi       },
    {GAP_EV_PAIRING_REQ,            (gap_cbk_t *)ble_peer_pair_req        },// 对端发起的配对请求
    {GAP_EV_ENCRYPT_CMPL,           (gap_cbk_t *)ble_gap_encrypt_cmpl     },// 链路加密完成
    {GAP_EV_ATT_MTU_NOTIFY,         (gap_cbk_t *)ble_gap_mtu_exchange     },
    {GAP_EV_DATA_LEN_CHANGE,        (gap_cbk_t *)ble_gap_data_len_change  },
    {GAP_EV_LE_CONN_UPDATE_CMPL,    (gap_cbk_t *)ble_gap_conn_update_cmpl },// 连接参数更新完成
#if BLE_BONDING_PERSIST_ENABLE
    {GAP_EV_PEER_BONDED,            (gap_cbk_t *)ble_gap_peer_bonded      },// 绑定完成，保存配对信息
    {GAP_EV_PEER_RECOVER_CMPL,      (gap_cbk_t *)ble_gap_peer_recover_cmpl},// 绑定恢复完成
#endif
};


int ble_gap_init(void)
{
	gap_init();
#if BLE_CONN_PARAM_PERSIST_ENABLE || BLE_BONDING_PERSIST_ENABLE
	// 初始化 Flash 访问接口（仅在启用持久化时）
	Qflash_Init();
#endif
	// 先尝试从持久化读取；旧版本保存的 11.25ms 不再作为首选恢复目标
	if (!ble_conn_params_load(&g_last_good_params)
	    || g_last_good_params.intv_min != BLE_CONN_WORK_INTV
	    || g_last_good_params.intv_max != BLE_CONN_WORK_INTV) {
		ble_conn_params_set_default(&g_last_good_params); // 符合GY/T 407-2024 条款7.2：默认合规参数
		ble_conn_params_save(&g_last_good_params);
	}
	// 配对/安全配置：Just Works，无输入输出
	gap_set_io_cap(IO_CAPABILITY_NOINPUTNOOUTPUT);
	gap_set_bondable(true); // HID兼容性：开启绑定，便于机顶盒配对记忆
	gap_set_sec_level(GAP_SECURITY_MODE1_LEVEL2); // HID兼容性：要求加密但不强制MITM，符合大多数机顶盒的配对流程
	gap_set_mitm_protect(false); // HID兼容性：禁用MITM，避免PIN/确认交互
	// 订阅 GAP 事件
	gap_ev_subscribe(ble_gap_ev_cbk, sizeof(ble_gap_ev_cbk) / sizeof(gap_ev_cbk_t));

// 连接成功后，机顶盒会基于之前的绑定信息自动重连，尝试从 Flash 恢复绑定信息，如果恢复成功则自动连接到之前绑定的设备，无需重新配对
#if BLE_BONDING_PERSIST_ENABLE
    // 尝试从Flash恢复绑定信息，使机顶盒能基于之前的配对自动重连
    {
        uint32_t hdr_sz = sizeof(ble_bonding_store_hdr_t);
        uint8_t bond_buf[sizeof(ble_bonding_store_hdr_t) + BLE_BONDING_MAX_DATA_SZ] = {0};

        if (Qflash_Read(BLE_BONDING_STORE_ADDR, bond_buf, hdr_sz) != FlashOperationSuccess)
            memset(bond_buf, 0, sizeof(bond_buf));
        ble_bonding_store_hdr_t *bond_hdr = (ble_bonding_store_hdr_t *)bond_buf;

        if (bond_hdr->magic == BLE_BONDING_STORE_MAGIC
            && bond_hdr->version == BLE_BONDING_STORE_VER
            && bond_hdr->data_sz > 0
            && bond_hdr->data_sz <= BLE_BONDING_MAX_DATA_SZ) {

            // 读取完整数据
            if (Qflash_Read(BLE_BONDING_STORE_ADDR, bond_buf, hdr_sz + bond_hdr->data_sz) != FlashOperationSuccess)
                bond_hdr->magic = 0u;

            // 校验和验证
            uint32_t sum = 0;
            for (uint32_t i = 0; i < bond_hdr->data_sz; i++) {
                sum += bond_buf[hdr_sz + i];
            }
            
            // 校验和验证通过才恢复绑定信息，避免错误数据导致连接问题
            if (bond_hdr->magic == BLE_BONDING_STORE_MAGIC && sum == bond_hdr->checksum) {
                co_printf("bonding found, recovering %d bytes...", (int)bond_hdr->data_sz);
                peer_recover(bond_buf + hdr_sz, bond_hdr->data_sz, NULL, NULL);
                co_printf("bonding info recovered OK");

                // 将对端地址加入白名单，回连广播仅允许此设备接入
                if (bond_hdr->version >= 2) {
                    le_wl_clear();
                    le_wl_add((addr_type_t)bond_hdr->peer_addr_type, bond_hdr->peer_addr);
                    co_printf("wl add peer: type=%d %02X:%02X:%02X:%02X:%02X:%02X",
                        bond_hdr->peer_addr_type,
                        bond_hdr->peer_addr[5], bond_hdr->peer_addr[4],
                        bond_hdr->peer_addr[3], bond_hdr->peer_addr[2],
                        bond_hdr->peer_addr[1], bond_hdr->peer_addr[0]);
                }
            }
        }
    }
#endif
    return 0;
}

// 符合GY/T 407-2024 条款附录C.3：低时延模式流程框架预留
static void ble_low_latency_query(peer_t peer)
{
	(void)peer;
	// 1. 机顶盒查询低时延能力
	// 2. 遥控器返回支持的最小连接间隔
}

static void ble_low_latency_enter(peer_t peer)
{
	(void)peer;
	// 3. 机顶盒请求进入低时延态
	// 4. 双方同步切换连接间隔至 1ms~5ms (单位 1.25ms)
}

static void ble_low_latency_exit(peer_t peer)
{
	(void)peer;
	// 5. 机顶盒请求退出低时延态，恢复普通工作态连接参数
}

peer_t ble_gap_get_peer(void)
{
	return g_peer;
}



/* 组合键 LED2 指示（GY/T 407-2024 §7.2）：
 *   STB 正常配对（音量- K7 + 看电视/机顶盒业务 K23）：等待绑定→蓝灯持续快闪，
 *     绑定成功→慢闪两下后熄灭；已连接+已绑定时再按由 ble_gap_pairing_led_ok() 直接慢闪两下。
 *   APP 键值下载只连接模式（音量- K7 + 返回 K19）：等待手机→快闪，
 *     手机已连接（无绑定过程）→慢闪两下后熄灭。
 * 厂测上位机通过 Dongle 连接后只做 GATT 不绑定，并立即发送 F7 56 46 厂测帧；
 * 收到后进入 PAIR_LED_HELD 熄灭，避免把厂测链路当成等待连接中一直快闪。 */
#define PAIRING_LED_FAST_MS       200U   /* 配对中快闪半周期 */
#define PAIRING_LED_SLOW_MS       500U   /* 配对成功慢闪半周期 */
#define PAIRING_LED_SUCCESS_TIMES 2U     /* 成功后慢闪次数（GY/T 407-2024 §7.2） */

enum {
	PAIR_LED_IDLE = 0,      /* 未配对：熄灭 */
	PAIR_LED_FAST,          /* 配对中：持续快闪 */
	PAIR_LED_SUCCESS,       /* 配对成功：慢闪两下 */
	PAIR_LED_HELD,          /* 已识别为厂测工装：熄灭，断开或重配后退出 */
};

static uint32_t g_pairing_led_ts_ms = 0;
static bool     g_pairing_led_state = false;
static uint8_t  g_pairing_led_left  = 0U;   /* 成功后剩余半周期数 */
static uint8_t  g_pairing_led_phase = PAIR_LED_IDLE;

/* 手机 APP 键值下载连接模式入口：只建立可发现可连接广播，不清除、不覆盖已有绑定；
 * 若当前连着机顶盒则只断链（保留绑定），让单一 BLE 链路释放给手机 APP。
 * 等待期间机顶盒用旧绑定自动回连会在 ble_gap_connected() 按 peer_is_bonded() 拒绝；
 * 新对端的配对/绑定请求由 ble_peer_pair_req() 拒绝。 */
void ble_gap_app_connect_begin(void)
{
	app_reject_log_end();
	g_pairing_active = true;
	s_app_link_only = APP_LINK_WAIT;
	if (g_peer != NULL) {
		co_printf("[GAP  ] APP connect: disconnect current peer, keep bond\r\n");
		le_conn_destory(g_peer);
	}
}

bool ble_gap_app_connect_active(void)
{
	return (g_pairing_active && s_app_link_only != APP_LINK_NONE) ? true : false;
}

void ble_gap_led_indicate(void)
{
	if (!g_pairing_active && s_app_reject_count != 0u) app_reject_log_end();
	bool app_only = g_pairing_active && (s_app_link_only != APP_LINK_NONE);
	/* APP 模式没有配对/绑定过程，以“已连接”作为停止等待快闪的条件；
	 * STB 正常配对仍以绑定完成（peer_bonded_count）为准。 */
	bool paired = app_only ? (s_app_link_only == APP_LINK_CONNECTED)
	                       : (peer_bonded_count() != 0U);
	bool pairing = g_pairing_active && !paired;
	uint32_t now = app_now_ms();

	/* 失败码红灯闪烁期间蓝灯全灭：两灯同时闪，现场根本数不清红灯闪了几下。
	 * 只退回状态机、保持 phase 不变，静默期结束后配对提示会自动恢复。 */
	if (task_keyscan_upg_err_active() != 0u) {
		g_pairing_led_state = false;
		CLRLED2;
		return;
	}

	if (g_pairing_led_phase == PAIR_LED_HELD) {
		g_pairing_led_state = false;
		CLRLED2;
		if (g_peer != NULL) return;
		/* 工装断开：退出抑制，交给下面的正常配对状态机。 */
		g_pairing_led_phase = PAIR_LED_IDLE;
	}

	if (pairing) {
		/* 配对中：持续快闪 */
		g_pairing_led_phase = PAIR_LED_FAST;
		if ((now - g_pairing_led_ts_ms) >= PAIRING_LED_FAST_MS) {
			g_pairing_led_ts_ms = now;
			g_pairing_led_state = !g_pairing_led_state;
		}
		/* 每轮强制写电平：普通按键的 LED 逻辑会 CLRLED2，若不回写会打断闪烁 */
		if (g_pairing_led_state) SETLED2; else CLRLED2;
		return;
	}

	if (g_pairing_led_phase == PAIR_LED_FAST) {
		if (g_pairing_active && paired) {
			/* 快闪 → 配对成功：转入慢闪两下 */
			g_pairing_led_phase = PAIR_LED_SUCCESS;
			g_pairing_led_left  = (uint8_t)(PAIRING_LED_SUCCESS_TIMES * 2U);
			g_pairing_led_ts_ms = now;
			g_pairing_led_state = true;
			SETLED2;
		} else {
			/* 配对被取消（休眠/超时/清绑定）：直接熄灭，不给成功提示 */
			g_pairing_led_phase = PAIR_LED_IDLE;
			g_pairing_led_state = false;
			CLRLED2;
		}
		return;
	}

	if (g_pairing_led_phase == PAIR_LED_SUCCESS) {
		if (g_pairing_led_left != 0U) {
			if ((now - g_pairing_led_ts_ms) >= PAIRING_LED_SLOW_MS) {
				g_pairing_led_ts_ms = now;
				g_pairing_led_state = !g_pairing_led_state;
				g_pairing_led_left--;
				if (g_pairing_led_left == 0U) {
					g_pairing_led_state = false;
					g_pairing_led_phase = PAIR_LED_IDLE;
				}
			}
			if (g_pairing_led_state) SETLED2; else CLRLED2;
		}
		return;
	}

	/* IDLE：确保熄灭 */
	if (g_pairing_led_state) {
		g_pairing_led_state = false;
		CLRLED2;
	}
}

/* 重新开始配对/连接指示：回到 IDLE，下一次 ble_gap_led_indicate() 重新进快闪。
 * STB 配对（clear_bonding_info 会先把 g_pairing_active 置 false 再立刻置回 true）或
 * APP 连接模式（先置 APP 标志）重复触发时，两次调用之间不会插入 ble_gap_led_indicate()，
 * 状态机可能残留上一次的 phase（如 PAIR_LED_SUCCESS），必须显式复位才能重新快闪。 */
void ble_gap_pairing_led_restart(void)
{
	g_pairing_led_phase = PAIR_LED_IDLE;
	g_pairing_led_left  = 0U;
	g_pairing_led_state = false;
	g_pairing_led_ts_ms = app_now_ms();
	CLRLED2;
}

/* 已收到当前工装的 F7 56 46 厂测帧：它不是待绑定的机顶盒，停止配对快闪。
 * 不修改 g_pairing_active，保留断连后的原有广播/重配状态；重配或断开自动恢复。 */
void ble_gap_pairing_led_hold(void)
{
	g_pairing_led_phase = PAIR_LED_HELD;
	g_pairing_led_left  = 0U;
	g_pairing_led_state = false;
	CLRLED2;
}

/* 已连接+已绑定时再按 STB 配对组合键：保持原配对，蓝灯慢闪两下（2 下 × 2 个 500 ms 半周期）。
 * 复用现有 PAIR_LED_SUCCESS 状态机，不新增静态 RAM。 */
void ble_gap_pairing_led_ok(void)
{
	g_pairing_led_phase = PAIR_LED_SUCCESS;
	g_pairing_led_left  = (uint8_t)(PAIRING_LED_SUCCESS_TIMES * 2U);
	g_pairing_led_ts_ms = app_now_ms();
	g_pairing_led_state = true;
	SETLED2;
}

// 清除 Flash 中的配对与绑定信息（恢复出厂设置时调用）
// 绑定位于独立0x01069000扇区；写0使magic失效，避免解配时整扇区擦除。
void ble_gap_clear_bonding_info(void)
{
    peer_t peer;

    app_reject_log_end();
    // 清除配对广播活跃标志与 APP 只连接模式
    g_pairing_active = false;
    s_app_link_only = APP_LINK_NONE;
    ble_rc_svc_clear_conf_cache();

    // 先断开当前连接
    peer = ble_gap_get_peer();
    if (peer != NULL) {
        le_conn_destory(peer);
        co_printf("Disconnecting before clearing bonding...\r\n");
    }

#if BLE_BONDING_PERSIST_ENABLE
    {
        uint32_t invalid_magic[1] = {0x00000000};
        Qflash_Write(BLE_BONDING_STORE_ADDR, (uint8_t *)invalid_magic, sizeof(invalid_magic));
        co_printf("bonding info invalidated\r\n");

        peer_bonded_clear();
        co_printf("bonding RAM cleared, count=%d\r\n", peer_bonded_count());
    }
#endif
}
