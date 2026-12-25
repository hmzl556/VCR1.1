#ifndef _GMEM_H_
#define _GMEM_H_

#include "gap.h"
#include "gatt.h"
#include <stdint.h>

extern gatt_chr_t dtss_chr;
extern peer_t dtss_peer;

extern uint8_t bleConnectOk;
extern uint8_t bleSendEn;
extern uint8_t bleAdvStat;

/**
 * 全系统统一 32 位毫秒时基（约 49.7 天回绕，无符号差值回绕安全）。
 * gmem.c 把 sdk_timer_get_current_ms() 的 28 位半时隙时钟（约 23.3 小时回绕）
 * 累加扩展成 32 位毫秒；超过 23.3 小时的计时一律用本函数，不要直接调用
 * sdk_timer_get_current_ms()。
 */
uint32_t app_now_ms(void);

/**
 * 复位前运行时长诊断（跨复位保留，用于定位复位时刻）。
 * 见 gmem.c 里 SRAM 保留区（0x2000BBE0 起 32B）的布局表。
 * PIN/IWDG/SFT 复位不清 SRAM，可读回；POR/待机唤醒会丢失，靠 magic 判别。
 */
void rst_diag_save_uptime(void);

/* SRAM 保留区 crash[5]（0x2000BBF4）：RC-HS1 握手失败软件复位标记。
 *
 * 原来的判据是「SFTRSTF 置位 && (POR|PIN|IWDG) 全清」，但本板上 CTRLSTS 的
 * PINRSTF 实测恒置（即便 NVIC_SystemReset 之后仍是 0x28 = SFT|PIN），
 * 该条件永远为假 → 握手失败次数升不上去、永远走 RESET 而到不了 LOCK。
 *
 * 改为：复位前写这个标记，启动时凭「SFTRSTF 置位 + 标记命中」判定，
 * 与 PIN 位无关。标记一次性消费；POR 时 SRAM 内容不定，但因为要求 SFTRSTF
 * 也置位，误判窗口极小。 */
#define RST_DIAG_HS_ADDR    0x2000BBF4u
#define RST_DIAG_HS_MAGIC   0x48464149u   /* "HFAI" */

/** [MEM ] 内存占用周期报告 —— 调试开关，量产改 0 */
#define MEM_REPORT_ENABLE   1

/**
 * @brief  取走上次复位前的运行时长并清除记录
 * @param  out_ms 输出毫秒数
 * @return 0=有有效记录; -1=无记录（首次上电或已取过）
 */
int rst_diag_take_uptime(uint32_t *out_ms);

/** MCU_STACK 区域总字节数（由链接符号算出，与 startup 的 Stack_Size 自洽） */
uint32_t stack_region_bytes(void);

/**
 * @brief  主栈（MCU_STACK）自本次复位以来的峰值占用
 * @return 已用字节数；0 表示无有效水位（复位路径未做 0xA5 预填充）
 * @note   依赖 startup_br1601x.s 的 Reset_Handler 预填充，用于判断 1KB 主栈是否够用。
 */
uint32_t stack_peak_used(void);

/**
 * @brief  该地址是否落在主栈 MCU_STACK 区间内
 * @note   崩溃 PC 落在栈区，说明栈被踩坏或函数指针野跳到了栈上。
 */
uint8_t stack_addr_inside(uint32_t addr);

/**
 * @brief  C 堆总容量（字节）
 * @note   应用与 BLE 协议栈共用这块堆，已实测不能压小。
 */
uint32_t heap_total_bytes(void);

/**
 * @brief  探一次「现在还能不能连续拿到 n 字节」，探完立刻释放
 * @return 1=能拿到; 0=拿不到
 * @note   语音发送热路径用它做提交前的堆保护：8KB 堆同时喂 125 帧/s 的 BLE 通知
 *         （SDK 每帧约 112B）和 CAT1 组帧（608B）会被榨干，SDK 自己就会打
 *         "malloc fail"（2026-12-16 实测连打一串）。宁可语音丢帧也不要把堆用光。
 */
uint8_t heap_can_alloc(uint32_t n);

/**
 * @brief  当前最大可分配档位（2048/1024/512/…/32/0），只用于诊断打印
 * @note   阶梯逐档试 malloc+free，不要在热路径每帧调用。
 */
uint32_t heap_largest_block(void);

void initialGmem(void);

#endif /* _GMEM_H_ */
