#include "ir_wave_store.h"
#include "ir_key_policy.h"
#include "log_level.h"      /* LOG_ON — 串口日志分级 */
#include <stdbool.h>
#include <stdint.h>
#include "task_keyscan.h"
#include "co_printf.h"
#include "app_voice_ctrl.h"
#include "app_keyscan.h"
#include "ble_hid_kbd.h"
#include "ble_gap.h"
#include "gmem.h"
#include "rc_key_input.h"
#include "rc_cat1_bridge.h"
#include "pm_state.h"       /* 电源管理 — 按键活动通知 */
#include "combo_key.h"      /* 组合键管理器（配对/解配）     */
#include "udp_ota.h"
#include "ble_adv.h"        /* ble_adv_start_wakeup          */
#include "cs_core.h"
#include "userhard.h"
#include "cat1_skt_udp.h"   /* cat1_modem_is_busy：HID/AT 错峰 */
#include "ir_key_map.h"     /* ir_send_key — BLE 未连接时发红外  */
#include "ir_dl.h"          /* ir_dl_file_available — 判断本次下载的是哪一方键值 */
#include "ble_key_file.h"   /* ble_key_file_available — blestb 是否已下载 */
#include "irc.h"            /* irc_send_repeat — 长按重复码       */
#include "ir_learn.h"       /* 红外学习模式（长按电源键触发）     */
#include "upg_session.h"    /* upg_session_busy — 键值下载会话中禁改存储 */
#include "upg_store.h"      /* upg_store_erase_all — 恢复出厂清键值覆盖层 */
#include "flash_layout.h"   /* CTRL_TARGET_* — APP 下发的控制目标 */
#include "bat_adc.h"        /* bat_is_low — 低电告警判定 */

/* APP 只连接模式的对端是手机，不是机顶盒：按键/语音/低电不能走 HID，也不按 BLE 已连路由。 */
static bool stb_ble_link_active(void)
{
    return ble_gap_get_peer() != NULL && !ble_gap_app_connect_active();
}

/* ====== 键值下载失败码闪灯 ======
 * 客户现场接不到调试串口，下载失败后只能用灯告诉操作者失败原因。
 * 红灯（LED1）闪 N 下（N = UPG_ERR_* 的值），码表见 upg_proto.h。
 * 用红灯而不是蓝灯：蓝灯已被配对指示占用，两者会抢同一个灯、报码数不清。
 * 会话还在进行时先挂起，等 upg_session_end() 之后才开始闪，
 * 新一轮写入开始（task_keyscan_show_upg_error(0)）会取消。 */
#define UPG_ERR_BLINK_HALF_MS   250U
/* 闪完后静默一段再让普通按键灯接管，否则灯一直在闪，操作者数不清 */
#define UPG_ERR_LED_HOLD_MS    1500U

static uint8_t  s_upg_err_pending;     /* 待闪的错误码；0=无 */
static uint8_t  s_upg_err_left;        /* 剩余半周期数，0=未在闪 */
static uint32_t s_upg_err_ms;
static uint32_t s_upg_err_done_ms;     /* 闪完的时刻；0=没有待静默的报码 */

/** @brief 直接写 LED1；只给闪灯状态机内部用，绕开下面的独占判断 */
static void red_led_raw(bool on)
{
    if (on) SETLED1; else CLRLED1;
}

/* OTA owns LED1 red for the whole session, including pause/retry.
 * Preserve key handling; only suppress this module's ordinary LED writes.
 * 键值下载失败码闪灯同样独占 LED1（含静默期），否则按键确认灯会把报码打乱。 */
static void task_keyscan_red_led(bool on)
{
    if (udp_ota_session_busy() != 0U) return;
    if (task_keyscan_upg_err_active() != 0u) return;
    red_led_raw(on);
}

/* OTA 升级指示已改用蓝灯慢闪，整个会话独占 LED2；
 * 本模块的按键确认、低电告警、MENU 检查都必须让路，否则会把慢闪打乱。
 * 失败码红灯闪烁期间（含静默期）蓝灯必须全灭，否则两灯一起闪，现场数不清次数。 */
static void task_keyscan_blue_led(bool on)
{
    if (udp_ota_session_busy() != 0U) return;
    if (task_keyscan_upg_err_active() != 0u) {
        CLRLED2;                 /* 不论 on/off 都强制灭，避免残留亮态 */
        return;
    }
    if (on) SETLED2; else CLRLED2;
}

/**
 * @brief  由 upg_proto 调用：记录/取消失败码
 * @param  code  UPG_ERR_*；0 表示取消（新一轮下载开始或正常完成）
 */
void task_keyscan_show_upg_error(uint8_t code)
{
    if (code == 0u) {
        s_upg_err_pending = 0u;
        s_upg_err_left = 0u;
        s_upg_err_done_ms = 0u;
        red_led_raw(false);   /* 取消时立刻熄灯，别把上一轮的亮态留着 */
        return;
    }
    s_upg_err_pending = code;
    s_upg_err_left = 0u;
    s_upg_err_done_ms = 0u;
}

/**
 * @brief  失败码闪灯是否占用 LED1
 * @note   闪灯期间和闪完后的静默期内，普通按键确认灯必须让路，
 *         否则现场数不清闪了几下。
 */
uint8_t task_keyscan_upg_err_active(void)
{
    if (s_upg_err_pending != 0u || s_upg_err_left != 0u) {
        return 1u;
    }
    if (s_upg_err_done_ms != 0u
        && (uint32_t)(app_now_ms() - s_upg_err_done_ms) < UPG_ERR_LED_HOLD_MS) {
        return 1u;
    }
    return 0u;
}

/** @brief 主循环调用：非阻塞闪灯，结束后自动熄灭 */
static void upg_err_blink_poll(uint32_t now_ms)
{
    if (s_upg_err_pending != 0u) {
        /* 会话尚未收尾时不要动灯，避免与下载状态指示抢 */
        if (upg_session_busy() || udp_ota_session_busy()) {
            return;
        }
        s_upg_err_left = (uint8_t)(s_upg_err_pending * 2u);
        s_upg_err_ms = now_ms;
        s_upg_err_pending = 0u;
        co_printf("[UPG ] fail code %u, red LED blinks %u times\r\n",
                  (unsigned)(s_upg_err_left / 2u), (unsigned)(s_upg_err_left / 2u));
    }
    if (s_upg_err_left == 0u) {
        return;
    }
    if ((uint32_t)(now_ms - s_upg_err_ms) >= UPG_ERR_BLINK_HALF_MS) {
        s_upg_err_ms = now_ms;
        --s_upg_err_left;
        if (s_upg_err_left == 0u) {
            red_led_raw(false);
            s_upg_err_done_ms = now_ms;   /* 静默期内其它灯不要抢 */
            return;
        }
    }
    if ((s_upg_err_left & 1u) != 0u) {
        red_led_raw(true);
    } else {
        red_led_raw(false);
    }
}

volatile uint16_t key_receive = 0;
volatile uint32_t g_last_ble_ms = 0U;  /* BLE/CAT1 串行化：BLE 最后活动时间戳 */

typedef enum
{
	KEY_STATE_IDLE = 0,
	KEY_STATE_DEBOUNCE,
	KEY_STATE_PRESSED
} key_state_t;

static key_state_t key_state = KEY_STATE_IDLE;
static uint16_t key_candidate = 0;
static uint16_t key_active = 0;
static uint16_t key_active_usage = 0;
static uint32_t key_state_ts_ms = 0;
static uint32_t key_last_event_ms = 0;
static uint32_t key_press_start_ms = 0;
static bool key_long_triggered = false;
static bool key_menu_check_triggered = false;
#define MENU_UPGRADE_CHECK_HOLD_MS 5000U
#define MENU_CHECK_BLUE_PHASE_MS 150U
static bool s_menu_blue_active;
static uint8_t s_menu_blue_phase;
static uint32_t s_menu_blue_ts;
static bool key_active_is_consumer = false;
static bool voice_pressed = false;

/** Current physical press was accepted by the IR queue. */
static bool s_ir_key_routed;
/** Current physical press was forwarded over HID; only then send a release. */
static bool s_hid_key_sent;

