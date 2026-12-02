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
 * 这里用 crash[3]=uptime、crash[4]=magic。
 * PIN/IWDG/SFT 复位不清 SRAM，可读回；POR/待机唤醒会丢失，靠 magic 判别。
 */
void rst_diag_save_uptime(void);

/**
 * @brief  取走上次复位前的运行时长并清除记录
 * @param  out_ms 输出毫秒数
 * @return 0=有有效记录; -1=无记录（首次上电或已取过）
 */
int rst_diag_take_uptime(uint32_t *out_ms);

void initialGmem(void);

#endif /* _GMEM_H_ */
