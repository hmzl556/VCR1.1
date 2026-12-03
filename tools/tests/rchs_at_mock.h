/*
 * rchs_at_mock.h -- RC-HS1 握手流程测试用的 AT/USART1 模拟
 *
 * 用法：测试文件先 #include "rc_hs.c" 与 "cat1_skt_udp.c"，再 include 本文件。
 * 覆盖：AT（波特率探测）、AT+CSCON=1、AT+RCHS=<idx>,<nonce>
 * rchs_mode: 0=正确应答 1=ERROR 2=不回（超时） 3=错答案
 */
#ifndef RCHS_AT_MOCK_H
#define RCHS_AT_MOCK_H

#include <stdio.h>
#include <string.h>

static char     s_rx[256];
static unsigned s_rx_pos;
static unsigned s_rx_len;
static uint32_t s_rx_due;
static unsigned s_rchs_sent;
static unsigned s_rchs_mode;
static uint8_t  s_rchs_nonce_last[8];
static uint8_t  s_rchs_nonce_seen[8][8];   /* 最近 8 个 nonce，用于"不重复"断言 */
static unsigned s_rchs_nonce_cnt;

volatile uint16_t USART1_CAT1_RX_HEAD;
volatile uint16_t USART1_CAT1_RX_TAIL;

static void rchs_mock_response(const char *s)
{
    size_t n = strlen(s);

    assert(n < sizeof(s_rx));
    memcpy(s_rx, s, n);
    s_rx_pos = 0u;
    s_rx_len = (unsigned)n;
    s_rx_due = now_ms + 5u;
}

uint8_t USART1_CAT1_RxPop(uint8_t *b)
{
    if ((int32_t)(now_ms - s_rx_due) < 0 || s_rx_pos == s_rx_len) {
        return 0u;
    }
    *b = (uint8_t)s_rx[s_rx_pos++];
    return 1u;
}

void USART1_CAT1_RxFlush(void)
{
    s_rx_pos = 0u;
    s_rx_len = 0u;
}

void USART1_CAT1_RxSync(void) {}
uint32_t USART1_CAT1_RxDropCount(void) { return 0u; }
int USART1_CAT1_SetBaudrate(uint32_t b) { (void)b; return 0; }
int cat1_time_sync_from_cclk_rsp(const char *s) { (void)s; return 0; }

static void rchs_mock_record_nonce(const uint8_t n[8])
{
    unsigned i;

    for (i = 0u; i < s_rchs_nonce_cnt; i++) {
        assert(memcmp(s_rchs_nonce_seen[i], n, 8u) != 0);   /* 每次重试必须换 nonce */
    }
    if (s_rchs_nonce_cnt < 8u) {
        memcpy(s_rchs_nonce_seen[s_rchs_nonce_cnt], n, 8u);
        s_rchs_nonce_cnt++;
    }
    memcpy(s_rchs_nonce_last, n, 8u);
}

static void rchs_mock_on_at(const char *cmd)
{
    if (strcmp(cmd, "AT") == 0) {
        rchs_mock_response("OK\r\n");
        return;
    }
    if (strcmp(cmd, "AT+CSCON=1") == 0) {
        rchs_mock_response("OK\r\n");
        return;
    }
    if (strcmp(cmd, "ATE0") == 0) {          /* CSCON 之后关回显 */
        rchs_mock_response("OK\r\n");
        return;
    }
    if (strncmp(cmd, "AT+RCHS=", 8) == 0) {
        uint8_t nonce[8];
        uint8_t resp[8];
        char    hex[17];
        char    line[40];

        assert((unsigned)(cmd[8] - '0') == (unsigned)RCHS_KEY_ID);   /* idx 必须是本机号 */
        assert(rc_hs_hex_decode(cmd + 10, nonce, sizeof(nonce)) == 8);
        rchs_mock_record_nonce(nonce);
        s_rchs_sent++;

        if (s_rchs_mode == 2u) {                 /* 不回：等超时 */
            s_rx_pos = s_rx_len = 0u;
            return;
        }
        if (s_rchs_mode == 1u) {                 /* ERROR */
            rchs_mock_response("ERROR\r\n");
            return;
        }
        assert(rc_hs_response((uint8_t)RCHS_KEY_ID, nonce, resp) == 1u);
        if (s_rchs_mode == 3u) {
            resp[0] ^= 0xFFu;                    /* 错答案 */
        }
        rc_hs_hex_encode(resp, RCHS_RESP_LEN, hex);
        snprintf(line, sizeof(line), "+RCHS: %s\r\nOK\r\n", hex);
        rchs_mock_response(line);
        return;
    }
    assert(!"unexpected AT command");
}

void usart1_at_send(char *s, unsigned n)
{
    (void)n;
    rchs_mock_on_at(s);
}

int usart1_at_send_pump(char *s, unsigned n, void (*fn)(void))
{
    (void)fn;
    rchs_mock_on_at(s);
    return 0;
}

/** 复位到"CSCON 之前"，跳过波特率同步（本测试只关心握手） */
static void rchs_mock_reset(void)
{
    now_ms = 5000u;
    cat1_skt_udp_setup_reset();
    s_baud_phase = BAUD_SYNC_DONE;
    s_setup_phase = SETUP_PHASE_IDLE;
    s_rx_pos = s_rx_len = 0u;
    s_rchs_sent = 0u;
    s_rchs_nonce_cnt = 0u;
    rc_hs_init();
    rc_hs_seed(0x12345678u);
}

/** 驱动 setup 状态机；到达 CEREG（握手通过）或失败/AUTH_FAIL 即返回 */
static int rchs_mock_run(unsigned max_ms)
{
    unsigned t;
    int rc = CAT1_SETUP_BUSY;

    for (t = 0u; t < max_ms; t++) {
        rc = cat1_skt_udp_setup_step();
        if (rc != CAT1_SETUP_BUSY) {
            return rc;
        }
        if (s_setup_phase == SETUP_PHASE_CEREG) {
            return CAT1_SETUP_BUSY;      /* 握手通过，后续诊断流程不在本测试范围 */
        }
        now_ms++;
    }
    assert(!"setup did not finish within test bound");
    return rc;
}

#endif /* RCHS_AT_MOCK_H */