/* ====== 双控模式（GY/T 407-2024 §5.1.1.3 + 表 B.1 脚注 c/d）======
 * 主动切换方式：
 *   组合键 音量+ & 主页 -> 切机顶盒（§6.1.3）
 *   组合键 音量+ & 菜单 -> 切电视  （§6.1.3）
 *   直播业务键：目标1普通双控每次按下都先向电视发切信源指令，再切机顶盒并向
 *               机顶盒发送（含已在机顶盒模式/重复按；目标2/3/4保持原锁定策略）
 *   电视机业务键：切电视并只发电视（脚注 d）
 * 模式为易失状态，休眠/复位后回到默认机顶盒模式。 */
#define CONTROL_MODE_STB 0u
#define CONTROL_MODE_TV  1u
static uint8_t s_control_mode = CONTROL_MODE_STB;

/*
 * 双控路由的易失标志（上电/恢复出厂清零，掉电不保存）：
 *   CTRL_FLAG_USER_SET      用户主动切换过控制模式（直播业务键 / 电视机业务键 /
 *                           task_keyscan_set_control_mode）；此后不再被 tv_only 覆盖。
 *   CTRL_FLAG_TV_DL_TVONLY  本次上电内刚通过 APP 下载完纯电视机键值（irdl 的 irtv）。
 *                           仅控制目标为 1（电视机和机顶盒）时置位并让 tv_only 生效；
 *                           目标 2/3/4 锁定对象明确，下载只更新键值，不改按键路由。
 *                           重启后标志清 0，回到默认机顶盒模式，不会因为遥控器里
 *                           只有 irtv 就每次开机都改成控电视。
 */
#define CTRL_FLAG_USER_SET       0x01u
#define CTRL_FLAG_TV_DL_TVONLY   0x02u
static uint8_t s_ctrl_flags;

/*
 * APP「控制模式」下发的控制目标（GY/T 407-2024 表 E.14，操作码 0x22 指令码 0x01）：
 *   1 = 电视机和机顶盒      —— 业务键可切换模式（原有行为）
 *   2 = 电视机电源和机顶盒  —— 锁定机顶盒，电视业务键静默
 *   3 = 仅机顶盒            —— 锁定机顶盒，电视业务键与电视电源键均静默
 *   4 = 仅电视机            —— 锁定电视机，机顶盒电源键与两个业务键静默
 * 与 s_control_mode 的区别：s_ctrl_target 是能力集、掉电保存；
 * s_control_mode 只表示"当前在操作谁"，仅目标 1 下可被业务键改变。
 * 0 = 本次上电尚未从 Flash 读取（1~4 为有效值）。
 * 未配置/恢复出厂由 upg_ctrl_target_load() 返回 CTRL_CFG_DEFAULT=2（单控）；
 * 只有 APP 下发并保存目标 1 后，双控模式切换才生效。
 */
static uint8_t s_ctrl_target;

static uint8_t ctrl_target_get(void)
{
    if (s_ctrl_target == 0u) {
        s_ctrl_target = upg_ctrl_target_load();
    }
    return s_ctrl_target;
}

/** @brief 当前控制目标下的操作对象（目标 2/3 固定机顶盒，目标 4 固定电视机） */
static uint8_t ctrl_effective_mode(void)
{
    uint8_t t = ctrl_target_get();

    if (t == CTRL_TARGET_TV_ONLY) {
        return CONTROL_MODE_TV;
    }
    if (t != CTRL_TARGET_TV_STB) {
        return CONTROL_MODE_STB;
    }
    return s_control_mode;
}

void task_keyscan_set_ctrl_target(uint8_t target)
{
    if (target < CTRL_TARGET_TV_STB || target > CTRL_TARGET_TV_ONLY) {
        return;
    }
    s_ctrl_target = target;
    /* 锁定类目标下把易失模式拉回其固定操作对象 */
    if (target == CTRL_TARGET_TV_ONLY) {
        s_control_mode = CONTROL_MODE_TV;
    } else {
        s_control_mode = CONTROL_MODE_STB;
    }
    co_printf("[CTRL] target=%u mode=%s\r\n", (unsigned)target,
              (s_control_mode == CONTROL_MODE_TV) ? "TV" : "STB");
}

/**
 * @brief  按键确认灯：确认按下即点亮，与是否真的发出无关。
 * @note   与旧逻辑的区别：旧逻辑要等路由完成、按「实际走通的链路」点亮，
 *         静默键完全不亮，用户会觉得灯有延迟或按键坏了。改为按下即反馈。
 *         颜色规则：
 *           语音键        —— 固定蓝灯（所有模式），按住常亮；
 *           电视电源键    —— 固定红灯（任何模式下都只控电视，走红外），
 *                           但只亮 IR_TV_POWER_LED_MS 后熄灭，
 *                           用于与长按 5s 后的学习模式红灯常亮区分；
 *           电视模式      —— 红灯，按住常亮；
 *           机顶盒模式    —— 已连蓝牙蓝灯、未连蓝牙红灯，按住常亮；
 *           刚下载纯电视键值（tv_only，仅目标 1）—— 普通键实际走电视红外，按红灯显示；
 *                           K23 直播业务 / K2 机顶盒电源仍固定走机顶盒，不按 tv_only 变色。
 *         注意：灯已不再代表「真的发出去了」，路由是否正确请看串口日志。
 */
static bool keys_are_tv_only(void);

static void keyscan_led_key_press(void)
{
    if (key_active == TASK_KEYSCAN_VOICE) {
        task_keyscan_red_led(false);
        task_keyscan_blue_led(true);
        return;
    }
    if (key_active == TASK_KEYSCAN_TV_POWER) {
        task_keyscan_blue_led(false);
        task_keyscan_red_led(true);
        return;
    }
    if (ctrl_effective_mode() == CONTROL_MODE_TV) {
        task_keyscan_blue_led(false);
        task_keyscan_red_led(true);
        return;
    }
    if (keys_are_tv_only()
        && key_active != TASK_KEYSCAN_LIVE
        && key_active != TASK_KEYSCAN_STB_POWER) {
        task_keyscan_blue_led(false);
        task_keyscan_red_led(true);
        return;
    }
    if (stb_ble_link_active()) {
        task_keyscan_red_led(false);
        task_keyscan_blue_led(true);
    } else {
        task_keyscan_blue_led(false);
        task_keyscan_red_led(true);
    }
}

/* ====== 低电告警（歌华 V2.5 第 12 章）======
 * 按下时读缓存判定并挂起，按键照常生效；释放后发告警 + 闪灯 3 次，然后休眠。
 * 一次上电只告警一次（换电池或重启后重新计）。
 *   蓝牙已连接 → 厂商自定义报告 Report ID=3，键值 0xB0，蓝灯闪
 *   蓝牙未连接 → 红外 RC6 0xC3，红灯闪
 * 闪灯为非阻塞状态机：core 在空闲态会清红灯，所以每轮都要按当前相位回写。 */
#define LOW_BAT_BLINK_HALF_MS     250U   /* 亮/灭各 250ms，一次约 0.5s */
#define LOW_BAT_BLINK_HALVES      6U     /* 3 次闪烁 = 6 个半周期 */

#define LOW_BAT_FLAG_WARNED       0x01u
#define LOW_BAT_FLAG_BLINK_BLUE   0x02u
#define LOW_BAT_FLAG_KBD_HELD     0x04u   /* 键盘报告已按发 0xB0，待补发释放 */

static bool     s_low_bat_pending;    /* 本次按键期间检测到低电 */
static uint8_t  s_low_bat_flags;
static uint8_t  s_low_bat_left;       /* 剩余半周期数，0=未在闪 */
static uint32_t s_low_bat_blink_ms;

/** @brief 按下时挂起；不改变按键本身的行为 */
static void low_bat_check_on_press(void)
{
    if ((s_low_bat_flags & LOW_BAT_FLAG_WARNED) != 0u) {
        return;
    }
    if (bat_charge_active() != 0u) {
        return;
    }
    if (bat_is_low() != 0u) {
        s_low_bat_pending = true;
    }
}

/** @brief 释放后发告警并启动闪灯 */
static void low_bat_start_warning(void)
{
    bool via_ble = false;

    if (bat_charge_active() != 0u) {
        s_low_bat_pending = false;
        return;
    }
    if (stb_ble_link_active()) {
        via_ble = hid_kbd_send_low_battery_kbd();
    }
    if (!via_ble) {
        (void)ir_send_low_battery();
    }
    s_low_bat_flags |= LOW_BAT_FLAG_WARNED;
    if (via_ble) {
        /* 键盘报告的 0xB0 已按发，等第一次闪灯时补发释放报告 */
        s_low_bat_flags |= LOW_BAT_FLAG_BLINK_BLUE | LOW_BAT_FLAG_KBD_HELD;
    }
    s_low_bat_left = LOW_BAT_BLINK_HALVES;
    s_low_bat_blink_ms = app_now_ms();
    task_keyscan_blue_led(false);
    task_keyscan_red_led(false);
    co_printf("[BAT  ] low battery warn via %s\r\n", via_ble ? "BLE(0xB0 kbd)" : "IR(0xC3)");
}

