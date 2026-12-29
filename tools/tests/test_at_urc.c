#include "mock_merge.h"
#define RCHS_ENFORCE 0u   /* 老用例不涉及绑定握手 */
#include "rc_hs.c"
#include "cat1_skt_udp.c"
static char s_last_at[CAT1_AT_LINE_MAX];
static void capture_at(const char *s,unsigned n)
{
 size_t len=0;while(len<n&&len+1<sizeof(s_last_at)&&s[len]){s_last_at[len]=s[len];len++;}
 s_last_at[len]=0;
}
static void route(const char *in,char *out)
{
 unsigned n=0;while(*in){char c=*in++;unsigned taken=cat1_skt_udp_feed_char(c);
  if(s_urc_spill_len){memcpy(out+n,s_urc_spill,s_urc_spill_len);n+=s_urc_spill_len;s_urc_spill_len=0;}
  if(!taken)out[n++]=c;
 }out[n]=0;
}
int main(void){char out[2048];uint8_t sim[20],len;const char *data="+ECICCID: 898604F41525D1986801\r\n";
 route(data,out);assert(!strcmp(out,data));cat1_iccid_capture_from_rsp(out);
 assert(!cat1_iccid_get_raw(sim,&len)&&len==20&&!memcmp(sim,"898604F41525D1986801",20));
 route("+CSCON: 1\r\n+CCLK: \"2026/10/21,11:47:21+32\"\r\n",out);
 assert(!strstr(out,"CSCON")&&strstr(out,"+CCLK:"));
 route("+CME ERROR: 406\r\n",out);assert(!strcmp(out,"+CME ERROR: 406\r\n"));
 route("+ECSONMI: 0,53\r\n",out);assert(!out[0]&&s_ecsonmi_pending&&s_ecsonmi_len==53);
 route("+ECSORF: 0,106.53.179.53,8888,20,00112233445566778899AABBCCDDEEFF00112233,0\r\n",out);
 assert(strstr(out,"+ECSORF:")&&strstr(out,"CCDDEEFF"));
 cat1_iccid_capture_from_rsp("+ECICCID: 1234\r\n+CSCON: 1\r\nOK\r\n");
 assert(!cat1_iccid_get_raw(sim,&len)&&!memcmp(sim,"898604F41525D1986801",20));
 /* ATE1 回显：卡号行前多一条回显行，仍应取到真实卡号 */
 cat1_iccid_capture_from_rsp("AT+ECICCID\r\n\r\n+ECICCID: 898604E1152640006491\r\n\r\nOK\r\n");
 assert(!cat1_iccid_get_raw(sim,&len)&&len==20&&!memcmp(sim,"898604E1152640006491",20));
 /* ATE1 回显：ECSOCR 回显行含 17/0/1，必须整行跳过并取真实 id */
 s_sock_id=255u;strcpy(s_modem_rsp,"AT+ECSOCR=DGRAM,17,0,1\r\n17\r\nOK\r\n");
 assert(!cat1_setup_parse_ecsocr_id()&&s_sock_id==17);
 s_sock_id=255u;strcpy(s_modem_rsp,"AT+ECSOCR=DGRAM,17,0,1\r\n0\r\nOK\r\n");
 assert(!cat1_setup_parse_ecsocr_id()&&s_sock_id==0);
 /* 无回显保持原行为 */
 s_sock_id=255u;strcpy(s_modem_rsp,"\r\n12\r\n\r\nOK\r\n");
 assert(!cat1_setup_parse_ecsocr_id()&&s_sock_id==12);
 /* 脏行不得原地死循环 */
 s_sock_id=255u;strcpy(s_modem_rsp,"???\r\n@@\r\nOK\r\n");
 assert(cat1_setup_parse_ecsocr_id()==-1&&s_sock_id==255u);
 /* CSCON 之后先关回显，再进入后续诊断/握手 */
 s_setup_phase=SETUP_PHASE_CSCON;cat1_setup_on_diag_done(SETUP_PHASE_CSCON,1u);
 assert(s_setup_phase==SETUP_PHASE_ATE0_PENDING);
 cat1_setup_on_diag_done(SETUP_PHASE_ATE0,1u);
 assert(s_setup_phase==SETUP_PHASE_CEREG);
 /* ECDNS: strict dotted IPv4 parser, quoted/unquoted/echo, reject bad replies */
 assert(cat1_ipv4_valid("117.134.1.6",11)&&cat1_ipv4_valid("0.0.0.0",7));
 assert(!cat1_ipv4_valid("117.134.1.999",13)&&!cat1_ipv4_valid("117.134.1",9));
 assert(!cat1_ipv4_valid("117.134.1.6 ",12)&&!cat1_ipv4_valid("2001:db8::1",10));
 strcpy(s_modem_rsp,"AT+ECDNS=\"ykqsjcj.cavbd.cn\"\r\n+ECDNS: \"117.134.1.6\"\r\n\r\nOK\r\n");
 assert(!cat1_setup_parse_ecdns_ip()&&!strcmp(s_remote_ip,"117.134.1.6"));
 strcpy(s_modem_rsp,"\r\n+ECDNS: 117.134.1.6\r\nOK\r\n");
 assert(!cat1_setup_parse_ecdns_ip()&&!strcmp(s_remote_ip,"117.134.1.6"));
 strcpy(s_modem_rsp,"+ECDNS: \"117.134.1.256\"\r\nOK\r\n");
 assert(cat1_setup_parse_ecdns_ip()==-1&&!s_remote_ip[0]);
 strcpy(s_modem_rsp,"+ECDNS: \"2001:db8::1\"\r\nOK\r\n");
 assert(cat1_setup_parse_ecdns_ip()==-1&&!s_remote_ip[0]);
 strcpy(s_modem_rsp,"\r\nOK\r\n");
 assert(cat1_setup_parse_ecdns_ip()==-1&&!s_remote_ip[0]);
 /* CGPADDR -> DNS command (31s transactional wait) -> parsed IP -> CLOSE */
 cat1_skt_udp_setup_reset();s_baud_phase=BAUD_SYNC_DONE;
 cat1_setup_on_diag_done(SETUP_PHASE_CGPADDR,1u);
 assert(s_setup_phase==SETUP_PHASE_DNS_PENDING);
 assert(cat1_skt_udp_setup_step()==CAT1_SETUP_BUSY);
 assert(s_setup_phase==SETUP_PHASE_DNS);
 assert(!strcmp(s_last_at,"AT+ECDNS=\"ykqsjcj.cavbd.cn\""));
 assert(s_at_total_wait_ms==CAT1_DNS_AT_WAIT_MS&&s_at_total_wait_ms>30000u);
 strcpy(s_modem_rsp,"+ECDNS: \"117.134.1.6\"\r\nOK\r\n");
 cat1_setup_on_diag_done(SETUP_PHASE_DNS,1u);
 assert(s_setup_phase==SETUP_PHASE_CLOSE_PENDING&&!strcmp(s_remote_ip,"117.134.1.6"));
 cat1_modem_finish(CAT1_MODEM_OK);
 /* No reply: setup must fail at DNS timeout and keep no stale/domain address */
 cat1_skt_udp_setup_reset();s_baud_phase=BAUD_SYNC_DONE;
 cat1_setup_on_diag_done(SETUP_PHASE_CGPADDR,1u);
 now_ms+=10u;
 assert(cat1_skt_udp_setup_step()==CAT1_SETUP_BUSY&&s_setup_phase==SETUP_PHASE_DNS);
 now_ms+=CAT1_DNS_AT_WAIT_MS;
 assert(cat1_skt_udp_setup_step()==CAT1_SETUP_FAIL);
 assert(s_setup_phase==SETUP_PHASE_FAIL&&!s_remote_ip[0]);
 /* Invalid OK reply also fails, never carries previous resolution */
 strcpy(s_remote_ip,"117.134.1.6");strcpy(s_modem_rsp,"+ECDNS: \"300.1.1.1\"\r\nOK\r\n");
 cat1_setup_on_diag_done(SETUP_PHASE_DNS,1u);
 assert(s_setup_phase==SETUP_PHASE_FAIL&&!s_remote_ip[0]);
 /* ECSOST uses numeric ECDNS result for both data and OTA ports */
 s_sock_id=0u;s_at_active=0u;strcpy(s_remote_ip,"117.134.1.6");s_last_at[0]=0;
 {uint8_t frame=0x68;
  assert(cat1_skt_udp_send_begin_wait_ex(&frame,1u,1000u,1u,CAT1_UDP_REMOTE_PORT)==CAT1_MODEM_BUSY);
  assert(!strcmp(s_last_at,"AT+ECSOST=0,117.134.1.6,18888,1,68"));
  cat1_modem_finish(CAT1_MODEM_OK);s_last_at[0]=0;
  assert(cat1_skt_udp_send_begin_wait_ex(&frame,1u,1000u,1u,CAT1_OTA_REMOTE_PORT)==CAT1_MODEM_BUSY);
  assert(!strcmp(s_last_at,"AT+ECSOST=0,117.134.1.6,18889,1,68"));
  cat1_modem_finish(CAT1_MODEM_OK);s_last_at[0]=0;
  /* unresolved domain must never be sent as remote_addr */
  s_remote_ip[0]=0;
  assert(cat1_skt_udp_send_begin_wait_ex(&frame,1u,1000u,1u,CAT1_UDP_REMOTE_PORT)==CAT1_MODEM_FAIL);
  assert(!s_last_at[0]);}
 puts("CAT1 RX: CSCON/ECSONMI/ICCID/CCLK/ECSOCR, ECDNS IPv4 parse/timeout, ECSOST resolved IP data:18888 ota:18889 PASS");return 0;}

volatile uint16_t USART1_CAT1_RX_HEAD,USART1_CAT1_RX_TAIL;
uint8_t USART1_CAT1_RxPop(uint8_t *b){(void)b;return 0;}
void USART1_CAT1_RxFlush(void){}
void USART1_CAT1_RxSync(void){}
uint32_t USART1_CAT1_RxDropCount(void){return 0;}
void usart1_at_send(char *s,unsigned n){capture_at(s,n);}
int usart1_at_send_pump(char *s,unsigned n,void (*fn)(void)){capture_at(s,n);(void)fn;return 0;}
int cat1_time_sync_from_cclk_rsp(const char *rsp){(void)rsp;return 0;}

int USART1_CAT1_SetBaudrate(uint32_t baud){(void)baud;return 0;}
