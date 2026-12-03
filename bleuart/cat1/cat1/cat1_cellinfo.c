/**
 * @file cat1_cellinfo.c
 * @brief 基站定位信息采集（AT+ECBCINFO），供 Tag0x01 / Tag0x0A 追加位置字段。
 *
 * 设计要点：
 *  - 不缓存采集结果：append() 直接解析 cat1_skt_udp_last_rsp() 原文写入 TLV，
 *    零新增静态 RAM、零堆申请；
 *  - 不推进 AT 事务：由 rc_cat1_poll_core() 的 cat1_modem_step() 推进，
 *    本模块只在 step 之前发起、之后收结果；
 *  - 采集失败按规范填 0，保证 Tag Length 恒定。
 */
#include "cat1_cellinfo.h"
#include "cat1_udp_config.h"
#include "br_timer.h"
#include "co_printf.h"

#include <stdlib.h>
#include <string.h>

/** 服务小区应答行前缀 */
static const char s_sc_pref[] = "+ECBCINFOSC:";

/** REQUESTED / RUNNING 状态下的最长等待，比 AT 总超时多留收尾余量 */
#define CELLINFO_GIVEUP_EXTRA_MS   2000u

/**
 * 已采样本的复用窗口（毫秒）。
 * 同一轮里 Tag0x01 与 Tag0x0A 可能都要定位字段，共用一份样本可避免
 * 连续两次 8 s 采集；超过该窗口则视为陈旧，重新采集。
 */
#define CELLINFO_REUSE_MS          3000u

static cat1_cellinfo_state_t s_state;
static uint32_t              s_req_ms;   /**< request() 时刻 */
static uint32_t              s_cmd_ms;   /**< AT 发出时刻 */
static uint32_t              s_done_ms;  /**< 采集结束时刻 */

/* ---------------------------------------------------------------- 状态查询 */

cat1_cellinfo_state_t cat1_cellinfo_state(void)
{
	return s_state;
}

uint8_t cat1_cellinfo_busy(void)
{
	return (s_state == CAT1_CELLINFO_REQUESTED
	        || s_state == CAT1_CELLINFO_RUNNING) ? 1u : 0u;
}

/* ---------------------------------------------------------------- 状态推进 */

void cat1_cellinfo_request(void)
{
	uint32_t now;

	if (s_state == CAT1_CELLINFO_REQUESTED || s_state == CAT1_CELLINFO_RUNNING) {
		return;     /* 已有请求在进行 */
	}
	now = sdk_timer_get_current_ms();
	if ((s_state == CAT1_CELLINFO_DONE_OK || s_state == CAT1_CELLINFO_DONE_FAIL)
	    && (uint32_t)(now - s_done_ms) < CELLINFO_REUSE_MS) {
		return;     /* 刚采到的样本，直接复用 */
	}
	s_state = CAT1_CELLINFO_REQUESTED;
	s_req_ms = now;
}

void cat1_cellinfo_poll(void)
{
	uint32_t now;

	switch (s_state) {
	case CAT1_CELLINFO_REQUESTED:
		now = sdk_timer_get_current_ms();
		if ((uint32_t)(now - s_req_ms) >=
		    (CAT1_CELLINFO_AT_WAIT_MS + CELLINFO_GIVEUP_EXTRA_MS)) {
			co_printf("[CELL] request timeout, give up\r\n");
			s_done_ms = now;
			s_state = CAT1_CELLINFO_DONE_FAIL;
			return;
		}
		if (cat1_modem_is_busy() != 0u) {
			return;
		}
		if (cat1_skt_udp_at_cmd("AT+ECBCINFO=0,8,0,1,0", 1u, 0u,
		                        CAT1_CELLINFO_AT_WAIT_MS) == 0) {
			s_cmd_ms = now;
			s_state = CAT1_CELLINFO_RUNNING;
			co_printf("[CELL] AT+ECBCINFO issued\r\n");
		}
		return;

	case CAT1_CELLINFO_RUNNING:
		now = sdk_timer_get_current_ms();
		if ((uint32_t)(now - s_cmd_ms) >=
		    (CAT1_CELLINFO_AT_WAIT_MS + CELLINFO_GIVEUP_EXTRA_MS)) {
			co_printf("[CELL] AT stuck, force fail\r\n");
			cat1_skt_udp_force_fail_active();
			s_done_ms = now;
			s_state = CAT1_CELLINFO_DONE_FAIL;
		}
		return;

	default:
		return;
	}
}