/** @brief 主循环调用：非阻塞闪灯，3 次结束后休眠 */
static void low_bat_blink_poll(uint32_t now_ms)
{
    if (s_low_bat_left == 0u) {
        return;
    }
    if (bat_charge_active() != 0u) {
        /* 充电指示接管灯光；取消未完成的低电闪灯，不能随后强制休眠。 */
        if ((s_low_bat_flags & LOW_BAT_FLAG_KBD_HELD) != 0u) {
            s_low_bat_flags &= (uint8_t)~LOW_BAT_FLAG_KBD_HELD;
            hid_kbd_send_release_current();
        }
        s_low_bat_left = 0u;
        task_keyscan_blue_led(false);
        task_keyscan_red_led(false);
        return;
    }
    if ((uint32_t)(now_ms - s_low_bat_blink_ms) >= LOW_BAT_BLINK_HALF_MS) {
        s_low_bat_blink_ms = now_ms;
        /* 第一个半周期补发键盘释放报告：0xB0 按住 250ms，避免主机认为卡键 */
        if ((s_low_bat_flags & LOW_BAT_FLAG_KBD_HELD) != 0u) {
            s_low_bat_flags &= (uint8_t)~LOW_BAT_FLAG_KBD_HELD;
            hid_kbd_send_release_current();
        }
        --s_low_bat_left;
        if (s_low_bat_left == 0u) {
            task_keyscan_blue_led(false);
            task_keyscan_red_led(false);
            co_printf("[BAT  ] low battery blink done, enter SLEEP\r\n");
            pm_state_transition(PM_STATE_SLEEP);
            return;
        }
    }
    /* 每轮按当前相位回写：KEY_STATE_IDLE 分支会清红灯 */
    if ((s_low_bat_left & 1u) != 0u) {
        if ((s_low_bat_flags & LOW_BAT_FLAG_BLINK_BLUE) != 0u) {
            task_keyscan_blue_led(true);
        } else {
            task_keyscan_red_led(true);
        }
    } else {
        task_keyscan_blue_led(false);
        task_keyscan_red_led(false);
    }
}

/**
 * @brief  本次上电内刚下载了纯电视机键值，且当前按键应改走电视机红外
 * @note   APP 里选"电视机 + 红外"下载时只下发 irtv。此时用户的目的就是控电视，
 *         按键必须走电视机红外；若仍按机顶盒模式发蓝牙，发出去的是编译期默认码，
 *         既控不了电视也控不了机顶盒。P3 的 dl_is_tv() 曾处理该场景，
 *         P5 改为显式双控路由时遗漏，此处补回。
 *         生效范围仅限本次上电：由 task_keyscan_note_irtv_download() 在 irtv 提交
 *         成功后置 CTRL_FLAG_TV_DL_TVONLY；重启/恢复出厂后该标志为 0，按键回到
 *         默认机顶盒模式（2026-12-22 客户反馈：升级重启后只下过 irtv 的遥控器
 *         被强制发电视码，机顶盒控不了且亮蓝灯）。
 *         用户按过切换键（CTRL_FLAG_USER_SET）后不再适用：他明确要控机顶盒，
 *         机顶盒侧走编译期默认键值仍然可用，不能因为没下载 irstb 就永久静默。
 *         仅控制目标 1（电视机和机顶盒）允许本临时改道；目标 2/3 锁定机顶盒、
 *         目标 4 锁定电视机，按目标矩阵路由，不能被电视键值下载劫持（2026-12-26）。
 */
static bool keys_are_tv_only(void)
{
    if (ctrl_target_get() != CTRL_TARGET_TV_STB) {
        return false;
    }
    if ((s_ctrl_flags & (CTRL_FLAG_USER_SET | CTRL_FLAG_TV_DL_TVONLY))
        != CTRL_FLAG_TV_DL_TVONLY) {
        return false;
    }
    return !ble_key_file_available()
        && ir_dl_file_available(true)
        && !ir_dl_file_available(false);
}

/** @brief APP 本次上电刚提交完 irtv（纯电视键值下载）：仅目标 1 临时改走电视红外 */
void task_keyscan_note_irtv_download(void)
{
    uint8_t target = ctrl_target_get();

    if (target != CTRL_TARGET_TV_STB) {
        co_printf("[CTRL] irtv downloaded, target=%u keeps locked routing\r\n",
                  (unsigned)target);
        return;
    }
    s_ctrl_flags |= CTRL_FLAG_TV_DL_TVONLY;
    co_printf("[CTRL] irtv downloaded, route TV until switch/reboot\r\n");
}

uint8_t task_keyscan_control_mode(void)
{
    return ctrl_effective_mode();
}

void task_keyscan_set_control_mode(uint8_t mode)
{
    /* 只有目标 1（电视机和机顶盒）允许业务键切换；其余目标锁定不可切 */
    if (ctrl_target_get() != CTRL_TARGET_TV_STB) {
        return;
    }
    s_control_mode = (mode == CONTROL_MODE_TV) ? CONTROL_MODE_TV : CONTROL_MODE_STB;
    s_ctrl_flags |= CTRL_FLAG_USER_SET;
    co_printf("[CTRL] mode -> %s\r\n", (s_control_mode == CONTROL_MODE_TV) ? "TV" : "STB");
}

/* ====== 红外学习模式状态机 ====== */
typedef enum {
    IR_LEARN_MODE_OFF = 0,
    IR_LEARN_MODE_WAIT_KEY,   /* 已长按右侧电视机电源键 5s，等待选目标键 */
    IR_LEARN_MODE_CAPTURING,  /* 已选目标键，正在捕获 */
    IR_LEARN_MODE_FEEDBACK,
    IR_LEARN_MODE_SAVING,
} ir_learn_mode_t;

/** @brief 长按右侧电视机电源键进入学习模式的触发时长 */
#define IR_LEARN_TRIGGER_MS       5000U
/**
 * 电视电源键按下的红色脉冲时长。短脉冲用于和「长按 5s 后进入学习模式的
 * 红灯常亮」区分：脉冲熄灭 → 再亮起常亮＝已进入学习模式，用户可感知。
 */
#define IR_TV_POWER_LED_MS        200U
/** @brief 学习模式无操作超时 */
#define IR_LEARN_MODE_TIMEOUT_MS  15000U

static ir_learn_mode_t s_ir_learn_mode = IR_LEARN_MODE_OFF;
static uint32_t s_ir_learn_mode_ts_ms = 0U;
static uint32_t s_ir_learn_led_ts_ms = 0U;
static bool     s_ir_learn_led_on = false;
static uint8_t s_ir_feedback_left;
static uint32_t s_ir_feedback_period;
static bool s_ir_wait_release;
static bool s_ir_suppress_until_release;


bool task_keyscan_ir_busy(void)
{
    return s_ir_learn_mode != IR_LEARN_MODE_OFF || ir_tx_pending();
}
void task_keyscan_ir_learn_result(ir_learn_evt_t evt, uint8_t user, uint8_t cmd)
{
    bool ok;
    (void)user; (void)cmd;
    if (s_ir_learn_mode != IR_LEARN_MODE_CAPTURING) return;
    if (evt == IR_LEARN_EVT_TIMEOUT || evt == IR_LEARN_EVT_CANCELED) {
        s_ir_learn_mode = IR_LEARN_MODE_OFF;
        task_keyscan_red_led(false);
        return;
    }
    if (evt == IR_LEARN_EVT_DONE && cat1_modem_is_busy()) {

        s_ir_learn_mode = IR_LEARN_MODE_SAVING;
        s_ir_learn_mode_ts_ms = app_now_ms();
        return;
    }
    ok = evt == IR_LEARN_EVT_DONE &&
         ir_wave_store_save(ir_learn_get_target(), ir_learn_wave());
    ir_learn_discard();
    s_ir_feedback_left = ok ? 6u : 10u;
    s_ir_feedback_period = ok ? 500u : 100u;
    s_ir_learn_mode_ts_ms = app_now_ms();
    s_ir_learn_led_ts_ms = app_now_ms();
    s_ir_learn_led_on = true;
    task_keyscan_red_led(true);
    s_ir_learn_mode = IR_LEARN_MODE_FEEDBACK;
    co_printf("[IR] K%u %s\r\n", (unsigned)ir_learn_get_target(), ok ? "saved" : "failed");
}

