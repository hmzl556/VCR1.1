#include <string.h>
#include <stdio.h>
#include "cfg_user.h"
#include "br1601x.h"
#include "br_timer.h"
#include "cs_core.h"
#include "co_printf.h"
#include "ble_adv.h"
#include "ble_gap.h"
#include "ble_dtss.h"
#include "gmem.h"
#include "userhard.h"
#include "gpio.h"
#include "app_keyscan.h"
#include "task_ble.h"
#include "ble_hid_kbd.h"
#include "ble_diss.h"
#include "ble_bas.h"
#include "ble_rc_svc.h"
#include "ble_upg_svc.h"    /* 三模通用遥控器升级服务（键值下载） */
#include "rc_key_input.h"
#include "rc_cat1_bridge.h"
#include "rc_protocol.h"
#include "app_rtos.h"
#include "pm_state.h"       /* 电源管理状态机 — 休眠/待机态控制 */
#include "combo_key.h"      /* 组合键管理器（配对/解配）           */
#include "heartbeat.h"      /* 服务器心跳定时器                     */
#include "iwdg.h"           /* IWDG 独立看门狗                     */
#include "rc_hs.h"          /* RC-HS1 绑定握手：复位原因/初始化     */
#include "irc.h"            /* IRC 红外发送驱动                     */
#include "task_keyscan.h"
#include "ir_learn.h"       /* 红外波形学习（TIM3 捕获）            */
#include "bat_adc.h"        /* 充电检测 PB0/CHRG */
#include "FreeRTOS.h"
#include "task.h"

extern char __heap_base;		// 声明外部符号，表示 C 语言堆内存的起始地址，由链接器提供
extern char __heap_limit;		// 声明外部符号，表示 C 语言堆内存的结束地址，由链接器提供

void host_init(void);
void callBakSdkTimer(uint8_t ev, void *arg);
void setSdkTimer(uint16_t ms);
uint8_t myBleStartAdv(void);

// 全局用户配置结构体，包含扫描使能和低功耗时钟类型
user_cfg user_env = {
	.scan_en    = 0,
	.lsc_type   = LSCI_32000HZ,
};

// 蓝牙初始化完成回调，目前未使用参数，预留接口供未来扩展
void host_init_done(void *hdl, void *context, void *arg, uint16_t len)
{
	(void)hdl;
	(void)context;
	(void)arg;
	(void)len;
}

// 初始化 BLE 栈，设置本地蓝牙地址并完成相关初始化
int ble_stack_init(void)
{
	/*
	 * 长按唤醒时 KEYSCAN ISR 反复触发会打断 co_printf → STDOUT
	 * 的 LPUART TX 死等循环导致活锁。此处临时关断，出口恢复。
	 */
	NVIC_DisableIRQ(KEYSCAN_IRQn);

	local_bd_init_from_chip();	// 从芯片读取本地蓝牙地址并初始化相关变量
	cs_init(local_bd);			// 初始化核心模块，传入本地蓝牙地址以完成相关设置
	host_init();				// 初始化主机相关模块，准备好 BLE 栈的运行环境

	NVIC_EnableIRQ(KEYSCAN_IRQn);	/* 恢复按键中断 */
	return 0;					// 返回 0 表示 BLE 栈初始化成功
}

/* One owned SDK timer, including valid slot zero. SDK callbacks run from
 * cs_schedule(), serialized with the BLE task. A generation rejects callbacks
 * already queued when pause deleted their timer. */
static uint8_t s_sdk_timer_paused;
static uint8_t s_sdk_timer_generation;
static uint32_t s_sdk_hdl = BR_TIMER_INVALID_HANDLER;

void callBakSdkTimer(uint8_t ev, void *arg)
{
    (void)arg;
    if (s_sdk_timer_paused || s_sdk_hdl == BR_TIMER_INVALID_HANDLER ||
        ev != s_sdk_timer_generation) return;
    s_sdk_hdl = BR_TIMER_INVALID_HANDLER;
    setSdkTimer(8U);
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
        (void)xTaskIncrementTick();
}

