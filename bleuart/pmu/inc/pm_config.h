/**
 * @file    pm_config.h
 * @brief   电源管理（PMU）可配置参数
 * @note    本文件定义电源管理超时和低功耗切换时的 BLE 请求值，
 *           调试阶段可快速调整而不影响逻辑代码。
 *           最终定版后可将这些值固化。
 */

#ifndef _PM_CONFIG_H_
#define _PM_CONFIG_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*===========================================================================
 * 一、超时参数（单位：毫秒）
 *===========================================================================*/

/*===========================================================================
 * 休眠相关超时总开关
 *   1U = 联调值：放宽到小时级，长时间联调不被休眠打断（功耗不达标）
 *   0U = 设计值：量产必须用这个
 *
 * 改这一个宏即可同时切换下面三个超时，不需要再逐个改。
 * （原名 PM_DEBUG_LONG_IDLE，只控制第一个；现改名为 PM_TIMING_DEBUG 并统一管三个）
 *===========================================================================*/
#define PM_TIMING_DEBUG                 0U

#if PM_TIMING_DEBUG
#  define PM_WORK_TO_STANDBY_MS       3600000U   /* 1 小时         （设计值 30 秒） */
#  define PM_STANDBY_TO_SLEEP_MS      9000000U   /* 总空闲 2.5 小时（设计值 90 秒） */
#  define PM_SILENT_TO_SLEEP_MS        300000U   /* 5 分钟         （设计值 60 秒） */
#else
#  define PM_WORK_TO_STANDBY_MS         30000U   /* 30 秒：工作态 → 待机态 */
#  define PM_STANDBY_TO_SLEEP_MS        90000U   /* 总空闲 90 秒：活动 → 休眠（跨工作态与待机态） */
#  define PM_SILENT_TO_SLEEP_MS         60000U   /* 60 秒：静默态 → 休眠 */
#endif

/* 编译期校验：总空闲休眠必须晚于进入待机，否则待在待机态的时长为负 */
typedef char pm_timing_order_check[
    (PM_STANDBY_TO_SLEEP_MS > PM_WORK_TO_STANDBY_MS) ? 1 : -1];

/**
 * @brief  回连态 → 休眠态：持续广播无连接超时（60 秒）
 * @note   回连广播期间若无 STB 连接，超时后进入休眠节省功耗
 *         范围建议：30000 ~ 60000 ms
 */
#define PM_RECONNECT_TIMEOUT_MS      60000U   /* 60 秒 */

/**
 * @brief  配对态 → 休眠态：广播无连接超时（30 秒）
 * @note   从 音量- K7 + 机顶盒业务 K23 组合键触发配对广播时开始计时，
 *         与静默态超时独立，确保配对窗口完整。
 */
#define PM_PAIRING_TIMEOUT_MS         30000U   /* 30 秒 */

/**
 * @brief  「业务待发」允许推迟低功耗的最长时间（默认 60 秒）
 * @note   进入待机/休眠前会检查 OTA/键值下载（含 APP 停在下载页的订阅期，
 *         见 ble_upg_is_subscribed）/红外/语音（硬阻止，无条件不睡）
 *         与 CAT1 待发数据/心跳待发（软阻止）。软阻止若无上限，4G 无网时
 *         上报队列永远清不空 → 遥控器永远不休眠，电池持续耗电。
 *         这里给软阻止一个 60 秒窗口：等不到就允许休眠，数据留在队列里，
 *         下次唤醒或下次联网再发。取值建议 30000 ~ 120000。
 */
#define PM_CAT1_WAIT_BEFORE_SLEEP_MS  60000U

/*===========================================================================
 * 二、待机态 BLE 连接参数
 *===========================================================================*/

/**
 * @brief  待机态连接间隔（单位：1.25ms）
 * @note   18.75ms = 0x000F * 1.25ms，仍在 GY/T 407-2024 §5.1.2.3 的 5ms~50ms 内。
 *         STANDBY 和保持连接的 SLEEP 共用；保留语音可用间隔（≤23.75ms），
 *         唤醒首按 K16 可直接开录。15ms 上板实测首句仍丢54帧且功耗更高，已回退18.75ms。
 */
#define PM_STANDBY_CONN_INTV_MIN     0x000FU  /* 18.75ms */
#define PM_STANDBY_CONN_INTV_MAX     0x000FU  /* 18.75ms */

/**
 * @brief  待机态从机延迟（单位：连接事件个数）
 * @note   100 个事件 × 18.75ms ≈ 1.89 秒空闲才需监听一次；有语音/按键数据时主动参加。
 *         监管超时: (1+100)×18.75ms×2 ≈ 3.79s → timeout 需 >379
 */
#define PM_STANDBY_CONN_LATENCY         100U

/**
 * @brief  待机态监管超时（单位：10ms）
 * @note   1200 × 10ms = 12s > (1+100)×18.75ms×2 ≈ 3.79s
 */
#define PM_STANDBY_CONN_TIMEOUT        1200U

/*===========================================================================
 * 三、工作态 BLE 连接参数（从待机态切回时使用）
 *===========================================================================*/

/**
 * @brief  工作态连接间隔（单位：1.25ms）
 * @note   固定请求 10ms，给 3 帧/包的语音通知留吞吐余量；实际结果由 GAP 回报，
 *         对端若回退 11.25ms 仍允许本次语音，但后续恢复继续优先请求 10ms。
 */
#define PM_WORK_CONN_INTV_MIN        0x0008U  /* 10ms */
#define PM_WORK_CONN_INTV_MAX        0x0008U  /* 10ms */

/**
 * @brief  工作态从机延迟
 * @note   2026-12-24 A/B：工作态设为 0，取消从机跳过连接事件，验证唤醒后长句
 *         吞吐余量；待机/休眠仍保持 PM_STANDBY_CONN_LATENCY=100，不受影响。
 */
#define PM_WORK_CONN_LATENCY            0U

/**
 * @brief  工作态连接超时（单位：10ms）
 */
#define PM_WORK_CONN_TIMEOUT           800U

/*===========================================================================
 * 四、调试开关
 *===========================================================================*/

/**
 * @brief  PMU 调试日志开关
 * @note   1 = 使能状态转换日志，便于开发和调试
 *         0 = 关闭日志，量产时使用
 */
#define PM_DEBUG_LOG_ENABLE             1U   /* 默认关闭，调试时改为 1U */

#if PM_DEBUG_LOG_ENABLE
    /* 注意：开启后会 #include "co_printf.h"，可能与部分文件的编译环境冲突。
       调试完后请恢复为 0U，避免量产固件中引入不必要的依赖。 */
    #include "co_printf.h"
    #define PM_LOG(fmt, ...)   co_printf("[PM] " fmt "\r\n", ##__VA_ARGS__)
#else
    #define PM_LOG(fmt, ...)   ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* _PM_CONFIG_H_ */