/* 语音键 K16 与 RC-KEY notify 分开发送，避免同周期多次 FSM_Write */
static struct {
	uint8_t pending;
	uint8_t action;
	uint16_t usage;
	uint16_t key_id;
} s_voice_rc_defer;

/*
 * CAT1 AT 忙时延后 HID：ECSORF 收包窗口内发 BLE notify 会拖垮 UART RX 消费。
 */
#define HID_DEFER_CAPACITY 16u
#define HID_DEFER_PRESS 0x0100u
#define HID_DEFER_CONSUMER_RELEASE 0x0200u
static uint16_t s_hid_events[HID_DEFER_CAPACITY];
static uint8_t s_hid_head, s_hid_count, s_hid_reset_pending;

static void hid_defer_clear(void)
{ s_hid_head = s_hid_count = s_hid_reset_pending = 0u; }

static void hid_defer_push(uint16_t event)
{
    if (s_hid_count == HID_DEFER_CAPACITY) {
        /* Bounded overflow: release both report types before retaining the
         * latest event. Never leave a previously delivered key stuck down. */
        s_hid_head = s_hid_count = 0u;
        s_hid_reset_pending = 1u;
        co_printf("[HID] deferred queue full; release recovery pending\r\n");
    }
    s_hid_events[(s_hid_head + s_hid_count) % HID_DEFER_CAPACITY] = event;
    ++s_hid_count;
}

static void hid_defer_cancel_presses(void)
{
    uint8_t i, kept = 0u;
    for (i = 0u; i < s_hid_count; ++i) {
        uint16_t event = s_hid_events[(s_hid_head + i) % HID_DEFER_CAPACITY];
        if (!(event & HID_DEFER_PRESS))
            s_hid_events[(s_hid_head + kept++) % HID_DEFER_CAPACITY] = event;
    }
    s_hid_count = kept;
}

static void task_keyscan_hid_flush_deferred(void)
{
    unsigned budget = 4u;
    if (cat1_modem_is_busy()) return;
    /* 下载红外帧持有 524B 波形缓冲，发送期间做 GATT 通知的 520B 堆探针会返回
     * GATT_RES_INSUFFICIENT_RESOURCES(17)。K23 目标1普通双控每次先发电视红外再发
     * 机顶盒 HID，必须等红外帧结束并释放波形后再发 HID。 */
    if (ir_tx_pending()) return;
    if (!stb_ble_link_active()) { hid_defer_clear(); return; }
    if (s_hid_reset_pending) {
        hid_kbd_send_release_current();
        hid_kbd_send_consumer_release_current();
        s_hid_reset_pending = 0u;
    }
    while (s_hid_count && budget--) {
        uint16_t event = s_hid_events[s_hid_head];
        s_hid_head = (s_hid_head + 1u) % HID_DEFER_CAPACITY;
        --s_hid_count;
        if (event & HID_DEFER_PRESS) hid_kbd_send_key_id_current(event & 0xffu);
        else if (event & HID_DEFER_CONSUMER_RELEASE) hid_kbd_send_consumer_release_current();
        else hid_kbd_send_release_current();
    }
}

static void task_keyscan_hid_send_press(uint16_t key_id)
{
    if (key_id == TASK_KEYSCAN_TV_POWER || !key_id || !stb_ble_link_active()) return;
    if (key_id == TASK_KEYSCAN_STB_POWER) key_id = TASK_KEYSCAN_TV_POWER;
    if (cat1_modem_is_busy() || ir_tx_pending() || s_hid_count || s_hid_reset_pending)
        hid_defer_push((uint16_t)(HID_DEFER_PRESS | key_id));
    else hid_kbd_send_key_id_current(key_id);
}

static void task_keyscan_hid_send_release(uint8_t is_consumer)
{
    if (key_active == TASK_KEYSCAN_TV_POWER || !stb_ble_link_active()) return;
    if (!s_hid_key_sent) return;
    if (cat1_modem_is_busy() || s_hid_count || s_hid_reset_pending)
        hid_defer_push(is_consumer ? HID_DEFER_CONSUMER_RELEASE : 0u);
    else if (is_consumer) hid_kbd_send_consumer_release_current();
    else hid_kbd_send_release_current();
}

static void voice_rc_notify_defer(uint8_t action)
{
	s_voice_rc_defer.pending = 1u;
	s_voice_rc_defer.action = action;
	s_voice_rc_defer.usage = key_active_usage;
	s_voice_rc_defer.key_id = key_active;
}


// ====== 恢复出厂设置状态机 ======
typedef enum
{
    FACTORY_RST_IDLE = 0,        // 空闲，正常按键处理
    FACTORY_RST_COMBO_DETECT,    // 检测到 主页K13 + 音量-K7 同时按下，计时 3s
    FACTORY_RST_PENDING,         // 待恢复出厂模式（10s 窗口），LED2 快闪
    FACTORY_RST_CONFIRMED,       // 已确认恢复出厂，LED2 亮 2s 后熄灭
    FACTORY_RST_CANCELLED        // 已取消，LED1 亮 2s 后熄灭
} factory_rst_state_t;

static factory_rst_state_t factory_rst_state = FACTORY_RST_IDLE;
static uint32_t factory_rst_state_ts_ms = 0;   // 进入当前状态的时间戳
static uint32_t factory_rst_led_ts_ms = 0;     // LED 闪烁/切换时间戳
static bool factory_rst_led2_state = false;     // LED2 当前亮灭状态
static bool pending_keys_released = false;      // PENDING 下组合键是否已松开

/* Require exactly HOME + VOL-; never treat a three-key chord as reset. */
static bool factory_reset_keys_down(const uint32_t hw[5])
{
    uint8_t k;
    if (!keyscan_is_key_pressed(hw, TASK_KEYSCAN_HOME) ||
        !keyscan_is_key_pressed(hw, TASK_KEYSCAN_VOL_DOWN)) return false;
    for (k=1u; k<=IR_KEY_COUNT; ++k)
        if (k!=TASK_KEYSCAN_HOME && k!=TASK_KEYSCAN_VOL_DOWN &&
            keyscan_is_key_pressed(hw,k)) return false;
    return true;
}