void cat1_cellinfo_on_result(cat1_modem_result_t mr)
{
	const char *rsp;
	uint8_t ok;

	if (s_state != CAT1_CELLINFO_RUNNING) {
		return;
	}
	if (mr == CAT1_MODEM_BUSY || mr == CAT1_MODEM_IDLE) {
		return;
	}

	ok = (mr == CAT1_MODEM_OK) ? 1u : 0u;
	rsp = cat1_skt_udp_last_rsp();
	/* allow_error=1 时 ERROR 也返回 OK，需自查应答文本 */
	if (ok != 0u && (rsp == NULL || strstr(rsp, "ERROR") != NULL
	                 || strstr(rsp, s_sc_pref) == NULL)) {
		ok = 0u;
	}

	s_done_ms = sdk_timer_get_current_ms();
	s_state = (ok != 0u) ? CAT1_CELLINFO_DONE_OK : CAT1_CELLINFO_DONE_FAIL;

#if CAT1_UDP_TXRX_LOG_ENABLE
	if (rsp != NULL) {
		co_printf("[CELL] mr=%u rsp: %s\r\n", (unsigned)mr, rsp);
	}
#else
	(void)rsp;
#endif
	if (ok == 0u) {
		co_printf("[CELL] collect fail mr=%u\r\n", (unsigned)mr);
	}
}

void cat1_cellinfo_reset(void)
{
	if (s_state == CAT1_CELLINFO_RUNNING) {
		cat1_skt_udp_force_fail_active();
	}
	s_state = CAT1_CELLINFO_IDLE;
	s_req_ms = 0u;
	s_cmd_ms = 0u;
	s_done_ms = 0u;
}

/* ---------------------------------------------------------------- 解析工具 */

/**
 * @brief 取下一个逗号分隔字段（去引号、去前导空白）
 * @return 字段长度；行尾或参数非法返回 -1
 */
static int cell_field(const char **pp, char *out, uint8_t cap)
{
	const char *p;
	uint8_t n = 0u;

	if (pp == NULL || *pp == NULL || out == NULL || cap < 2u) {
		return -1;
	}
	p = *pp;
	while (*p == ' ' || *p == '\t') {
		p++;
	}
	if (*p == '\0' || *p == '\r' || *p == '\n') {
		return -1;
	}

	if (*p == '"') {
		p++;
		while (*p != '\0' && *p != '"' && *p != '\r' && *p != '\n') {
			if (n + 1u < cap) {
				out[n++] = *p;
			}
			p++;
		}
		if (*p == '"') {
			p++;
		}
	} else {
		while (*p != '\0' && *p != ',' && *p != '\r' && *p != '\n') {
			if (n + 1u < cap) {
				out[n++] = *p;
			}
			p++;
		}
	}
	out[n] = '\0';

	while (*p != '\0' && *p != ',' && *p != '\r' && *p != '\n') {
		p++;
	}
	if (*p == ',') {
		p++;
	}
	*pp = p;
	return (int)n;
}

/** @brief 是否为 1..max 位十六进制串 */
static int cell_hex_ok(const char *s, uint8_t n, uint8_t max)
{
	uint8_t i;

	if (n == 0u || n > max) {
		return 0;
	}
	for (i = 0u; i < n; i++) {
		char c = s[i];

		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')
		      || (c >= 'a' && c <= 'f'))) {
			return 0;
		}
	}
	return 1;
}

/** @brief 是否为纯十进制数字串 */
static int cell_dec_ok(const char *s, uint8_t n)
{
	uint8_t i;

	if (n == 0u) {
		return 0;
	}
	for (i = 0u; i < n; i++) {
		if (s[i] < '0' || s[i] > '9') {
			return 0;
		}
	}
	return 1;
}

/**
 * @brief 定宽左补字符 '0' 写入
 * @param hex 1 = 按十六进制处理，小写转大写
 */