void setSdkTimer(uint16_t ms)
{
    if (s_sdk_timer_paused || s_sdk_hdl != BR_TIMER_INVALID_HANDLER) return;
    ++s_sdk_timer_generation;
    s_sdk_hdl = sdk_timer_add(ms, s_sdk_timer_generation, callBakSdkTimer, NULL);
}

void sdk_timer_pause(void)
{
    uint32_t hdl = s_sdk_hdl;
    s_sdk_timer_paused = 1u;
    s_sdk_hdl = BR_TIMER_INVALID_HANDLER;
    if (hdl != BR_TIMER_INVALID_HANDLER) (void)sdk_timer_del(hdl);
}

void sdk_timer_resume(void)
{
    s_sdk_timer_paused = 0u;
    setSdkTimer(8U);
}

// 初始化 BLE 栈与 GATT/GAP（不启动广播），供 OTA 会话并行 HID 使用
uint8_t ble_stack_init_only(void)
{
	ble_stack_init();			// 初始化 BLE 栈（host_init 初始化 GATT 层）

	// GATT 服务必须在 ble_gap_init() 之前创建，使 peer_recover()
	// 恢复绑定后协议栈能追踪 GATT 变更，向 STB 发送 Service Changed
	ble_device_info_init();		// 初始化设备信息服务
	hid_kbd_init();				// 初始化 HID 键盘服务
	ble_dtss_init();			// 初始化 DTSS 服务
	ble_rc_svc_init();			// 初始化 RC 服务
	ble_upg_svc_init();			// 初始化三模通用遥控器升级服务（键值下载）
	ble_bas_init();				// 初始化 BAS 电池服务

	ble_gap_init();				// GAP 初始化 + peer_recover 绑定恢复
	ble_adv_init();				// 初始化 BLE 广播（不调用 start，避免干扰 OTA）
	rc_key_input_init();		// 初始化遥控按键输入模块
	return 0xa6U;				// 返回状态码 0xa6U 表示 BLE 栈已成功初始化
}

// 启动 BLE 广播并完成相关初始化，返回状态码 0xa6U 表示成功
uint8_t myBleStartAdv(void)
{
	(void)ble_stack_init_only();// 初始化 BLE 栈与 GATT/GAP（不启动广播），供 OTA 会话并行 HID 使用
	ble_adv_start_by_bonding();	// 根据绑定状态选择广播模式
	return 0xa6U;				// 返回状态码 0xa6U 表示 BLE 广播已成功启动
}

static StaticTask_t s_ble_tcb;			// BLE 任务控制块
/* Linker reports 1944 bytes on the existing OTA call chain, before unknown
 * indirect calls/context overhead. Reserve 3KiB rather than the old 2KiB. */
#define BLE_TASK_STACK_WORDS 768u
static StackType_t s_ble_stack[BLE_TASK_STACK_WORDS];

/* BLE 任务栈水位：建任务前整块填 0xA5，运行期从栈底向上找第一个被改写的
 * 字即可得峰值栈深。portSTACK_FILL_BYTE 也是 0xA5，两者不冲突。 */
#define STACK_FILL_PATTERN  0xA5A5A5A5u

uint32_t ble_task_stack_bytes(void)
{
	return (uint32_t)sizeof(s_ble_stack);
}

uint32_t ble_task_stack_peak_used(void)
{
	const volatile uint32_t *base = (const volatile uint32_t *)s_ble_stack;
	uint32_t words = (uint32_t)(sizeof(s_ble_stack) / sizeof(s_ble_stack[0]));
	uint32_t i;

	if (words == 0u || base[0] != STACK_FILL_PATTERN) {
		return 0u;                      /* 未做预填充，水位无效 */
	}
	for (i = 0u; i < words; ++i) {
		if (base[i] != STACK_FILL_PATTERN) {
			break;
		}
	}
	return (uint32_t)(sizeof(s_ble_stack) - i * sizeof(s_ble_stack[0]));
}