// 恢复出厂设置状态机处理（与正常按键处理并行运行）
// hw_snapshot 由调用方一次读取传入，避免重复读硬件
static void factory_reset_process(uint32_t now_ms, uint16_t key_id,
                                  const uint32_t hw_snapshot[5])
{
    switch (factory_rst_state)
    {
        case FACTORY_RST_IDLE:
        {
            if (factory_reset_keys_down(hw_snapshot))
            {
                factory_rst_state = FACTORY_RST_COMBO_DETECT;
                factory_rst_state_ts_ms = now_ms;
                co_printf("Factory reset: %s+%s combo detected, counting 3s...\r\n",
                          keyscan_key_name[TASK_KEYSCAN_HOME],
                          keyscan_key_name[TASK_KEYSCAN_VOL_DOWN]);
            }
            break;
        }

        case FACTORY_RST_COMBO_DETECT:
        {
            if (!factory_reset_keys_down(hw_snapshot))
            {
                factory_rst_state = FACTORY_RST_IDLE;
                co_printf("Factory reset: combo released before 3s, cancelled.\r\n");
            }
            else if ((now_ms - factory_rst_state_ts_ms) >= FACTORY_RST_COMBO_HOLD_MS)
            {
                factory_rst_state = FACTORY_RST_PENDING;
                factory_rst_state_ts_ms = now_ms;
                factory_rst_led_ts_ms = now_ms;
                factory_rst_led2_state = false;
                pending_keys_released = false;
                task_keyscan_blue_led(false);
                co_printf("Factory reset: pending mode entered! LED2 fast flash.\r\n");
            }
            break;
        }

        case FACTORY_RST_PENDING:
        {
            if ((now_ms - factory_rst_led_ts_ms) >= LED_FAST_FLASH_MS)
            {
                factory_rst_led_ts_ms = now_ms;
                factory_rst_led2_state = !factory_rst_led2_state;
                if (factory_rst_led2_state) task_keyscan_blue_led(true); else task_keyscan_blue_led(false);
            }

            if ((now_ms - factory_rst_state_ts_ms) >= FACTORY_RST_PENDING_MS)
            {
                task_keyscan_blue_led(false);
                factory_rst_state = FACTORY_RST_CANCELLED;
                factory_rst_state_ts_ms = now_ms;
                co_printf("Factory reset: 10s timeout, cancelled.\r\n");
                break;
            }

            if (!pending_keys_released)
            {
                bool home = keyscan_is_key_pressed(hw_snapshot, TASK_KEYSCAN_HOME);
                bool vol_dn = keyscan_is_key_pressed(hw_snapshot, TASK_KEYSCAN_VOL_DOWN);
                if (!home && !vol_dn)
                {
                    pending_keys_released = true;
                    co_printf("Factory reset: both combo keys released, key check active.\r\n");
                }
            }
            else
            {
                if (key_id != 0)
                {
                    if (key_id == TASK_KEYSCAN_OK)
                    {
                        /* OTA/键值下载会话期间不执行工厂复位清绑定/进休眠 */
                        if (udp_ota_session_busy() != 0u || upg_session_busy()) {
                            task_keyscan_blue_led(false);
                            factory_rst_state = FACTORY_RST_IDLE;
                            co_printf("Factory reset: ignored, session busy.\r\n");
                            break;
                        }
                        task_keyscan_blue_led(false);
                        factory_rst_state = FACTORY_RST_CONFIRMED;
                        factory_rst_state_ts_ms = now_ms;
                        task_keyscan_blue_led(true);
                        co_printf("Factory reset: %s confirmed! Erasing bonding...\r\n",
                                  keyscan_key_name[TASK_KEYSCAN_OK]);
                        if (!ir_wave_store_clear()) {
                            task_keyscan_blue_led(false);
                            factory_rst_state = FACTORY_RST_CANCELLED;
                            co_printf("Factory reset: IR flash clear failed\r\n");
                            break;
                        }
                        /* 键值下载覆盖层一并清除：恢复出厂后回到 ROM 默认键值 */
                        (void)upg_store_erase_all();
                        /* 控制目标回到出厂默认（电视机电源和机顶盒，单控；APP设为目标1才启用双控） */
                        (void)upg_ctrl_target_save(CTRL_CFG_DEFAULT);
                        s_ctrl_flags = 0u;
                        task_keyscan_set_ctrl_target(CTRL_CFG_DEFAULT);
                        ir_user_reset();
                        ble_gap_clear_bonding_info();
                    }
                    else
                    {
                        task_keyscan_blue_led(false);
                        factory_rst_state = FACTORY_RST_CANCELLED;
                        factory_rst_state_ts_ms = now_ms;
                        co_printf("Factory reset: key %d pressed, cancelled.\r\n", key_id);
                    }
                }
            }
            break;
        }

        case FACTORY_RST_CONFIRMED:
            if ((now_ms - factory_rst_state_ts_ms) >= FACTORY_RST_LED_ON_MS)
            {
                task_keyscan_blue_led(false);
                factory_rst_state = FACTORY_RST_IDLE;
                /* OTA 会话期间工厂复位完成也不进 SLEEP */
                if (udp_ota_session_busy() != 0u) {
                    co_printf("Factory reset: complete ignored, OTA session busy.\r\n");
                    break;
                }
                // 工厂复位后进入休眠，用户按 音量- K7 + 机顶盒业务 K23 可重新配对
                pm_state_transition(PM_STATE_SLEEP);
                co_printf("Factory reset: complete, entering SLEEP.\r\n");
            }
            break;

        case FACTORY_RST_CANCELLED:
            if ((now_ms - factory_rst_state_ts_ms) >= FACTORY_RST_LED_ON_MS)
            {
                task_keyscan_red_led(false);
                factory_rst_state = FACTORY_RST_IDLE;
                co_printf("Factory reset: cancelled, returned to IDLE.\r\n");
            }
            break;

        default:
            factory_rst_state = FACTORY_RST_IDLE;
            break;
    }
}

/**
 * @brief  红外学习模式状态机（长按右侧电视机电源键 5s 进入）
 * @param  now_ms 当前时间戳
 * @param  key_id 本周期按键事件（0 = 无）
 * @note   WAIT_KEY：LED 常亮，等待选目标键；
 *         CAPTURING：LED 闪烁，驱动 ir_learn_process() 解码。
 */
static void ir_learn_mode_process(uint32_t now_ms, uint16_t key_id, const uint32_t hw_snapshot[5])
{
    uint8_t hw = app_keyscan_read_key_id();
    bool new_press = false;
    (void)key_id;
    if (s_ir_learn_mode == IR_LEARN_MODE_OFF) return;
    if (udp_ota_session_busy()) {
        s_ir_learn_mode = IR_LEARN_MODE_OFF;
        ir_learn_stop();
        task_keyscan_red_led(false);
        return;
    }
    pm_activity_notify(PM_ACTIVITY_KEY);
    if (hw_snapshot[0] == 0u && hw_snapshot[1] == 0u) s_ir_wait_release = false;
    else if (hw && !s_ir_wait_release) {
        s_ir_wait_release = true;
        new_press = true;
        s_ir_learn_mode_ts_ms = now_ms;
    }
    if (now_ms - s_ir_learn_mode_ts_ms >= IR_LEARN_MODE_TIMEOUT_MS) {
        s_ir_learn_mode = IR_LEARN_MODE_OFF;
        ir_learn_stop();
        task_keyscan_red_led(false);
        return;
    }
    if (s_ir_learn_mode == IR_LEARN_MODE_SAVING) {
        /* qflash masks interrupts. Do not erase/write across an active CAT1
         * UART transaction; keep scheduling BLE, UART and watchdog meanwhile. */
        task_keyscan_red_led(true);
        if (!cat1_modem_is_busy()) {
            s_ir_learn_mode = IR_LEARN_MODE_CAPTURING;
            task_keyscan_ir_learn_result(IR_LEARN_EVT_DONE, 0, 0);
        }
        return;
    }
    if (s_ir_learn_mode == IR_LEARN_MODE_FEEDBACK) {
        if (now_ms - s_ir_learn_led_ts_ms >= s_ir_feedback_period) {
            s_ir_learn_led_ts_ms = now_ms;
            if (--s_ir_feedback_left == 0u) {
                s_ir_learn_mode = IR_LEARN_MODE_WAIT_KEY;
                task_keyscan_red_led(true);
            } else {
                s_ir_learn_led_on = !s_ir_learn_led_on;
                if (s_ir_learn_led_on) task_keyscan_red_led(true); else task_keyscan_red_led(false);
            }
        }
        return;
    }
    /* 外壳背面说明：在学习状态按语音键退出，指示灯熄灭。
     * 放在可学习键判定之前，避免语音键落入「非学习型键」被静默忽略。 */
    if (new_press && hw == TASK_KEYSCAN_VOICE) {
        s_ir_learn_mode = IR_LEARN_MODE_OFF;
        ir_learn_stop();
        s_ir_learn_led_on = false;
        task_keyscan_red_led(false);
        co_printf("[IR   ] learn exit by voice key\r\n");
        return;
    }
    if (new_press && ir_key_learnable(hw)) {
        /* Only four policy-approved keys are learnable. Stop old capture
         * before retargeting; a cancellation must not exit the UI session. */
        s_ir_learn_mode = IR_LEARN_MODE_WAIT_KEY;
        ir_learn_stop();
        ir_learn_set_target(hw);
        if (ir_learn_start()) {
            s_ir_learn_mode = IR_LEARN_MODE_CAPTURING;
            s_ir_learn_led_ts_ms = now_ms;
            s_ir_learn_led_on = true;
        }
    }
    if (s_ir_learn_mode == IR_LEARN_MODE_CAPTURING) {
        if (now_ms - s_ir_learn_led_ts_ms >= 200u) {
            s_ir_learn_led_ts_ms = now_ms;
            s_ir_learn_led_on = !s_ir_learn_led_on;
            if (s_ir_learn_led_on) task_keyscan_red_led(true); else task_keyscan_red_led(false);
        }
        ir_learn_process();
    } else task_keyscan_red_led(true);
}

