/**
 * @file    pm_state.c
 * @brief   电源管理状态机核心实现
 * @note    此文件是 PMU 模块的核心，实现六状态机（静默/配对/回连/工作/待机/休眠）
 *          的全部状态转换逻辑。
 *
 * 时间基准：app_now_ms()（gmem.c 扩展的 32 位毫秒时基，约 49.7 天回绕）。
 * 调用周期：pm_state_process() 在 BLE 主循环中每 ~10ms 调用一次。
 *
 * 内部设计原则：
 *   1. 所有状态变量 static，外部不可直接访问
 *   2. 每个状态的 enter/exit 操作集中处理
 *   3. 空闲计时器基于"最后活动时间戳"而非递减计数
 *   4. 所有对外通知通过回调机制，不直接操控外设
 */

#include "pm_state.h"
#include "pm_config.h"
#include "pm_standby.h"  /* pm_standby_enter() / pm_standby_exit() */
#include "pm_sleep.h"    /* pm_sleep_enter()                     */
#include "gmem.h"       /* app_now_ms() */
#include "gap.h"        /* peer_bonded_count() 绑定数量查询 */
#include "rc_cat1_bridge.h"
#include "udp_ota.h"
#include "cat1_skt_udp.h"
#include "heartbeat.h"
#include "task_keyscan.h"
#include "ble_adv.h"    /* ble_adv_start_by_bonding() — 唤醒后复用栈重启广播 */
#include "ble_gap.h"    /* ble_gap_get_peer() — 休眠保持连接唤醒判据 */
#include "upg_session.h" /* upg_session_busy() — 键值下载会话期间禁止休眠 */
#include "ble_upg_svc.h" /* ble_upg_is_subscribed() — APP 停在下载页期间禁止待机/休眠 */

extern volatile uint8_t g_audio_pcm_enabled;
extern void sdk_timer_pause(void);   /* main.c: 删 8ms 定时器让 WFI 深睡 */
extern void sdk_timer_resume(void);  /* main.c: 恢复 8ms 定时器 (FreeRTOS tick) */
extern volatile bool g_pairing_active; /* ble_gap.c: 组合键配对广播标志 */

/*===========================================================================
 * 一、内部静态变量
 *===========================================================================*/

/** @brief 当前电源状态，初始为静默态（后续由 pm_state_init 根据绑定修正） */
static pm_state_t   g_pm_state              = PM_STATE_SILENT;
/** @brief 本次阻塞是否已打过一条 reject 日志，放行/解除时清零 */
static uint8_t      s_block_logged;
/** @brief 软阻止（CAT1 待发）等待窗口起点，0=未开始 */
static uint32_t     s_cat1_wait_start_ms;
/** @brief 本次数据积压是否已放行过一次低功耗 */
static uint8_t      s_cat1_wait_granted;

/** @brief 最后一次业务活动发生的时间戳（app_now_ms 值） */
static uint32_t     g_pm_last_activity_ms   = 0U;

/** @brief 回连广播开始时间戳，用于超时判断 */
static uint32_t     g_pm_reconnect_start_ms = 0U;

/** @brief 进入配对态的时间戳，用于配对超时判断 */
static uint32_t     g_pm_pairing_start_ms   = 0U;

/** @brief 进入静默态的时间戳，用于静默超时判断 */
static uint32_t     g_pm_silent_start_ms    = 0U;

/** @brief 进入休眠态前记录唤醒原因：0=未定义, 1=按键, 2=RTC */
static uint8_t      g_pm_wake_reason        = 0U;

/*===========================================================================
 * 二、内部辅助函数声明
 *===========================================================================*/

/**
 * @brief  检查当前是否存在绑定记录
 * @return true = 有绑定记录（应回连），false = 无绑定（应配对）
 * @note   封装 peer_bonded_count()，便于后续替换或 mock 测试
 */
static bool pm_has_bonding(void)
{
    return (peer_bonded_count() > 0);
}

/**
 * @brief  刷新活动时间戳为当前时刻
 * @note   每次有用户交互（按键/语音/CAT1/对端数据）时调用，
 *         推迟进入待机态/休眠态的时间
 */
static void pm_refresh_activity(void)
{
    g_pm_last_activity_ms = app_now_ms();
}

/**
 * @brief  计算自上次活动以来的空闲时长（毫秒）
 * @return 空闲毫秒数
 */
