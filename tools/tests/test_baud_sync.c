#include "mock_merge.h"
#include <windows.h>
#define RCHS_ENFORCE 0u
#include "rc_hs.c"
#include "cat1_skt_udp.c"
static uint32_t uart_baud=CAT1_MODEM_BAUD,modem_baud,start_time,ready_delay,rx_due;
static char rx[128];static unsigned rx_pos,rx_len,probes,ipr,normal,ate0,mode,garbage;
static unsigned ipr_fail,ipr_test;
static uint32_t ipr_delay;   /* 手册：AT+IPR 最大响应 5s */
static void response(const char *s){strcpy(rx,s);rx_pos=0;rx_len=(unsigned)strlen(s);rx_due=now_ms+5;}
volatile uint16_t USART1_CAT1_RX_HEAD,USART1_CAT1_RX_TAIL;
uint8_t USART1_CAT1_RxPop(uint8_t *b){if((int32_t)(now_ms-rx_due)<0||rx_pos==rx_len)return 0;*b=(uint8_t)rx[rx_pos++];return 1;}
void USART1_CAT1_RxFlush(void){rx_pos=rx_len=0;}
void USART1_CAT1_RxSync(void){}
uint32_t USART1_CAT1_RxDropCount(void){return 0;}
int USART1_CAT1_SetBaudrate(uint32_t b){assert(!s_at_active);
 assert(b==9600||b==CAT1_MODEM_BAUD||b==CAT1_MODEM_BAUD_FALLBACK);
 uart_baud=b;USART1_CAT1_RxFlush();return 0;}
