"""Actual manual-check bridge functions with deterministic lifecycle mocks."""
from pathlib import Path
import subprocess,tempfile,re
r=Path(__file__).resolve().parents[1]
s=(r/'bleuart/cat1/cat1/rc_cat1_bridge.c').read_text(encoding='utf-8')
def function(name):
 start=re.search(r'^(?:static )?(?:void|uint8_t) '+re.escape(name)+r'\(',s,re.M).start()
 brace=s.index('{',start);level=1;end=brace+1
 while level:
  if s[end]=='{':level+=1
  elif s[end]=='}':level-=1
  end+=1
 return s[start:end]+'\n'
prefix=r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d\n",__LINE__);exit(1);}}while(0)
#define co_printf(...) ((void)0)
static uint8_t s_manual_tag01_pending,s_udp_ready,s_tx_waiting,s_tag01_queued;
static uint8_t s_pending_tlv,s_cloud_save_pending,s_cat1_booting;
static uint8_t s_tag01_wait_cell;   /* V1.3：Tag0x01 等定位采集完成再组帧 */
static uint16_t s_pending_tlv_len;
static uint32_t s_pending_pack_index;
static unsigned s_sktsend_fail_streak,s_silent_dl,s_silent_rebuild_pending;
static unsigned powered,busy,ota,queue_full,queued,ota_ready,heart_ready;
static unsigned cell_busy,cell_req;
#define LTE_EN_ON() (powered=1)
#define LTE_EN_IS_ON() powered
static unsigned udp_ota_session_busy(void){return ota;}
static unsigned cat1_modem_is_busy(void){return busy;}
static void cat1_cellinfo_request(void){++cell_req;}
static uint8_t cat1_cellinfo_busy(void){return (uint8_t)cell_busy;}
static void rc_hs_unlock(void){}
static uint8_t rc_key_input_has_pending_tag10(void){return 0u;}
static int remote_queue_tag01_status(void){if(queue_full)return -1;++queued;return 0;}
static unsigned remote_report_queue_count(void){return queued;}
static void remote_tag10_enqueue_set_paused(unsigned n){(void)n;}
static void udp_ota_on_udp_ready(void){++ota_ready;}
static void heartbeat_on_udp_ready(void){++heart_ready;}
static void rc_cat1_init(void){s_udp_ready=0;s_cat1_booting=1;}
"""
body=''.join(function(n) for n in ['rc_cat1_request_upgrade_check','rc_cat1_manual_check_poll','rc_cat1_on_setup_ok','rc_cat1_power_up','rc_cat1_has_work','rc_cat1_tag01_frame_poll'])
post=r"""
static void reset(void){s_manual_tag01_pending=s_udp_ready=s_tx_waiting=s_tag01_queued=s_pending_tlv=s_cloud_save_pending=s_cat1_booting=0;s_tag01_wait_cell=0;powered=busy=ota=queue_full=queued=ota_ready=heart_ready=0;cell_busy=cell_req=0;}
int main(void){SetErrorMode(SEM_NOGPFAULTERRORBOX);
 reset();CHECK(rc_cat1_request_upgrade_check()==1);CHECK(rc_cat1_has_work());CHECK(!rc_cat1_request_upgrade_check());
 rc_cat1_manual_check_poll();CHECK(queued==0 && s_manual_tag01_pending);
 s_pending_tlv=1;s_pending_tlv_len=23;s_pending_pack_index=42;rc_cat1_power_up();
 CHECK(powered&&s_manual_tag01_pending&&s_pending_tlv&&s_pending_tlv_len==23&&s_pending_pack_index==42);
 /* V1.3：setup 完成不再直接入队，改为等定位采集（s_tag01_wait_cell） */
 rc_cat1_on_setup_ok();CHECK(queued==0&&s_manual_tag01_pending&&s_tag01_wait_cell&&ota_ready==1&&heart_ready==1);
 CHECK(rc_cat1_has_work());                       /* 等待采集期间必须继续推进 poll */
 cell_busy=1;rc_cat1_tag01_frame_poll();CHECK(queued==0&&s_tag01_wait_cell&&cell_req); /* 采集中不入队 */
 cell_busy=0;rc_cat1_tag01_frame_poll();CHECK(queued==1&&!s_manual_tag01_pending&&!s_tag01_wait_cell); /* 采集完成入队 */
 rc_cat1_tag01_frame_poll();CHECK(queued==1);     /* 不重复 */
 rc_cat1_manual_check_poll();CHECK(queued==1);    /* no duplicate after setup */
 reset();s_udp_ready=powered=1;s_tag01_queued=1;CHECK(rc_cat1_request_upgrade_check());busy=1;
 rc_cat1_manual_check_poll();CHECK(!queued&&s_manual_tag01_pending);busy=0;s_tx_waiting=1;
 rc_cat1_manual_check_poll();CHECK(!queued);s_tx_waiting=0;queue_full=1;
 rc_cat1_manual_check_poll();CHECK(s_manual_tag01_pending);queue_full=0;rc_cat1_manual_check_poll();
 CHECK(queued==1&&!s_manual_tag01_pending);rc_cat1_manual_check_poll();CHECK(queued==1);
 CHECK(rc_cat1_request_upgrade_check());rc_cat1_manual_check_poll();CHECK(queued==2);
 reset();CHECK(rc_cat1_request_upgrade_check());queue_full=1;rc_cat1_on_setup_ok();
 CHECK(s_manual_tag01_pending&&queued==0);queue_full=0;rc_cat1_manual_check_poll();CHECK(queued==1&&!s_manual_tag01_pending);
 reset();ota=1;CHECK(!rc_cat1_request_upgrade_check());CHECK(!s_manual_tag01_pending);
 ota=0;CHECK(rc_cat1_request_upgrade_check());ota=1;rc_cat1_manual_check_poll();CHECK(!s_manual_tag01_pending&&!queued);
 /* 自动路径：setup 后由 frame_poll 组帧入队 */
 reset();rc_cat1_on_setup_ok();CHECK(queued==0&&s_tag01_wait_cell&&!s_tag01_queued&&ota_ready==1&&heart_ready==1);
 rc_cat1_tag01_frame_poll();CHECK(queued==1&&s_tag01_queued&&!s_tag01_wait_cell);
 puts("manual check: request coalescing, sleep guard, cold/warm link, preserved RC-TRANS, no duplicate setup Tag01, cellinfo deferral, AT/queue retry, OTA exclusion, automatic path PASS");return 0;}
