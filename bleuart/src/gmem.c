#include "gap.h"
#include "gatt.h"
#include "gmem.h"
#include "app_heap.h"
#include "br_timer.h"
#include "br1601x.h"    /* 设备头文件 + core_cm0：__get_PRIMASK / __disable_irq / __set_PRIMASK */

/* 这四个是链接符号，不是普通变量：
 *   Stack_Mem     MCU_STACK 区起点（startup 里 `Stack_Mem SPACE Stack_Size`，1KB）
 *   __initial_sp  MCU_STACK 区末尾（初始 SP）
 *   __heap_base/__heap_limit  C 堆起止
 * 前两个声明成**数组**而不是标量：Stack_Mem 实际是 1KB 的 SPACE，
 * 声明成 uint32_t 会让静态分析按「单个 4 字节对象」判后面 base[i] 越界。 */
extern uint32_t Stack_Mem[];
extern uint32_t __initial_sp[];
extern uint32_t __heap_base;
extern uint32_t __heap_limit;

gatt_chr_t dtss_chr;
peer_t dtss_peer;

uint8_t bleConnectOk;
uint8_t bleSendEn;
uint8_t bleAdvStat;

void initialGmem(void)
{
	bleConnectOk = 0;
	bleSendEn = 0;
	bleAdvStat = 0;
}

/*
 * sdk_timer_get_current_ms() 底层是 BLE 核 28 位半时隙计数（312.5us/格），
 * 换算成毫秒后每 0x05000000 ms（83,886,080 ms，约 23h18m06s）就回绕一次，
 * 不是 32 位毫秒。全工程按 32 位毫秒（约 49.7 天回绕）写超时/心跳，这里把
 * 每次 0x05000000 回绕累加进 s_app_now_ms，对外提供真正的 32 位毫秒时基。
 * 两次调用间隔需小于 0x05000000 ms；主循环/休眠检查均远小于该值。
 * 读取与更新在屏蔽中断下完成，任务与中断并发调用不会丢回绕边沿。
 */
/* BEGIN: extended app_now_ms timebase (tools/test_timebase.py extracts this block) */
#define APP_NOW_RAW_WRAP   0x05000000u

static uint32_t s_app_now_ms;
static uint32_t s_app_now_raw;

uint32_t app_now_ms(void)
{
	uint32_t primask = __get_PRIMASK();
	uint32_t raw;
	uint32_t delta;
	uint32_t now;

	__disable_irq();
	raw = sdk_timer_get_current_ms();
	if (raw >= s_app_now_raw) {
		delta = raw - s_app_now_raw;
	} else {
		delta = (APP_NOW_RAW_WRAP - s_app_now_raw) + raw;
	}
	s_app_now_ms += delta;
	s_app_now_raw = raw;
	now = s_app_now_ms;
	__set_PRIMASK(primask);
	return now;
}
/* END: extended app_now_ms timebase */

/* SRAM 保留区（见 startup_br1601x.s / ble_dtss.sct）32 字节，布局：
 *   [0] 0x2000BBE0 = HardFault magic
 *   [1] 0x2000BBE4 = HardFault CFSR
 *   [2] 0x2000BBE8 = HardFault 故障 PC
 *   [3] 0x2000BBEC = HardFault 故障 LR
 *   [4] 0x2000BBF0 = HardFault 异常帧 SP
 *   [5] 0x2000BBF4 = RC-HS1 握手失败标记（RST_DIAG_HS_ADDR）
 *   [6] 0x2000BBF8 = 复位前运行时长
 *   [7] 0x2000BBFC = 运行时长 magic
 */
#define RST_DIAG_UPTIME_ADDR   0x2000BBF8u
#define RST_DIAG_UPTIME_MAGIC  0x55505449u   /* "UPTI" */

void rst_diag_save_uptime(void)
{
	volatile uint32_t *p = (volatile uint32_t *)RST_DIAG_UPTIME_ADDR;

	p[0] = app_now_ms();
	p[1] = RST_DIAG_UPTIME_MAGIC;   /* 先写值再写 magic，复位打断也能对上 */
}

int rst_diag_take_uptime(uint32_t *out_ms)
{
	volatile uint32_t *p = (volatile uint32_t *)RST_DIAG_UPTIME_ADDR;
	int rc = -1;

	if (p[1] == RST_DIAG_UPTIME_MAGIC) {
		if (out_ms != 0) {
			*out_ms = p[0];
		}
		rc = 0;
	}
	p[1] = 0u;
	p[0] = 0u;
	return rc;
}

/* 栈水位：Reset_Handler 把整块 MCU_STACK 预填充成 0xA5A5A5A5，
 * 这里从栈底向上找第一个被改写的字，栈顶到该处的距离即峰值栈深。 */
#define STACK_FILL_PATTERN  0xA5A5A5A5u

uint32_t stack_region_bytes(void)
{
	return (uint32_t)((uintptr_t)__initial_sp - (uintptr_t)Stack_Mem);
}

uint32_t stack_peak_used(void)
{
	const volatile uint32_t *base = (const volatile uint32_t *)Stack_Mem;
	uint32_t total = stack_region_bytes();
	uint32_t words = total / 4u;
	uint32_t i;

	if (words == 0u) {
		return 0u;
	}
	for (i = 0u; i < words; ++i) {
		if (base[i] != STACK_FILL_PATTERN) {
			break;
		}
	}
	/* i == words：整块仍是填充值 —— 复位路径没做预填充（例如调试器直接跳转），
	 *           报 0 表示"无有效水位"，避免报出假的 0 使用量。
	 * i == 0：栈底已被写坏，这正是「1KB 全部用满」的情形，必须返回 total；
	 *         不能像以前那样把 base[0] 被覆盖当成"无效"而返回 0，
	 *         否则最想抓的栈溢出反而显示成"没数据"。 */
	if (i == words) {
		return 0u;
	}
	return total - i * 4u;
}

uint8_t stack_addr_inside(uint32_t addr)
{
	uint32_t base = (uint32_t)(uintptr_t)Stack_Mem;
	uint32_t top = (uint32_t)(uintptr_t)__initial_sp;

	return (uint8_t)((addr >= base && addr < top) ? 1u : 0u);
}

uint32_t heap_total_bytes(void)
{
	return (uint32_t)((uintptr_t)&__heap_limit - (uintptr_t)&__heap_base);
}

/* 探针只在栈上放指针，靠 app_heap_alloc（内部 brt_malloc，屏蔽中断）拿块再立刻还回，
 * 不占任何静态 RAM —— RW_IRAM1 余量已经是 0。 */
uint8_t heap_can_alloc(uint32_t n)
{
	void *p = app_heap_alloc((size_t)n);

	if (p == 0) {
		return 0U;
	}
	app_heap_free(p);
	return 1U;
}

uint32_t heap_largest_block(void)
{
	static const uint16_t kProbe[] = { 2048U, 1024U, 512U, 256U, 128U, 64U, 32U };
	uint32_t i;

	for (i = 0U; i < (uint32_t)(sizeof(kProbe) / sizeof(kProbe[0])); ++i) {
		if (heap_can_alloc(kProbe[i]) != 0U) {
			return (uint32_t)kProbe[i];
		}
	}
	return 0U;
}