static uint32_t pm_idle_duration_ms(void)
{
    /* Unsigned subtraction remains correct across the 32-bit ms wrap. */
    return app_now_ms() - g_pm_last_activity_ms;
}

/*===========================================================================
 * 三、各状态进入/退出操作（内部函数）
 *
 *  备注：以下函数当前为框架实现，具体外设控制逻辑
 *        将在第4步（pm_standby.c）和第6步（pm_sleep.c）中完善。
 *===========================================================================*/

/**
 * @brief  进入工作态的操作
 * @note   从待机态切回时：恢复工作态连接参数、恢复外设
 *         从配对/回连首次进入时：由 GAP 层处理，此处仅记录日志
 */
static void pm_enter_working(void)
{
    PM_LOG("Enter WORKING state");

    /* 工作态连接参数由 pm_standby_exit() 清缓存并延时重新协商 */

    /* 刷新活动时间戳，确保不会立即又进入待机态 */
    pm_refresh_activity();
}

/**
 * @brief  进入待机态的操作
 * @note   请求低功耗连接参数并关闭非必要外设。
 */
static void pm_enter_standby(void)
{
    PM_LOG("Enter STANDBY state - power saving");

    pm_standby_enter();
}

/**
 * @brief  退出待机态的操作
 * @note   恢复工作态连接参数，重新开启外设
 */
static void pm_exit_standby(void)
{
    PM_LOG("Exit STANDBY - restore working params");

    pm_standby_exit();
}


/**
 * @brief  进入休眠态的操作
 * @note   保持 BLE 连接（已连接时）、停止广播、关外设、br_sleep 深睡
 */
static void pm_enter_sleep(pm_state_t prev_state)
{
    uint8_t wake_reason;

    PM_LOG("Enter SLEEP state - prep sleep mode");

    /* 配对/APP 连接会话随休眠结束: 清除组合键标志, 否则唤醒后广播重启
     * 会误发配对/可发现广播 (实测: 配对态进休眠, 唤醒后直接回到配对广播) */
    g_pairing_active = false;

    /* 仅在尚未应用待机参数时请求 50ms/lat100。从 STANDBY 进入时参数已是待机值，
     * 临睡前重复请求同参数在实机上收不到 [GAP] conn upd 回报，并会让唤醒后的
     * 工作参数请求也不再产生回报，必须在源头去掉。 */
    if (prev_state != PM_STATE_STANDBY && ble_gap_get_peer() != NULL) {
        pm_conn_params_set_standby();
    }

    /*
     * pm_sleep_enter() handles all sleep-mode hardware operations:
     *   1. Keep BLE link if connected (standby params applied above when needed)
     *   2. Stop BLE advertising
     *   3. Shutdown non-essential peripherals (LED, CAT1 UART, etc.)
     *   4. Deep sleep via br_sleep() loop until key press or heartbeat due
     *
     * On wakeup, this function returns the wake reason.
     */
    wake_reason = pm_sleep_enter();

    /*
     * 休眠唤醒后：CAT1 UART/模组状态已在 sleep 流程中关闭，需重新初始化；
     * rc_cat1_init() 会保留睡眠期间 BLE 收到的 RC-TRANS/人工检查 pending，
     * 主循环检测到待发数据后再给 CAT1 上电。
     * pm_wakeup_entry() 优先判断连接是否仍在：仍连接→WORKING；
     * 睡眠期间断链→按绑定切 RECONNECTING/SILENT 并刷新 PM 计时。
     * bleAdvStat 保持 0xa6 (见 pm_sleep.c): 复用现有 BLE 栈,
     * 不重建栈 (重建=二次 malloc → HardFault)。
     */
    rc_cat1_init();
    pm_wakeup_entry();
    /* 恢复 8ms sdk 定时器 (FreeRTOS tick): 休眠入口已暂停, 否则唤醒后
     * tick 一直冻结 (vTaskDelay 等会挂死) */
    sdk_timer_resume();
    if (pm_state_get() == PM_STATE_WORKING) {
        /* 复用现有链路: 不能在此唤醒调用栈里直接发 L2CAP 更新（实机无回报），
         * 改由主循环上下文的 50ms sdk 定时器延时请求工作态 10~11.25ms/lat40。 */
        ble_gap_schedule_working_restore();
    } else {
        /*
         * 模式B(复用栈): 不再重建 GATT 服务表。重建依赖 gatts_svc_delete
         * 释放内存, 实测该 SDK 不释放 → malloc fail → HardFault → 冷启动,
         * 心跳计时与唤醒按键业务被复位打断 (见 doc/休眠唤醒模式回退说明.md)。
         * STB 带旧缓存跳过订阅的问题由回连自旋强开 + RC 会话恢复补偿
         * (见 doc/回连语音RC失效问题追踪.md), 根因已提 STB 侧问题单。
         */
        ble_adv_start_by_bonding();
    }

    (void)wake_reason;
}