/**
* @brief 重置按键扫描模块，当 BLE 断开连接时调用
*/
void task_keyscan_reset_on_ble_disconnect(void)
{
	ir_tx_release();
    s_ir_key_routed = false;
    key_state = KEY_STATE_IDLE;
	key_candidate = 0;
	key_active = 0;
	key_active_usage = 0;
	key_state_ts_ms = 0;
	key_last_event_ms = 0;
	key_press_start_ms = 0;
	key_long_triggered = false;
	key_active_is_consumer = false;
	voice_pressed = false;
	s_voice_rc_defer.pending = 0u;
    hid_defer_clear();
	key_receive = 0;
	//CLRLED2;							// 清除 LED2（蓝） 状态为 OFF
}

/**
* @brief 获取当前时间，单位为毫秒
* @return 当前时间，单位为毫秒
*/
static uint32_t task_keyscan_get_now_ms(void)
{
	return app_now_ms();
}

/**
* @brief 发送 RC 通知
* @param action 动作
*/
static void task_keyscan_rc_notify(uint8_t action)
{
	uint8_t key_type;
    uint8_t ir_routed;

    /* 电视机电源是纯红外键：只上报 Tag0x10，不发 BLE RC-KEY-NOTIFY */
    if (key_active == TASK_KEYSCAN_TV_POWER) {
        rc_key_input_report_tag10(TASK_KEYSCAN_TV_POWER, action);
        return;
    }

    /* BLE 断开即红外模式：所有普通按键（含歌华RC6未定义/未学习键）都主动上报
     * Tag0x10，与红外是否真正发出无关；BLE 连接时不直报，避免与机顶盒重复。 */
    ir_routed = stb_ble_link_active() ? 0u : 1u;

	if (key_active == TASK_KEYSCAN_VOICE) {
		key_type = 0x03u;
	} else {
		key_type = key_active_is_consumer ? 0x02u : 0x01u;
	}
	rc_key_input_event(key_type, action, key_active_usage,
                       key_active == TASK_KEYSCAN_STB_POWER ? TASK_KEYSCAN_TV_POWER : key_active,
                       ir_routed);
}

void task_keyscan_flush_deferred_hid(void)
{
	task_keyscan_hid_flush_deferred();
}

void task_keyscan_flush_deferred_voice_rc(void)
{
	if (s_voice_rc_defer.pending == 0u) {
		return;
	}

	/* 先让语音 chr2 indicate / chr0 notify 入队完成，再发 RC-KEY notify */
	cs_schedule();
	rc_key_input_event(0x03u, s_voice_rc_defer.action,
	                   s_voice_rc_defer.usage, s_voice_rc_defer.key_id, 0u);
	s_voice_rc_defer.pending = 0u;
}

