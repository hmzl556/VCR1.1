#include "task_ble.h"
#include "cs_core.h"
#include "gmem.h"
#include "userhard.h"
#include "ble_adv.h"
#include "ble_gap.h"
#include "task_keyscan.h"
#include "app_keyscan.h"    /* app_keyscan_read_key_id — WDT 测试 */
#include "task_voice.h"
#include "app_rtos.h"
#include "rc_cat1_bridge.h"
#include "cat1_skt_udp.h"
#include "co_printf.h"
#include "pm_state.h"       /* 电源管理状态机 — 空闲超时检查 */
#include "iwdg.h"            /* IWDG 独立看门狗 — 喂狗            */
#include "exti.h"            /* EXTI_ClrITPendBit — 清中断挂起位   */
#include "udp_ota.h"
#include "ir_wave_store.h" /* 学习键值加载（须在 BLE 栈/Qflash 就绪后） */
#include "heartbeat.h"      /* 服务器心跳 — 工作/待机循环检查 */
#include "ble_bas.h"
#include "upg_proto.h"      /* 键值下载协议状态机（独占会话内运行） */
#include "bat_adc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "pwr.h"            /* PWR_EnterSTANDBYMode */

extern uint8_t myBleStartAdv(void);     // 声明外部函数，启动 BLE 广播并完成相关初始化
extern void setSdkTimer(uint16_t ms);   // 声明外部函数，设置 SDK 定时器，单位为毫秒
extern volatile uint16_t key_receive;

/* ===================== 天线匹配专用固件 =====================
 * 本分支固件只做三件事：
 *   1. 保持 BLE 不可连接广播（20ms，永不停止）
 *   2. 按键只点亮 LED1（红灯），不发红外/HID、不上报
 *   3. 每 10s 打一行心跳日志，并喂 10s 看门狗
 * 4G 模组只由 main() 的 initialGpio() 上电（PB2=LTE_EN），此后
 * MCU 不发任何 AT，也不调用 rc_cat1_poll()/pm_state_process()。
 * ========================================================== */

extern void STDOUT(uint8_t *buf, uint32_t dlen);   /* co_printf.c：LPUART 直发 */

#define ANT_ALIVE_LOG_MS   10000u

static uint8_t  s_ant_key_led;      /* LED1 当前是否点亮 */
static uint32_t s_ant_log_ms;       /* 上次心跳日志时刻 */

/* co_printf 已全局关闭（CO_PRINTF_ENABLE=0），心跳行走 STDOUT 直发 */
static void ant_put(const char *s)
{
	uint32_t n = 0u;

	while (s[n] != '\0') n++;
	if (n != 0u) STDOUT((uint8_t *)s, n);
}

static void ant_put_u32(uint32_t v)
{
	char buf[10];
	uint8_t i = 0u;

	if (v == 0u) {
		ant_put("0");
		return;
	}
	while (v != 0u && i < (uint8_t)sizeof(buf)) {
		buf[i++] = (char)('0' + (v % 10u));
		v /= 10u;
	}
	while (i > 0u) {
		char c = buf[--i];
		STDOUT((uint8_t *)&c, 1u);
	}
}

/* 按键只点灯：按下亮 LED1，全部松开灭。不发码、不组合键、不上报。 */
static void ant_key_led_poll(void)
{
	uint8_t down = app_keyscan_any_pressed() ? 1u : 0u;

	if (down != 0u && s_ant_key_led == 0u) {
		SETLED1;
		s_ant_key_led = 1u;
	} else if (down == 0u && s_ant_key_led != 0u) {
		CLRLED1;
		s_ant_key_led = 0u;
	}
}

/* 每 10s 一行：运行秒数 + 广播是否在播 + 按键状态 */
static void ant_alive_log_poll(void)
{
	uint32_t now = app_now_ms();

	if ((uint32_t)(now - s_ant_log_ms) < ANT_ALIVE_LOG_MS) return;
	s_ant_log_ms = now;
	ant_put("\r\n[ANT] alive ");
	ant_put_u32(now / 1000u);
	ant_put("s adv=");
	ant_put((bleAdvStat == 0xa6U) ? "1" : "0");
	ant_put(" key=");
	ant_put((s_ant_key_led != 0u) ? "1" : "0");
}

void task_ble_entry(void *pvParameters)
{
	(void)pvParameters;

	SETLED2;                     /* 蓝灯常亮：天线匹配固件运行中 */
	s_ant_log_ms = app_now_ms();

	for (;;) {
		if (bleAdvStat != 0xa6U) {
			bleAdvStat = myBleStartAdv();   /* 栈初始化 + 不可连接广播 */
			cs_schedule();
		}

		cs_schedule();                          /* 推进 BLE 栈 */
		ble_gap_process_disconnect_pending();   /* 断连恢复广播（正常不会有连接） */
		ant_key_led_poll();
		ant_alive_log_poll();

		/* 8ms 软定时器同时驱动 FreeRTOS tick，必须持续续期 */
		setSdkTimer(8U);
		IWDG_ReloadKey();                       /* 10s 看门狗 */
		taskYIELD();
	}
}