/**
 * @brief  进入静默态的操作
 * @note   上电/唤醒后无绑定时进入。CPU 运行但不发任何 BLE 广播，
 *         等待用户按 音量- K7 + 机顶盒业务 K23 组合键触发配对或超时进入休眠。
 *         计时器从进入此刻开始，与后续配对态的计时器独立。
 */
static void pm_enter_silent(void)
{
    PM_LOG("Enter SILENT state - waiting for combo key");
    g_pm_silent_start_ms = app_now_ms();
    pm_refresh_activity();
}

/**
 * @brief  进入配对态的操作
 * @note   启动可发现可连接广播（类型1）
 */
static void pm_enter_pairing(void)
{
    PM_LOG("Enter PAIRING state");
    g_pm_pairing_start_ms = app_now_ms();
    pm_refresh_activity();

    /* 广播启动由 ble_adv_start_pairing() 完成，
       在 pm_state_transition() 调用后由上层触发 */
}

/**
 * @brief  进入回连态的操作
 * @note   启动不可发现可连接广播（类型2），开始重试计时
 */
static void pm_enter_reconnecting(void)
{
    PM_LOG("Enter RECONNECTING state");
    g_pm_reconnect_start_ms = app_now_ms();
    pm_refresh_activity();

    /* 广播启动由 ble_adv_start_reconnect() 完成，
       在 pm_state_transition() 调用后由上层触发 */
}

/*===========================================================================
 * 四、公共 API 实现
 *===========================================================================*/

/**
 * @brief  电源状态机初始化
 */
void pm_state_init(void)
{
    extern volatile bool g_pairing_active;

    /* 根据绑定状态决定初始状态 */
    if (pm_has_bonding()) {
        g_pm_state = PM_STATE_RECONNECTING;
        PM_LOG("PM init: bonded, start=RECONNECTING");
    } else {
        /* 无绑定: 上电后进静默态, 等 音量- K7 + 机顶盒业务 K23 组合键触发配对 */
        g_pm_state = PM_STATE_SILENT;
        g_pm_silent_start_ms = app_now_ms();
        PM_LOG("PM init: no bond, start=SILENT");
    }

    /* 初始化活动时间戳为当前时刻，避免立即触发超时 */
    pm_refresh_activity();
}

/**
 * @brief  BLE 栈初始化完成后的状态同步
 * @note   pm_state_init() 调用时 BLE 栈尚未启动，peer_bonded_count() 返回 0，
 *         导致初始状态始终为 SILENT。本函数在 myBleStartAdv() 之后调用，
 *         此时绑定数据已从 Flash 恢复到 RAM，可正确判断。
 *         仅当"PM认为是SILENT或PAIRING但实际有绑定"时才修正为 RECONNECTING。
 */
void pm_state_sync_after_ble_init(void)
{
    /*
     * pm_state_init() 先于 BLE 栈初始化，此时 peer_bonded_count() 必为 0，
     * 因此初始状态固定为 SILENT。BLE 栈就绪后，绑定已从 Flash 恢复，
     * 若实际有绑定，需通过正规状态转换切换到 RECONNECTING，
     * 确保 pm_enter_reconnecting() 被调用（初始化回连计时器+刷新活动时间戳）。
     */
    if ((g_pm_state == PM_STATE_SILENT || g_pm_state == PM_STATE_PAIRING)
        && pm_has_bonding()) {
        pm_state_transition(PM_STATE_RECONNECTING);
        PM_LOG("PM sync after BLE init: corrected to RECONNECTING");
    }
}

/**
 * @brief  获取当前电源状态
 */
pm_state_t pm_state_get(void)
{
    return g_pm_state;
}

/**
 * @brief  状态转换
 * @param  new_state  目标状态
 * @note   此函数会先执行旧状态的退出操作，再执行新状态的进入操作。
 *         如果新旧状态相同则直接返回（幂等）。
 */
