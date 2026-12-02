#include "gap.h"
#include "gatt.h"
#include "gmem.h"
#include "br_timer.h"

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

uint32_t app_now_ms(void)
{
	return sdk_timer_get_current_ms();
}

/* SRAM 保留区（见 startup_br1601x.s / ble_dtss.sct）：
 * [0]=magic [1]=reason [2]=pc 由 HardFault 使用，以下 2 个字归本诊断。 */
#define RST_DIAG_UPTIME_ADDR   0x2000BBECu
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
