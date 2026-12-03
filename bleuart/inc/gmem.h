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

/** 全系统统一毫秒时基（sdk_timer，单调递增） */
uint32_t app_now_ms(void);

/**
 * 复位前运行时长诊断（跨复位保留，用于定位复位时刻）。
 * SRAM 保留区 0x2000BBE0 共 32B，crash[0..2] 归 HardFault，
 * 这里用 crash[3]=uptime、crash[4]=magic，crash[5] 归握手失败标记。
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

/**
 * @brief  取走上次复位前的运行时长并清除记录
 * @param  out_ms 输出毫秒数
 * @return 0=有有效记录; -1=无记录（首次上电或已取过）
 */
int rst_diag_take_uptime(uint32_t *out_ms);

void initialGmem(void);

#endif /* _GMEM_H_ */