/**
 * @brief  拒绝进入低功耗时，指出真正卡住的那个条件
 * @note   守卫条件有 6 个，原来日志统一写"OTA/UPG/IR busy"，现场无法判断到底是谁，
 *         无网时被误判成 OTA 会话导致排查方向错误。
 */
static const char *pm_block_reason(void)
{
    if (udp_ota_session_busy() != 0u) {
        return "OTA session";
    }
    if (upg_session_busy()) {
        return "UPG session";
    }
    if (ble_upg_is_subscribed()) {
        return "UPG page";
    }
    if (task_keyscan_ir_busy()) {
        return "IR timing";
    }
    if (g_audio_pcm_enabled) {
        return "voice PCM";
    }
    if (rc_cat1_has_work()) {
        return "CAT1 pending work";
    }
    if (heartbeat_needs_cat1_poll()) {
        return "heartbeat";
    }
    return "unknown";
}

/** @brief 硬阻止：正在干活，打断会出错，必须无条件拒绝低功耗 */
static bool pm_hard_blocked(void)
{
    return (udp_ota_session_busy() != 0u) || upg_session_busy()
        || ble_upg_is_subscribed()
        || task_keyscan_ir_busy() || (g_audio_pcm_enabled != 0);
}

/** @brief 软阻止：有数据想上报，可以等一会儿，但不能无限等 */
static bool pm_soft_blocked(void)
{
    return rc_cat1_has_work() || heartbeat_needs_cat1_poll();
}

/**
 * @brief  低功耗守卫
 * @return true 允许进入待机/休眠
 * @note   软阻止有 PM_CAT1_WAIT_BEFORE_SLEEP_MS 上限：4G 无网导致队列永远清不空时，
 *         等满窗口就放行，数据留在队列里下次再发，避免电池被活活耗光。
 */
static bool pm_allow_low_power(void)
{
    uint32_t now;

    if (pm_hard_blocked()) {
        return false;
    }
    if (!pm_soft_blocked()) {
        s_cat1_wait_start_ms = 0u;
        s_cat1_wait_granted = 0u;
        s_block_logged = 0u;          /* 阻塞解除，下次阻塞重新允许打一条 */
        return true;
    }
    if (s_cat1_wait_granted != 0u) {
        s_block_logged = 0u;
        return true;              /* 本次数据积压已放行过一次 */
    }
    now = app_now_ms();
    if (now == 0u) {
        now = 1u;                 /* 0 保留给"未开始计时" */
    }
    if (s_cat1_wait_start_ms == 0u) {
        s_cat1_wait_start_ms = now;
        return false;
    }
    if ((uint32_t)(now - s_cat1_wait_start_ms) >= PM_CAT1_WAIT_BEFORE_SLEEP_MS) {
        s_cat1_wait_granted = 1u; /* 记一次放行，避免下一轮重新计 60 秒 */
        s_block_logged = 0u;
        PM_LOG("CAT1 pending, waited %u ms, allow low power",
               (unsigned)PM_CAT1_WAIT_BEFORE_SLEEP_MS);
        return true;
    }
    return false;
}

void pm_state_transition(pm_state_t new_state)
{
    pm_state_t old_state = g_pm_state;

    /* OTA/键值下载/红外/语音期间禁止进入待机/休眠（combo/工厂复位等可能绕过 process 直接 transition） */
    if ((new_state == PM_STATE_STANDBY || new_state == PM_STATE_SLEEP)
        && !pm_allow_low_power()) {
        /* 每次阻塞只打一条：pm_state_process 每 ~10ms 重试一次，5 秒去抖仍会在
         * 60 秒等待窗口内刷出 12 条同样的日志。改为首次打一条，放行/解除时
         * 由 pm_allow_low_power() 复位标志（见 s_block_logged）。 */
        if (s_block_logged == 0u) {
            s_block_logged = 1u;
            PM_LOG("reject %s: %s", pm_state_name(new_state), pm_block_reason());
        }
        return;
    }

    /* 幂等保护：相同状态不重复转换 */
    if (old_state == new_state) {
        return;
    }

    PM_LOG("State transition: %s -> %s",
           pm_state_name(old_state),
           pm_state_name(new_state));

    /* ----- 退出旧状态 ----- */
    switch (old_state) {
        case PM_STATE_STANDBY:
            if (new_state == PM_STATE_SLEEP) {
                pm_standby_exit_for_sleep();
                sdk_timer_pause();
            } else {
                pm_standby_exit();
            }
            break;
        /* 其他状态当前无需特殊退出操作 */
        default:
            break;
    }

    /* ----- 更新状态 ----- */
    g_pm_state = new_state;

    /* ----- 进入新状态 ----- */
    switch (new_state) {
        case PM_STATE_SILENT:
            pm_enter_silent();
            break;
        case PM_STATE_PAIRING:
            pm_enter_pairing();
            break;
        case PM_STATE_RECONNECTING:
            pm_enter_reconnecting();
            break;
        case PM_STATE_WORKING:
            pm_enter_working();
            break;
        case PM_STATE_STANDBY:
            pm_enter_standby();
            break;
        case PM_STATE_SLEEP:
            pm_enter_sleep(old_state);
            break;
        default:
            /* 非法状态，回退 */
            PM_LOG("ERROR: invalid state %d, fallback SILENT", (int)new_state);
            g_pm_state = PM_STATE_SILENT;
            break;
    }
}