/**
* @brief 按键扫描处理
*/
static void task_keyscan_process_core(void)
{
	uint16_t key_id = 0;

	/* AT 空闲时先吐出延后 HID，避免与下一笔 CAT1 再叠在一起 */
	task_keyscan_hid_flush_deferred();

	//static uint16_t _ks = 0; _ks++; if ((_ks % 500) == 0) co_printf("K");
	if (key_receive) {
		key_id = key_receive;
		key_receive = 0;
	}

	uint32_t now_ms = task_keyscan_get_now_ms();
    ir_tx_process();
	if (key_id != 0) {
		key_last_event_ms = now_ms;
	}

	// ====== 硬件按键快照（每周期一次，所有组合键共享） ======
	uint32_t hw_snapshot[5];
	KEYSCAN_ReadKeyData(hw_snapshot);

	/* 物理按键日志：一次按下只打一行。
	 * 不能挂在 key_receive 上——扫描中断按住期间会持续重发同一个键号；
	 * 也不能「读到 0 就重新武装」——扫描与 BLE/UPG 争用时会偶发读到 0，
	 * 一次长按会被打成多行（实测 7 行）。所以连续 3 次采样无键才算松手。
	 * 键名与扫描表同源（keyscan_key_name），日志可直接对上物理丝印。
	 * 放任务上下文而不是扫描中断里，避免与主循环抢 co_printf 临时缓冲。 */
	{
		static uint8_t s_key_logged;
		static uint8_t s_key_gone;
		uint8_t hw_now = app_keyscan_read_key_id();

		if (hw_now != 0u) {
			s_key_gone = 0u;
			if (hw_now != s_key_logged) {
				s_key_logged = hw_now;
				if (LOG_ON(1)) {
					co_printf("[KEY] %s\r\n", keyscan_key_name[hw_now]);
				}
			}
		} else if (s_key_logged != 0u) {
			if (s_key_gone < 3u) {
				s_key_gone++;
			}
			if (s_key_gone >= 3u) {
				s_key_logged = 0u;
				s_key_gone = 0u;
			}
		}
	}


	// ====== 组合键互斥调度（学习模式活跃时暂停，避免与选目标键冲突） ======
	// 工厂复位空闲时，简单组合键（配对/解配）才工作
	if (factory_rst_state == FACTORY_RST_IDLE && s_ir_learn_mode == IR_LEARN_MODE_OFF) {
        bool combo_was_idle = combo_key_is_idle();
        combo_key_process(now_ms, hw_snapshot);
        /* Release the ordinary/wake red LED at combo takeover. Special
         * indication starts on later iterations, so it is not overwritten. */
        /* 组合键接管后自行管理指示（用户码切换要闪 2/3 下），
         * 这里把普通按键的指示先清掉，避免与闪烁抢同一个灯。 */
        if (combo_was_idle && !combo_key_is_idle()) {
            task_keyscan_red_led(false);
            task_keyscan_blue_led(false);
        }
	}
	// 简单组合键空闲时，工厂复位才工作
	if (combo_key_is_idle() && s_ir_learn_mode == IR_LEARN_MODE_OFF) {
		factory_reset_process(now_ms, key_id, hw_snapshot);
	}

	// ====== 红外学习模式处理（长按电源键 5s 触发） ======
	bool was_learning = s_ir_learn_mode != IR_LEARN_MODE_OFF;
	ir_learn_mode_process(now_ms, key_id, hw_snapshot);

	// ====== 组合键/学习模式活跃，或键值下载传输占用期间，跳过正常按键处理 ======
    /* UPG 会话期间普通按键整段忽略：不能走 ir_dl_available 读 Flash、Tag10 上报或 HID 路由，
     * 否则会与 Flash 写/低时延 BLE 连接争用，实测下载中按键可触发链路 0x28 断开。
     * 组合键处理在该判断之前，仍可按既有规则先收尾会话再配对/解配。 */
    if (factory_rst_state != FACTORY_RST_IDLE || !combo_key_is_idle()
        || s_ir_learn_mode != IR_LEARN_MODE_OFF || was_learning || upg_session_busy())
    {
        ir_tx_release();
        s_ir_key_routed = false;
        s_ir_suppress_until_release = true;
        // 重置正常按键状态机，避免残留状态干扰；同时清除 LED 防止常亮
        if (key_state != KEY_STATE_IDLE)
        {
            if (key_state == KEY_STATE_PRESSED) {
                hid_defer_cancel_presses();
                task_keyscan_hid_send_release(key_active_is_consumer ? 1u : 0u);
                if (voice_pressed) {
                    voice_pressed = false;
                    (void)voice_ctrl_post_stop();
                    voice_rc_notify_defer(0x00u);
                } else if (key_active != TASK_KEYSCAN_VOICE) task_keyscan_rc_notify(0x00u);
            }
            key_state = KEY_STATE_IDLE;
            key_active = 0;
            key_active_is_consumer = false;
        }
        return;
    }

    if (s_ir_suppress_until_release) {
        if (hw_snapshot[0] != 0u || hw_snapshot[1] != 0u) return;
        s_ir_suppress_until_release = false;
        task_keyscan_red_led(false); /* Cancelled/released combos must not leave wake red latched. */
        return;
    }
	switch (key_state) {
		case KEY_STATE_IDLE:
            if (key_id == 0u && hw_snapshot[0] == 0u && hw_snapshot[1] == 0u) task_keyscan_red_led(false);
			if (key_id != 0) {
				key_candidate = key_id;
				key_state_ts_ms = now_ms;
				key_state = KEY_STATE_DEBOUNCE;
			}
			break;

		// 消抖状态：处理中途按键值乱跳和消抖完成两件事
		case KEY_STATE_DEBOUNCE:
			if (key_id != 0 && key_id != key_candidate) {
				key_candidate = key_id;
				key_state_ts_ms = now_ms;
			}
			if ((now_ms - key_state_ts_ms) >= KEY_DEBOUNCE_MS) {
                if (!keyscan_is_key_pressed(hw_snapshot, (uint8_t)key_candidate)) {
                    task_keyscan_red_led(false);
                    key_state = KEY_STATE_IDLE;
                    break;
                }
				key_active = key_candidate;
				key_active_is_consumer = false;
				key_active_usage = 0;
				{
					uint16_t usage_tmp = 0;
					bool is_consumer_tmp = false;
					if (hid_kbd_map_key_to_usage(key_active == TASK_KEYSCAN_STB_POWER ? TASK_KEYSCAN_TV_POWER : key_active, &usage_tmp, &is_consumer_tmp)) {
						key_active_is_consumer = is_consumer_tmp;
						key_active_usage = usage_tmp;
					}
				}

				// 短按按下即发：确认稳定按下后立刻发送
				key_state = KEY_STATE_PRESSED;

				// 电源键 + 回连态：切换为唤醒广播，通过广播中的 STB MAC 地址唤醒机顶盒
				if (key_active == TASK_KEYSCAN_STB_POWER
				    && pm_state_get() == PM_STATE_RECONNECTING) {
					co_printf("STB power K2 pressed in RECONNECTING, switch to wakeup broadcast\r\n");
					ble_adv_start_wakeup();
				}

				// 通知电源管理状态机：有按键活动
				// - 待机态下此调用会立即切回工作态
				// - 工作态下此调用会重置空闲计时器，推迟进入待机态
				pm_activity_notify(PM_ACTIVITY_KEY);

				//SETLED2;									// 设置 LED2（蓝） 状态为 ON
				key_press_start_ms = now_ms;
				key_long_triggered = false;
                key_menu_check_triggered = false;

				/* 按键确认灯：确认按下即点亮，不再等待路由结果 */
				if (key_active != 0u) {
                    keyscan_led_key_press();
                    low_bat_check_on_press();   /* 低电只挂起，不拦截按键 */
                }

                s_ir_key_routed = false;
                s_hid_key_sent = false;
                if (key_active != 0u && key_active != TASK_KEYSCAN_TV_POWER) {
                    const bool tv_only = keys_are_tv_only();
                    const uint8_t target = ctrl_target_get();
                    const uint8_t mode = ctrl_effective_mode();
                    /* 目标 4「仅电视机」：机顶盒侧输出全部静默 */
                    const bool stb_muted = (target == CTRL_TARGET_TV_ONLY);
                    /* 业务键只在目标 1 生效（其余目标不允许切换） */
                    const bool biz_muted = (target != CTRL_TARGET_TV_STB);
                    /* 双控路由（GY/T 407-2024 表 B.1 控制对象 + 脚注 c/d）：
                     *   电视电源  : 固定电视机（IR-only）
                     *   机顶盒电源: 固定机顶盒（HID；断连时走红外下载层）
                     *   直播业务  : 目标1普通双控每次按下都先向电视发切信源红外，再发机顶盒键值并切到
                     *               机顶盒模式；即使已在机顶盒模式也要重发电视切信源，避免电视漏收首帧
                     *               后无法再切回机顶盒。目标2/3/4保持原锁定策略（仅电视目标静默）
                     *   电视机业务: 切电视并只发电视（IR-only，不发 HID，脚注 d）
                     *   频道±/回看: 控制对象=机顶盒，仅机顶盒模式下生效；电视模式完全不发
                     *   语音      : BLE-only，不发红外
                     *   其余普通键: 跟随模式；电视模式只发红外且不发 HID（电视机无蓝牙）
                     *   tv_only   : 目标 1 且本次上电刚下载了纯电视机键值（无 blestb/irstb）时，
                     *               即使仍在机顶盒模式也改走电视机红外，见 keys_are_tv_only()；
                     *               用户按过切换键或重启后该规则失效（s_ctrl_flags）；
                     *               目标 2/3/4 锁定对象，不启用 tv_only
                     *   target    : APP 下发的控制目标，锁定/静默规则见 s_ctrl_target 注释 */
                    if (key_active == TASK_KEYSCAN_LIVE) {
                        if (stb_muted) {
                            /* 仅电视机：锁定电视，不切机顶盒 */
                        } else {
                            /* 目标1普通双控：每次K23都先向电视发切信源（含已在机顶盒模式/重复按），
                             * 再进入机顶盒模式并向机顶盒发送；目标2/3保持原有条件路由。 */
                            if (target == CTRL_TARGET_TV_STB || mode == CONTROL_MODE_TV || tv_only) {
                                s_ir_key_routed = ir_send_key_tv((uint8_t)key_active) || s_ir_key_routed;
                            }
                            if (!biz_muted) {
                                s_control_mode = CONTROL_MODE_STB;
                                s_ctrl_flags |= CTRL_FLAG_USER_SET;
                                co_printf("[CTRL] live -> mode STB\r\n");
                            }
                            if (stb_ble_link_active()) {
                                task_keyscan_hid_send_press(key_active);
                                s_hid_key_sent = true;
                            } else {
                                s_ir_key_routed = ir_send_key((uint8_t)key_active) || s_ir_key_routed;
                            }
                        }
                    } else if (key_active == TASK_KEYSCAN_TV_BUSINESS) {
                        if (!biz_muted) {
                            s_control_mode = CONTROL_MODE_TV;
                            s_ctrl_flags |= CTRL_FLAG_USER_SET;
                            co_printf("[CTRL] tv business -> mode TV\r\n");
                            s_ir_key_routed = ir_send_key_tv((uint8_t)key_active);
                        }
                    } else if (key_active == TASK_KEYSCAN_VOICE) {
                        /* 语音控制对象=当前活跃设备。电视模式下电视机没有蓝牙链路，
                         * 无处可发，按"不发"处理（与频道±/回看同口径）。 */
                        if (mode == CONTROL_MODE_STB && !stb_muted && !tv_only &&
                            stb_ble_link_active()) {
                            task_keyscan_hid_send_press(key_active);
                            s_hid_key_sent = true;
                        }
                    } else if (key_active == TASK_KEYSCAN_STB_POWER) {
                        /* 机顶盒电源：固定机顶盒，不随模式（表 B.1 序号1「分立电源键」） */
                        if (stb_muted) {
                            /* 仅电视机：机顶盒电源键静默 */
                        } else if (stb_ble_link_active()) {
                            task_keyscan_hid_send_press(key_active);
                            s_hid_key_sent = true;
                        } else {
                            s_ir_key_routed = ir_send_key((uint8_t)key_active);
                        }
                    } else if (key_active == TASK_KEYSCAN_CH_UP ||
                               key_active == TASK_KEYSCAN_CH_DOWN ||
                               key_active == TASK_KEYSCAN_REPLAY) {
                        /* 表 B.1 控制对象=机顶盒：仅机顶盒模式下生效。
                         * 电视模式下完全不发（红外与蓝牙都不发）——否则会在用户
                         * 看电视时悄悄改掉后台机顶盒的频道，切回机顶盒时状态已变。
                         * 仅电视机目标下改为发电视码。 */
                        if (mode == CONTROL_MODE_STB && !stb_muted && !tv_only) {
                            if (stb_ble_link_active()) {
                                task_keyscan_hid_send_press(key_active);
                                s_hid_key_sent = true;
                            } else {
                                s_ir_key_routed = ir_send_key((uint8_t)key_active);
                            }
                        } else if (target == CTRL_TARGET_TV_ONLY) {
                            s_ir_key_routed = ir_send_key_tv((uint8_t)key_active);
                        }
                    } else if (mode == CONTROL_MODE_STB && !stb_muted && !tv_only) {
                        if (stb_ble_link_active()) {
                            task_keyscan_hid_send_press(key_active);
                            s_hid_key_sent = true;
                        } else {
                            s_ir_key_routed = ir_send_key((uint8_t)key_active);
                        }
                    } else {
                        /* 电视模式，或本次只下载了电视机键值：只发红外，不发 HID */
                        s_ir_key_routed = ir_send_key_tv((uint8_t)key_active);
                    }
                    if (udp_ota_session_busy()) cs_schedule();
                }

				if (key_active != TASK_KEYSCAN_VOICE) {
					task_keyscan_rc_notify(0x01u);
				} else if (!stb_ble_link_active()) {
					/* BLE 未连机顶盒（含 APP 只连接模式）：语音键短按也上报按键采集（键值13按下） */
					rc_key_input_report_tag10(TASK_KEYSCAN_VOICE, 0x01u);
				}
			}
			break;
		
		// 稳定按下状态：处理中途按键值变化、长按判定和释放判定
		case KEY_STATE_PRESSED:
		{
			uint8_t hw_key = app_keyscan_read_key_id();

			/* 电视电源键按下只给一个短红脉冲：熄灭后再亮起常亮＝已进入
			 * 学习模式，用户据此判断是否按够 5 秒。 */
			if (key_active == TASK_KEYSCAN_TV_POWER &&
			    now_ms - key_press_start_ms >= IR_TV_POWER_LED_MS) {
				task_keyscan_red_led(false);
			}

			/* K1（右红电视电源）长按 5s 进入学习；K2（左黑机顶盒电源）不参与学习。 */
			if (key_active == TASK_KEYSCAN_TV_POWER && hw_key == TASK_KEYSCAN_TV_POWER
                && udp_ota_session_busy() == 0u && !ir_tx_pending()
			    && (now_ms - key_press_start_ms) >= IR_LEARN_TRIGGER_MS) {
				s_ir_learn_mode = IR_LEARN_MODE_WAIT_KEY;
                s_ir_wait_release = true;
                ir_tx_release();
                s_ir_key_routed = false;
                task_keyscan_hid_send_release(key_active_is_consumer ? 1u : 0u);
				s_ir_learn_mode_ts_ms = now_ms;
				task_keyscan_blue_led(false);
				task_keyscan_red_led(true);  /* LED 常亮 */
				co_printf("[IR] learn mode entered\r\n");
				/* 模拟电源键释放，避免 STB 认为按键一直按住 */
				task_keyscan_rc_notify(0x00u);
				/* 重置按键状态机，学习模式接管 */
				key_state = KEY_STATE_IDLE;
				key_active = 0;
				key_active_usage = 0;
				key_active_is_consumer = false;
				break;
			}

			// 中途按键值变化，重新回到消抖状态
			if (hw_key == key_active) {
				key_last_event_ms = now_ms;
			} else if (hw_key != 0 && hw_key != key_active) {
				key_id = hw_key;
			}

			// 长按判定
			if (key_id != 0 && key_id != key_active) {
                ir_tx_release(); s_ir_key_routed = false;
                task_keyscan_hid_send_release(key_active_is_consumer ? 1u : 0u);
                if (voice_pressed) {
                    voice_pressed = false;
                    (void)voice_ctrl_post_stop();
                    voice_rc_notify_defer(0x00u);
                } else if (key_active != TASK_KEYSCAN_VOICE) task_keyscan_rc_notify(0x00u);
				key_candidate = key_id;
				key_state_ts_ms = now_ms;
				key_state = KEY_STATE_DEBOUNCE;
				task_keyscan_blue_led(false);
				task_keyscan_red_led(false);
				break;
			}

            /* Preserve MENU HID press/release. A hold adds one cloud check;
             * learning, factory reset and combos take over before this state. */
            if (key_active == TASK_KEYSCAN_MENU && hw_key == TASK_KEYSCAN_MENU &&
                !key_menu_check_triggered &&
                (now_ms - key_press_start_ms) >= MENU_UPGRADE_CHECK_HOLD_MS &&
                udp_ota_session_busy() == 0u) {
                key_menu_check_triggered = true;
                if (rc_cat1_request_upgrade_check() != 0u) {
                    s_menu_blue_active = true;
                    s_menu_blue_phase = 0u;
                    s_menu_blue_ts = now_ms;
                }
            }

			// 长按判定：仅触发一次
			if (!key_long_triggered && (now_ms - key_press_start_ms) >= KEY_LONG_PRESS_MS) {
				key_long_triggered = true;
				/* OTA 会话期间禁止语音键长按启动语音采集 */
				if (key_active == TASK_KEYSCAN_VOICE) {
					/* 语音控制对象是当前活跃设备；电视机无蓝牙链路，电视模式下
					 * 语音无处可发，与频道±一致按"不发"处理，也不启动采集。 */
					if (udp_ota_session_busy() == 0u && !voice_pressed && !s_ir_key_routed &&
                        ctrl_effective_mode() == CONTROL_MODE_STB &&
					    stb_ble_link_active()) {
						voice_pressed = true;
						(void)voice_ctrl_post_start();
						voice_rc_notify_defer(0x01u);
						co_printf("[VOICE] K16 start requested\r\n");
					}
				}
			}

            if (hw_key == key_active) {
                pm_activity_notify(PM_ACTIVITY_KEY);
                if (s_ir_key_routed && now_ms-key_press_start_ms>=400u &&
                    (ir_wave_store_has(key_active) ||
                     key_active==TASK_KEYSCAN_LEFT   || key_active==TASK_KEYSCAN_RIGHT ||
                     key_active==TASK_KEYSCAN_DOWN   || key_active==TASK_KEYSCAN_UP    ||
                     key_active==TASK_KEYSCAN_CH_UP  || key_active==TASK_KEYSCAN_CH_DOWN ||
                     key_active==TASK_KEYSCAN_VOL_UP || key_active==TASK_KEYSCAN_VOL_DOWN))
                    ir_tx_repeat((uint8_t)key_active);
            } else ir_tx_release();

            if (hw_key == 0 && (now_ms - key_last_event_ms) >= KEY_RELEASE_TIMEOUT_MS) {
                if(key_active==TASK_KEYSCAN_TV_POWER &&
                   now_ms-key_press_start_ms<IR_LEARN_TRIGGER_MS &&
                   ctrl_target_get()!=CTRL_TARGET_STB_ONLY)
                    (void)ir_send_key_tv(TASK_KEYSCAN_TV_POWER);
                ir_tx_release();
                s_ir_key_routed = false;

				task_keyscan_hid_send_release(key_active_is_consumer ? 1u : 0u);
				if (udp_ota_session_busy() != 0u) {
					cs_schedule();
				}

				if (key_active == TASK_KEYSCAN_VOICE) {
					if (voice_pressed) {
						voice_pressed = false;
						(void)voice_ctrl_post_stop();
						voice_rc_notify_defer(0x00u);
						co_printf("[VOICE] K16 stop requested\r\n\r\n");
					} else if (!stb_ble_link_active()) {
						/* BLE 未连机顶盒（含 APP 只连接模式）：语音键短按释放也上报（键值14） */
						rc_key_input_report_tag10(TASK_KEYSCAN_VOICE, 0x00u);
					}
				} else {
					task_keyscan_rc_notify(0x00u);
				}
				task_keyscan_blue_led(false);	
				task_keyscan_red_led(false);								// 清除 LED2（蓝） 状态为 OFF
				/* 低电告警：按键已正常生效，释放后才提示并休眠。
				 * OTA/键值下载会话期间不打断。 */
				if (s_low_bat_pending) {
					s_low_bat_pending = false;
					if (udp_ota_session_busy() == 0u && upg_session_busy() == 0u) {
						low_bat_start_warning();
					}
				}
				key_state = KEY_STATE_IDLE;
				key_active = 0;
				key_active_usage = 0;
				key_active_is_consumer = false;
			}
			break;
		}

		default:
			key_state = KEY_STATE_IDLE;
			break;
	}
}