static void cell_put_padded(uint8_t *dst, uint8_t width, const char *src,
                            uint8_t n, uint8_t hex)
{
	uint8_t pad;
	uint8_t i;

	if (n > width) {
		n = width;
	}
	pad = (uint8_t)(width - n);
	memset(dst, '0', pad);
	for (i = 0u; i < n; i++) {
		char c = src[i];

		if (hex != 0u && c >= 'a' && c <= 'f') {
			c = (char)(c - 'a' + 'A');
		}
		dst[pad + i] = (uint8_t)c;
	}
}

/* ---------------------------------------------------------------- 组帧输出 */

/** @brief 写入 8 个无效值（全 0），保证 Length 恒定 */
static void cell_write_zero(uint8_t *value, uint16_t *len, uint8_t first_id)
{
	static const char z3[3] = { '0', '0', '0' };
	static const char z2[2] = { '0', '0' };
	static const char z4[4] = { '0', '0', '0', '0' };
	static const char z8[8] = { '0', '0', '0', '0', '0', '0', '0', '0' };
	uint16_t pos = *len;

	value[pos++] = (uint8_t)(first_id + 0u);
	memcpy(&value[pos], z3, 3u);
	pos = (uint16_t)(pos + 3u);

	value[pos++] = (uint8_t)(first_id + 1u);
	memcpy(&value[pos], z2, 2u);
	pos = (uint16_t)(pos + 2u);

	value[pos++] = (uint8_t)(first_id + 2u);
	memcpy(&value[pos], z4, 4u);
	pos = (uint16_t)(pos + 4u);

	value[pos++] = (uint8_t)(first_id + 3u);
	memcpy(&value[pos], z8, 8u);
	pos = (uint16_t)(pos + 8u);

	value[pos++] = (uint8_t)(first_id + 4u);   /* earfcn 3B */
	value[pos++] = 0u;
	value[pos++] = 0u;
	value[pos++] = 0u;

	value[pos++] = (uint8_t)(first_id + 5u);   /* pci 2B */
	value[pos++] = 0u;
	value[pos++] = 0u;

	value[pos++] = (uint8_t)(first_id + 6u);   /* rsrp 2B */
	value[pos++] = 0u;
	value[pos++] = 0u;

	value[pos++] = (uint8_t)(first_id + 7u);   /* rsrq 1B */
	value[pos++] = 0u;

	*len = pos;
}

/**
 * @brief 解析应答原文并按协议顺序写入真实值
 * @return 0 成功；-1 解析或校验失败（此时 *len 未改动）
 */