/**
 * @brief  通知 PM 状态机有业务活动发生
 */
void pm_activity_notify(pm_activity_t activity)
{
    /* 首先刷新活动时间戳（无论当前状态，推迟进入待机/休眠） */
    pm_refresh_activity();
    if(g_pm_state==PM_STATE_SILENT && activity==PM_ACTIVITY_KEY)
        g_pm_silent_start_ms=app_now_ms();

    /* 如果在待机态，立即切回工作态 */
    if (g_pm_state == PM_STATE_STANDBY) {
        PM_LOG("Activity(%d) in STANDBY, switch WORKING", (int)activity);
        pm_state_transition(PM_STATE_WORKING);
    }

    /* 休眠态下 CPU 停止，此函数不可达 */
    /* 其他状态下仅刷新时间戳即可 */
}

/**
 * @brief  通知 PM 状态机：BLE 连接已建立
 */
void pm_notify_connected(void)
{
    PM_LOG("Connected notify, curr=%s", pm_state_name(g_pm_state));

    switch (g_pm_state) {
        case PM_STATE_PAIRING:
        case PM_STATE_RECONNECTING:
            /* 配对/回连态连接成功 → 进入工作态 */
            pm_state_transition(PM_STATE_WORKING);
            break;

        case PM_STATE_WORKING:
        case PM_STATE_STANDBY:
            /* 已连接状态，不应再收到连接通知（可能是重连或异常） */
            PM_LOG("WARN: connect notify while connected, ignore");
            break;

        case PM_STATE_SLEEP:
            /* 休眠态 CPU 停止，此函数不可达 */
            break;

        default:
            break;
    }
}

/**
 * @brief  通知 PM 状态机：BLE 连接已断开
 */
void pm_notify_disconnected(void)
{
    PM_LOG("Disconnect notify, curr=%s", pm_state_name(g_pm_state));

    /* 休眠期间链路异常断开(STB 断电/超时): 保持深睡循环,
     * 唤醒后由 pm_wakeup_entry 按无连接 + 绑定状态走回连/静默 */
    if (g_pm_state == PM_STATE_SLEEP) {
        PM_LOG("Disconnect during SLEEP, ignore (wakeup decides)");
        return;
    }

    /* APP 键值下载连接模式等待手机期间：触发时主动断开的原 STB 连接不能把状态
     * 切到回连（否则会重发回连广播）；保持配对/可发现广播态继续等待手机连接。 */
    if (ble_gap_app_connect_active()) {
        pm_state_transition(PM_STATE_PAIRING);
        return;
    }

    /* 根据是否有绑定记录决定去向 */
    if (pm_has_bonding()) {
        /* 有绑定 → 回到回连态，尝试重连 */
        pm_state_transition(PM_STATE_RECONNECTING);
    } else {
        /* 无绑定 → 回到配对态，等待新配对 */
        pm_state_transition(PM_STATE_PAIRING);
    }
}

/**
 * @brief  每主循环周期调用，检查超时条件
 */