"""
# Integration guards exercised at compile time by the production build, plus
# check that the new pending flag is connected to poll wake and idle guards.
assert 's_pending_tlv != 0u || s_manual_tag01_pending != 0u' in s
assert '&& s_manual_tag01_pending == 0u' in s
assert 'rc_cat1_manual_check_poll();' in s
assert 's_manual_tag01_pending = 0u;' in function('rc_cat1_power_down')
with tempfile.TemporaryDirectory(prefix='vcr_manual_check_') as t:
 p=Path(t);(p/'test.c').write_text(prefix+body+post,encoding='utf-8')
 subprocess.run(['D:/w64devkit/bin/gcc.exe','-std=c99','-Wall','-Wextra','-Werror',str(p/'test.c'),'-o',str(p/'test.exe')],check=True)
 subprocess.run([str(p/'test.exe')],check=True,timeout=15)

# 生产版 rc_cat1_init() 的真实行为：重建 CAT1 状态时保留断电/睡眠期间
# BLE 已收齐的 RC-TRANS 与人工检查 pending，其他运行态仍全部复位。
init_prefix=r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL %d\n",__LINE__);exit(1);}}while(0)
#define co_printf(...) ((void)0)
#define RC_PACK_INDEX_NONE 0xFFFFFFFFu
#define CAT1_MODEM_BOOT_DELAY_MS 3000u
static uint8_t s_pending_tlv,s_manual_tag01_pending,s_udp_ready,s_cat1_booting;
static uint16_t s_pending_tlv_len;
static uint32_t s_pending_pack_index,s_setup_started_ms,s_cat1_boot_ms;
static uint8_t s_tx_waiting,s_inflight_rc_trans,s_inflight_ota,s_sktsend_fail_streak;
static uint32_t s_inflight_pack_index,s_setup_retry_ms,s_busy_orphan_ms;
static uint8_t s_tag01_queued,s_tag01_wait_cell,s_uplink_ok_logged,s_rc_done_on_uplink;
static uint8_t s_silent_dl,s_silent_rebuild_pending,s_cloud_policy[6],s_cat1_tlv[608];
static unsigned reports_init_calls,bind_calls,allow_calls;
static void bat_adc_restart_window(void){}
static void cat1_skt_udp_setup_reset(void){}
static uint32_t rc_cat1_now_ms(void){return 12345u;}
static void rc_cat1_inflight_6868_clear(void){}
static void remote_reports_init(void){++reports_init_calls;}
static void remote_tag10_enqueue_set_paused(unsigned n){(void)n;}
static void udp_ota_init(void){}
static void rc_cat1_cloud_policy_load_from_flash(void){}
static void USART1_CAT1_Init(void){}
static void cat1_skt_udp_bind_recv_buf(uint8_t *buf,uint16_t len){CHECK(buf==s_cat1_tlv&&len==sizeof(s_cat1_tlv));++bind_calls;}
static void cat1_skt_udp_set_recv_allow(unsigned n){CHECK(n==1u);++allow_calls;}
"""
init_post=r"""
int main(void){
 s_pending_tlv=1;s_pending_tlv_len=0x123u;s_pending_pack_index=0x89ABCDEFu;s_manual_tag01_pending=1;
 s_udp_ready=1;s_cat1_booting=0;s_tx_waiting=1;s_inflight_rc_trans=1;s_inflight_pack_index=7u;
 s_inflight_ota=1;s_sktsend_fail_streak=2;s_tag01_queued=1;s_tag01_wait_cell=1;
 s_cat1_tlv[0]=0x5Au;s_cat1_tlv[607]=0xA5u;
 rc_cat1_init();
 CHECK(s_pending_tlv==1&&s_pending_tlv_len==0x123u&&s_pending_pack_index==0x89ABCDEFu);
 CHECK(s_manual_tag01_pending==1&&s_cat1_tlv[0]==0x5Au&&s_cat1_tlv[607]==0xA5u);
 CHECK(s_udp_ready==0&&s_cat1_booting==1&&s_setup_started_ms==12345u&&s_cat1_boot_ms==0);
 CHECK(s_tx_waiting==0&&s_inflight_rc_trans==0&&s_inflight_pack_index==RC_PACK_INDEX_NONE&&s_inflight_ota==0);
 CHECK(s_setup_retry_ms==0&&s_sktsend_fail_streak==0&&s_tag01_queued==0&&s_tag01_wait_cell==0);
 CHECK(s_busy_orphan_ms==0&&s_uplink_ok_logged==0&&s_rc_done_on_uplink==0&&s_silent_dl==0&&s_silent_rebuild_pending==0);
 CHECK(s_cloud_policy[0]==0&&reports_init_calls==1&&bind_calls==1&&allow_calls==1);
 /* 冷启动等价于静态变量全 0：init 后不得凭空产生 pending。 */
 memset(s_cat1_tlv,0,sizeof(s_cat1_tlv));s_pending_tlv=0;s_manual_tag01_pending=0;s_pending_tlv_len=0;s_pending_pack_index=0;
 rc_cat1_init();
 CHECK(!s_pending_tlv&&!s_manual_tag01_pending&&s_pending_tlv_len==0&&s_pending_pack_index==0);
 puts("CAT1 init: preserve offline RC-TRANS/manual-check pending, reset active state, cold boot clean PASS");return 0;}
"""
with tempfile.TemporaryDirectory(prefix='vcr_cat1_init_') as t:
 p=Path(t);(p/'test.c').write_text(init_prefix+function('rc_cat1_init')+init_post,encoding='utf-8')
 subprocess.run(['D:/w64devkit/bin/gcc.exe','-std=c99','-Wall','-Wextra','-Werror',str(p/'test.c'),'-o',str(p/'test.exe')],check=True)
 subprocess.run([str(p/'test.exe')],check=True,timeout=15)