static int cell_write_real(uint8_t *value, uint16_t *len, uint8_t first_id)
{
	const char *q = cat1_skt_udp_last_rsp();
	char mcc[4];
	char mnc[3];
	char cid[9];
	char tac[5];
	char num[12];
	uint8_t n;
	uint32_t earfcn;
	uint32_t pci;
	long rsrp;
	long rsrq;
	uint16_t pos;

	if (q == NULL) {
		return -1;
	}
	q = strstr(q, s_sc_pref);
	if (q == NULL) {
		return -1;
	}
	/* "ERROR" 同时覆盖 "+CME ERROR:" */
	if (strstr(q, "ERROR") != NULL) {
		return -1;
	}
	q += (sizeof(s_sc_pref) - 1u);

	/* 1 earfcn：0~262143 */
	if (cell_field(&q, num, (uint8_t)sizeof(num)) <= 0
	    || !cell_dec_ok(num, (uint8_t)strlen(num))) {
		return -1;
	}
	earfcn = (uint32_t)strtoul(num, NULL, 10);
	if (earfcn > 262143ul) {
		return -1;
	}

	/* 2 pci：0~503 */
	if (cell_field(&q, num, (uint8_t)sizeof(num)) <= 0
	    || !cell_dec_ok(num, (uint8_t)strlen(num))) {
		return -1;
	}
	pci = (uint32_t)strtoul(num, NULL, 10);
	if (pci > 503ul) {
		return -1;
	}

	/* 3 rsrp：-156 ~ -44 */
	if (cell_field(&q, num, (uint8_t)sizeof(num)) <= 0) {
		return -1;
	}
	rsrp = strtol(num, NULL, 10);
	if (rsrp < -156l || rsrp > -44l) {
		return -1;
	}

	/* 4 rsrq：-34 ~ 25 */
	if (cell_field(&q, num, (uint8_t)sizeof(num)) <= 0) {
		return -1;
	}
	rsrq = strtol(num, NULL, 10);
	if (rsrq < -34l || rsrq > 25l) {
		return -1;
	}

	/* 5 mcc：定长 3 位十进制 */
	n = (uint8_t)cell_field(&q, mcc, (uint8_t)sizeof(mcc));
	if (n != 3u || !cell_dec_ok(mcc, n)) {
		return -1;
	}

	/* 6 mnc：1~2 位十进制，左补 0 到 2 位 */
	n = (uint8_t)cell_field(&q, mnc, (uint8_t)sizeof(mnc));
	if (n < 1u || n > 2u || !cell_dec_ok(mnc, n)) {
		return -1;
	}

	/* 7 cellid：1~8 位十六进制，左补 0 到 8 位 */
	n = (uint8_t)cell_field(&q, cid, (uint8_t)sizeof(cid));
	if (!cell_hex_ok(cid, n, 8u)) {
		return -1;
	}

	/* 8 tac：1~4 位十六进制，左补 0 到 4 位 */
	n = (uint8_t)cell_field(&q, tac, (uint8_t)sizeof(tac));
	if (!cell_hex_ok(tac, n, 4u)) {
		return -1;
	}

	/* ---- 校验全部通过，按协议顺序写出 ---- */
	pos = *len;

	value[pos++] = (uint8_t)(first_id + 0u);              /* mcc 3B */
	cell_put_padded(&value[pos], 3u, mcc, 3u, 0u);
	pos = (uint16_t)(pos + 3u);

	value[pos++] = (uint8_t)(first_id + 1u);              /* mnc 2B */
	cell_put_padded(&value[pos], 2u, mnc, (uint8_t)strlen(mnc), 0u);
	pos = (uint16_t)(pos + 2u);

	value[pos++] = (uint8_t)(first_id + 2u);              /* tac 4B */
	cell_put_padded(&value[pos], 4u, tac, (uint8_t)strlen(tac), 1u);
	pos = (uint16_t)(pos + 4u);

	value[pos++] = (uint8_t)(first_id + 3u);              /* cellid 8B */
	cell_put_padded(&value[pos], 8u, cid, (uint8_t)strlen(cid), 1u);
	pos = (uint16_t)(pos + 8u);

	value[pos++] = (uint8_t)(first_id + 4u);              /* earfcn 3B 大端 */
	value[pos++] = (uint8_t)((earfcn >> 16) & 0xFFu);
	value[pos++] = (uint8_t)((earfcn >> 8) & 0xFFu);
	value[pos++] = (uint8_t)(earfcn & 0xFFu);

	value[pos++] = (uint8_t)(first_id + 5u);              /* pci 2B 大端 */
	value[pos++] = (uint8_t)((pci >> 8) & 0xFFu);
	value[pos++] = (uint8_t)(pci & 0xFFu);

	value[pos++] = (uint8_t)(first_id + 6u);              /* rsrp 2B 补码 */
	value[pos++] = (uint8_t)(((uint16_t)(int16_t)rsrp >> 8) & 0xFFu);
	value[pos++] = (uint8_t)((uint16_t)(int16_t)rsrp & 0xFFu);

	value[pos++] = (uint8_t)(first_id + 7u);              /* rsrq 1B 补码 */
	value[pos++] = (uint8_t)((int8_t)rsrq);

	*len = pos;
	return 0;
}

int cat1_cellinfo_append(uint8_t *value, uint16_t *len, uint16_t max_len,
                         uint8_t first_data_id)
{
	uint16_t start;

	if (value == NULL || len == NULL) {
		return -1;
	}
	if ((uint16_t)(*len + CAT1_CELLINFO_TOTAL_LEN) > max_len) {
		return -1;
	}
	start = *len;
	if (s_state == CAT1_CELLINFO_DONE_OK
	    && cell_write_real(value, len, first_data_id) == 0) {
		return 0;
	}
	*len = start;
	cell_write_zero(value, len, first_data_id);
	return 0;
}