// 主函数，程序入口点
int main(void)
{
	delay_n_10us(50U * 100U);	// 上电后延时 50ms，等待电源稳定
	initialGmem();				// 初始化全局内存与变量
	initialGpio();				// 初始化 GPIO，主要是 LED
	bat_charge_init();			// 充电指示初始化（BAT_CHARGE_INDICATOR_ENABLE=0 时为空操作）
	delay_n_10us(2000U * 100U); // 保留新板PA4/PA5切换USART1前的SWD下载窗口
	co_log_init();				// 初始化日志模块，后续可使用 co_printf 输出日志

	/*
	 * 初始化 IWDG 独立看门狗：LSI 32KHz / 256 = 125Hz, 1250 ticks = 10 秒超时。
	 * 休眠期间 LSI 停止，IWDG 随之停止，不会误触发。
	 */

	/*
	 * 复位原因与崩溃现场诊断（必须在清 RMRSTF 之前读）。
	 * CTRLSTS 各 RSTF 位是「或」累积的，只清 RMRSTF 不一定能清掉全部，
	 * 因此这里先读再清，并把本次的值打印出来，用于区分：
	 *   IWDG —— 卡死后被看门狗复位（主循环某处阻塞）
	 *   SFT  —— HardFault_Handler 里的 SYSRESETREQ（真的崩了）
	 *   POR/PIN —— 掉电或外部复位（电源问题，转硬件）
	 */
	{
		uint32_t rst = RCC->CTRLSTS;
		co_printf("[RST ] ctrlsts=0x%08X%s%s%s%s%s\r\n", (unsigned)rst,
		          (rst & RCC_CTRLSTS_IWDGRSTF) ? " IWDG" : "",
		          (rst & RCC_CTRLSTS_WWDGRSTF) ? " WWDG" : "",
		          (rst & RCC_CTRLSTS_SFTRSTF)  ? " SFT"  : "",
		          (rst & RCC_CTRLSTS_PORRSTF)  ? " POR"  : "",
		          (rst & RCC_CTRLSTS_PINRSTF)  ? " PIN"  : "");

		/*
		 * RC-HS1：只有"握手失败引起的软件复位"才算累计失败。
		 * CTRLSTS 的 PINRSTF 在本板上实测恒置（软件复位后仍是 SFT|PIN），
		 * 用「SFT && !(POR|PIN|IWDG)」永远为假，失败计数升不上去，
		 * 握手失败会退化成无限复位环。
		 * 改为复位前写 SRAM 标记（见 gmem.h 的 RST_DIAG_HS_ADDR），
		 * 启动时凭「SFTRSTF 置位 + 标记命中」判定，与 PIN 位无关。
		 * 这样 POR/IWDG/普通软件复位都不会被误计为握手失败。
		 */
		{
			volatile uint32_t *hs = (volatile uint32_t *)RST_DIAG_HS_ADDR;
			uint8_t hs_reset = 0u;

			if ((rst & RCC_CTRLSTS_SFTRSTF) != 0u && *hs == RST_DIAG_HS_MAGIC) {
				hs_reset = 1u;
			}
			*hs = 0u;                       /* 一次性消费，避免下次误判 */
			rc_hs_note_reset(hs_reset);
		}

		/* HardFault_Handler 写在 SRAM 保留区（见 startup_br1601x.s）：
		 *   [0]=magic [1]=CFSR [2]=故障PC [3]=故障LR [4]=异常帧SP */
		{
			volatile uint32_t *crash = (volatile uint32_t *)0x2000BBE0u;
			uint32_t magic = crash[0];

			if (magic == 0xDEADBEEFu) {
				uint32_t cfsr = crash[1];

				co_printf("[RST ] HARDFAULT cfsr=0x%08X pc=0x%08X lr=0x%08X sp=0x%08X\r\n",
				          (unsigned)cfsr, (unsigned)crash[2],
				          (unsigned)crash[3], (unsigned)crash[4]);
				co_printf("[RST ] fault flags:%s%s%s%s%s%s%s%s%s%s\r\n",
				          (cfsr & (1UL << 0))  ? " IACCVIOL"  : "",   /* 取指访问违例  */
				          (cfsr & (1UL << 1))  ? " DACCVIOL"  : "",   /* 取数访问违例  */
				          (cfsr & (1UL << 3))  ? " MUNSTKERR" : "",   /* 异常返回出栈失败 */
				          (cfsr & (1UL << 4))  ? " MSTKERR"   : "",   /* 异常进入压栈失败 */
				          (cfsr & (1UL << 8))  ? " IBUSERR"   : "",   /* 取指总线错误  */
				          (cfsr & (1UL << 9))  ? " PRECISERR" : "",   /* 取数总线错误（精确地址） */
				          (cfsr & (1UL << 10)) ? " IMPRECISERR": "",  /* 取数总线错误（写缓冲延迟） */
				          (cfsr & (1UL << 16)) ? " UNDEFINSTR" : "",  /* 未定义指令    */
				          (cfsr & (1UL << 17)) ? " INVSTATE"   : "",  /* Thumb 状态非法（跳到奇地址） */
				          (cfsr & (1UL << 24)) ? " UNALIGNED"  : ""); /* 非对齐访问    */
				/* 注意：这里**不能**打 stack peak。Reset_Handler 刚把栈重新预填充过，
				 * 此刻读到的是"本次启动"的水位，而崩溃发生在**上一次启动**，两者无关。
				 * 运行期栈峰值看 [MEM ] 那条周期报告。 */
				/* 栈内 PC 且栈水位接近上限 ⇒ 栈溢出；IACCVIOL/IBUSERR 指到数据区
				 * ⇒ 函数指针野跳。两条线索配合 CFSR 才能定向。 */
				if (stack_addr_inside(crash[2]) != 0u) {
					co_printf("[RST ] pc is inside MCU_STACK -> 栈被踩坏或函数指针野跳\r\n");
				}
			}
			/* 无论是否命中都清掉，避免下次上电误报上一次的现场 */
			crash[0] = 0u;
		}

		/* 复位前运行时长：用于判断复位点是否因改动而移动 */
		{
			uint32_t up_ms = 0u;

			if (rst_diag_take_uptime(&up_ms) == 0) {
				co_printf("[RST ] last uptime=%u ms\r\n", (unsigned)up_ms);
			}
		}
	}

	RCC->CTRLSTS |= RCC_CTRLSTS_RMRSTF;        /* 清除残留复位标志          */
	IWDG_WriteConfig(IWDG_WRITE_ENABLE);
	IWDG_SetPrescalerDiv(IWDG_PRESCALER_DIV256);
	IWDG_CntReload(1250U);                     /* 10 秒超时                 */
	IWDG_ReloadKey();
	IWDG_Enable();

	co_printf("\r\n\r\nInitialization complete, starting FreeRTOS...\r\n");
	co_printf("[BR REMOTE] SW version: %s\r\n", RC_READ_VAL_DEVICE_SW_VERSION);
	co_printf("C heap %u bytes\r\n", (unsigned)((uintptr_t)&__heap_limit - (uintptr_t)&__heap_base));

	ble_keyscan_init();			// 初始化按键扫描模块
	irc_init();				// 初始化 IRC 红外发送
	ir_learn_init(task_keyscan_ir_learn_result);	// 初始化红外学习（PB5 = TIM3_CH2）
	rc_cat1_init();				// 初始化 Cat.1 模块
	rc_hs_init();				// 绑定握手算法层（XTEA/密钥/nonce）
	rc_hs_seed(app_now_ms() ^ 0x52434853u);	// 种子：开机毫秒 + 固定盐（rc_hs 内部再扩展）
	app_rtos_init();			// 初始化 RTOS

	pm_state_init();			// 初始化电源管理状态机
	combo_key_init();			// 初始化组合键管理器
	heartbeat_init();			// 初始化服务器心跳定时器

	memset(s_ble_stack, 0xA5, sizeof(s_ble_stack));   /* 栈水位基线 */
	(void)xTaskCreateStatic(task_ble_entry, "ble", BLE_TASK_STACK_WORDS, NULL, 3, s_ble_stack, &s_ble_tcb);	vTaskStartScheduler();		// 启动 FreeRTOS 调度器

	for (;;) {
	}
}