static int baud_is_supported(uint32_t b){return b==CAT1_MODEM_BAUD||b==CAT1_MODEM_BAUD_FALLBACK;}
void usart1_at_send(char *s,unsigned n){
 unsigned want=0;
 (void)n;
 if(!strcmp(s,"AT"))++probes;
 else if(!strcmp(s,"AT+IPR=?")){++ipr_test;if(uart_baud!=modem_baud)return;
  response("+IPR: (9600,115200),(230400)\r\nOK\r\n");return;}
 else if(sscanf(s,"AT+IPR=%u",&want)==1&&baud_is_supported(want)){
  ++ipr;assert(uart_baud==modem_baud);
  if(garbage||now_ms-start_time<ready_delay)return;
  /* mode 2: always ERROR; mode 6: only the fast rate refused */
  if(mode==2||(mode==6&&want==CAT1_MODEM_BAUD)){++ipr_fail;response("ERROR\r\n");return;}
  if(mode==3){response("OK\r\n");return;}
  modem_baud=want;
  if(mode==0||mode==6)rx_due=now_ms+ipr_delay,response("OK\r\n");
  return;
 }
 else if(!strcmp(s,"ATE0")){++ate0;assert(uart_baud==9600||baud_is_supported(uart_baud));}
 else {++normal;assert(!strcmp(s,"AT+CSCON=1")&&(uart_baud==9600||baud_is_supported(uart_baud)));assert(s_baud_phase==BAUD_SYNC_DONE||s_baud_phase==BAUD_SYNC_INIT);}
 if(now_ms-start_time<ready_delay||uart_baud!=modem_baud)return;
 if(garbage){response("NOTOK\r\n");return;}
 if(!strcmp(s,"AT+CSCON=1")&&mode==4){response("ERROR\r\n");return;}
 if(!strcmp(s,"AT+CSCON=1")&&mode==5){response("+CME ERROR: 4\r\n");return;}
 response("AT\r\n+CSCON: 1\r\nOK\r\n");
}
int usart1_at_send_pump(char *s,unsigned n,void (*fn)(void)){(void)fn;usart1_at_send(s,n);return 0;}
int cat1_time_sync_from_cclk_rsp(const char *s){(void)s;return 0;}
static void init(uint32_t baud,unsigned delay,unsigned ipr_mode,uint32_t begin){
 now_ms=begin;start_time=begin;ready_delay=delay;mode=ipr_mode;garbage=0;
 ipr_fail=ipr_test=0;ipr_delay=5;
 uart_baud=CAT1_MODEM_BAUD;modem_baud=baud;probes=ipr=normal=ate0=0;rx_pos=rx_len=0;
 s_at_active=0;s_urc_line_len=s_urc_spill_len=0;cat1_skt_udp_setup_reset();
}
static int run(unsigned max_ms){
 unsigned t;int rc=CAT1_SETUP_BUSY;
 for(t=0;t<max_ms;t++){
  rc=cat1_skt_udp_setup_step();
  if(rc==CAT1_SETUP_FAIL||s_setup_phase==SETUP_PHASE_CEREG)return rc;
  ++now_ms;
 }
 assert(!"sync did not finish within test bound");return rc;
}
int main(void){unsigned saved;
 SetErrorMode(SEM_NOGPFAULTERRORBOX);
 /* Modem already at the configured rate: CSCON succeeds, no probe, no IPR. */
 init(CAT1_MODEM_BAUD,0,0,0);
 assert(run(2000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 assert(!probes&&!ipr&&normal==1&&ate0==1);
 saved=probes;
 cat1_skt_udp_setup_reset();assert(run(2000)==CAT1_SETUP_BUSY&&probes==saved&&!ipr&&normal==2&&ate0==2);
 /* Modem at the fallback rate: probe finds it, then AT+IPR raises it to target
    (AUTO_SAVE means the next boot starts on the fast path above). */
 init(CAT1_MODEM_BAUD_FALLBACK,0,0,0);
 assert(run(20000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 assert(ipr==1&&!ipr_fail&&modem_baud==CAT1_MODEM_BAUD&&uart_baud==CAT1_MODEM_BAUD);
 assert(normal==2&&ate0==1);
 /* Modem at 9600: same raise path, one IPR. */
 init(9600,0,0,0);
 assert(run(20000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE&&ipr==1);
 assert(modem_baud==CAT1_MODEM_BAUD&&uart_baud==CAT1_MODEM_BAUD&&normal==2&&ate0==1);
 /* IPR answers OK only after 3s: the 5s window must not misjudge it. */
 ipr_delay=3000;
 init(9600,0,0,0);
 assert(run(30000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 assert(modem_baud==CAT1_MODEM_BAUD&&!ipr_fail);
 ipr_delay=5;
 /* Modem refuses the fast rate: stay at the discovered rate without rescanning
    from 9600 (that would cost another 1.2s). */
 init(CAT1_MODEM_BAUD_FALLBACK,0,6,0);
 assert(run(30000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 assert(ipr==1&&ipr_fail==1&&uart_baud==CAT1_MODEM_BAUD_FALLBACK&&modem_baud==CAT1_MODEM_BAUD_FALLBACK);
 assert(s_baud_fallback==1U&&normal==2&&ate0==1);
 /* IPR always ERROR: the module simply cannot be raised. Keep talking at the
    rate that answered instead of giving up on the cloud entirely. */
 init(9600,0,2,0);
 assert(run(30000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 assert(ipr_fail==1&&uart_baud==9600&&modem_baud==9600&&s_baud_fallback==1U);
 /* IPR answers OK but the module never switches: same outcome, still 9600. */
 init(9600,0,3,0);
 assert(run(30000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE&&uart_baud==9600);
 /* Slow boot at the fallback rate still syncs. */
 init(CAT1_MODEM_BAUD_FALLBACK,2500,0,0);
 assert(run(20000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE&&!ipr_fail);
 init(38400,0,0,0);assert(run(10000)==CAT1_SETUP_FAIL&&uart_baud==CAT1_MODEM_BAUD_FALLBACK);
 init(CAT1_MODEM_BAUD,0,0,0);garbage=1;assert(run(20000)==CAT1_SETUP_FAIL&&!ipr&&normal==1);
 init(9600,0,1,0xffffff00U);assert(run(20000)==CAT1_SETUP_BUSY&&s_baud_phase==BAUD_SYNC_DONE);
 init(CAT1_MODEM_BAUD,0,4,0);assert(run(2000)==CAT1_SETUP_BUSY&&!probes&&!ipr&&ate0==1);
 init(CAT1_MODEM_BAUD,0,5,0);assert(run(2000)==CAT1_SETUP_BUSY&&!probes&&!ipr&&ate0==1);
 puts("baud sync: fast path without probe, probe then AT+IPR raise, 9600 raise, slow IPR reply within 5s, refusal keeps discovered rate, bounded give-up, slow boot, garbage, clock wrap PASS");return 0;
}