/* Overlay after ordinary writes so a key release cannot shorten a flash.
 * Start with a dark interval: BLUE may already be on for the held MENU key.
 * Special modes retain priority; this is main-loop timing, never a delay. */
void task_keyscan_process(void)
{
    uint32_t now_ms;
    task_keyscan_process_core();
    low_bat_blink_poll(app_now_ms());
    upg_err_blink_poll(app_now_ms());
    if (!s_menu_blue_active) return;
    if (udp_ota_session_busy() != 0u || factory_rst_state != FACTORY_RST_IDLE ||
        !combo_key_is_idle() || s_ir_learn_mode != IR_LEARN_MODE_OFF) {
        s_menu_blue_active = false;
        return;
    }
    now_ms = task_keyscan_get_now_ms();
    if (now_ms - s_menu_blue_ts >= MENU_CHECK_BLUE_PHASE_MS) {
        s_menu_blue_ts = now_ms;
        ++s_menu_blue_phase;
    }
    if (s_menu_blue_phase >= 7u) {
        s_menu_blue_active = false;
        if (key_state == KEY_STATE_PRESSED && key_active != TASK_KEYSCAN_TV_POWER &&
            stb_ble_link_active()) task_keyscan_blue_led(true); else task_keyscan_blue_led(false);
    } else if ((s_menu_blue_phase & 1u) != 0u) task_keyscan_blue_led(true); else task_keyscan_blue_led(false);
}