void pm_state_process(void)
{
    uint32_t idle_ms;

    /* OTA/键值下载会话（含 APP 停在下载页的订阅期）跳过 PM 超时检查，仅刷新活动时间，
     * 避免 session/订阅结束后立即误休眠（订阅期见 ble_upg_is_subscribed，5 分钟保鲜兜底） */
    if (udp_ota_session_busy() != 0u || upg_session_busy() || ble_upg_is_subscribed()) {
        pm_refresh_activity();
        return;
    }

    if (task_keyscan_ir_busy() || g_audio_pcm_enabled) {
        pm_refresh_activity();
        g_pm_reconnect_start_ms = app_now_ms();
        g_pm_pairing_start_ms = app_now_ms();
        g_pm_silent_start_ms = app_now_ms();
        return;
    }
    switch (g_pm_state) {
        case PM_STATE_SILENT:
            /* 检查静默态 → 休眠态超时 */
            {
                uint32_t now_ms = app_now_ms();
                if ((now_ms - g_pm_silent_start_ms) >= PM_SILENT_TO_SLEEP_MS) {
                    pm_state_transition(PM_STATE_SLEEP);
                }
            }
            break;

        case PM_STATE_WORKING:
            /* 检查工作态 → 待机态超时；每轮都会重试，成功/拒绝统一由 transition 打印 */
            idle_ms = pm_idle_duration_ms();
            if (idle_ms >= PM_WORK_TO_STANDBY_MS) {
                pm_state_transition(PM_STATE_STANDBY);
            }
            break;

        case PM_STATE_STANDBY:
            /* 检查待机态 → 休眠态超时 */
            idle_ms = pm_idle_duration_ms();
            if (idle_ms >= PM_STANDBY_TO_SLEEP_MS) {
                pm_state_transition(PM_STATE_SLEEP);
            }
            break;

        case PM_STATE_RECONNECTING:
            /* 检查回连态 → 休眠态超时 */
            {
                uint32_t now_ms = app_now_ms();
                if ((now_ms - g_pm_reconnect_start_ms) >= PM_RECONNECT_TIMEOUT_MS) {
                    pm_state_transition(PM_STATE_SLEEP);
                }
            }
            break;

        case PM_STATE_PAIRING:
            /* 配对态超时：30s 无人连接则休眠 */
            {
                uint32_t now_ms = app_now_ms();
                if ((now_ms - g_pm_pairing_start_ms) >= PM_PAIRING_TIMEOUT_MS) {
                    pm_state_transition(PM_STATE_SLEEP);
                }
            }
            break;

        case PM_STATE_SLEEP:
            /* 休眠态 CPU 停止，process 不可达 */
            break;

        default:
            break;
    }
}

/**
 * @brief  休眠唤醒入口
 */
void pm_wakeup_entry(void)
{
    PM_LOG("========== SLEEP WAKEUP ==========");

    /* 判断唤醒原因：
     *   - KEYSCAN EXTI：按键唤醒
     *   - RTC 定时器：定时唤醒
     * 第6步将实现具体唤醒源判断逻辑
     */

    /* 休眠期间保持的连接仍在 → 直接回工作态 (无需广播回连) */
    if (ble_gap_get_peer() != NULL) {
        PM_LOG("Wakeup: connection alive -> WORKING");
        pm_state_transition(PM_STATE_WORKING);
    } else if (pm_has_bonding()) {
        PM_LOG("Wakeup: bonded -> RECONNECTING");
        pm_state_transition(PM_STATE_RECONNECTING);
    } else {
        PM_LOG("Wakeup: no bond -> SILENT");
        pm_state_transition(PM_STATE_SILENT);
    }
}

/**
 * @brief  检查当前是否处于可通信状态（已连接）
 */
bool pm_is_connected(void)
{
    return (g_pm_state == PM_STATE_WORKING ||
            g_pm_state == PM_STATE_STANDBY);
}

/**
 * @brief  获取状态名称字符串（调试用）
 */
const char* pm_state_name(pm_state_t state)
{
    switch (state) {
        case PM_STATE_SILENT:       return "SILENT";
        case PM_STATE_PAIRING:      return "PAIRING";
        case PM_STATE_RECONNECTING: return "RECONNECTING";
        case PM_STATE_WORKING:      return "WORKING";
        case PM_STATE_STANDBY:      return "STANDBY";
        case PM_STATE_SLEEP:        return "SLEEP";
        default:                    return "UNKNOWN";
    }
}

/**
 * @brief  获取当前空闲时长（调试用）
 */
uint32_t pm_get_idle_ms(void)
{
    return pm_idle_duration_ms();
}
