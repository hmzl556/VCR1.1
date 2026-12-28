#include "mock_merge.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static unsigned reject_log_lines;
static int capture_log(const char *fmt,...){char b[192];va_list ap;va_start(ap,fmt);vsnprintf(b,sizeof(b),fmt,ap);va_end(ap);if(strstr(b,"STB reconnect")!=NULL)++reject_log_lines;return 0;}
#undef co_printf
#define co_printf capture_log
typedef int gap_event_t;
typedef struct{peer_t peer;uint8_t result;} gap_conn_cmpl_t;
typedef struct{peer_t peer;uint8_t result;} gap_disc_cmpl_t;
typedef struct{peer_t peer;} pairing_req_t;
typedef struct{peer_t peer;uint8_t result;uint16_t conn_intv;uint16_t lantency_max;uint16_t timeout;} le_peer_conn_update_cmpl_t;
static unsigned pair_accept_calls;static int pair_accept_last;
static void smp_pair_accept(peer_t p,bool ok){(void)p;pair_accept_last=ok;pair_accept_calls++;}
#define GAP_HCI_STATUS_OK 0
#define CCCD_RETRY_INTERVAL_MS 500
#define CCCD_RETRY_MAX 6
#define BLE_DTSS_DATA_READY 1u
#define BLE_DTSS_CTRL_READY  2u
#define BLE_CONN_WORK_INTV   8u
#define BLE_CONN_WORK_INTV_MAX 9u
#define BLE_CONN_WORK_LATENCY 0u
#define BLE_CONN_VOICE_READY_MAX_INTV 19u
#define BLE_BONDING_PERSIST_ENABLE 1
#define BLE_BONDING_STORE_ADDR 0x01069000u
static uint8_t s_rc_conf_valid;
static unsigned task_keyscan_upg_err_active(void){return 0;}
static peer_t g_peer,dtss_peer,dtss_chr;
static unsigned connected_notify,disconnected_notify,updates,forced,restarts,stops;
static unsigned working_updates,factory_active;
static unsigned forced_voice,forced_rc;
static unsigned hid_sub,rc_sub,voice_ctrl_ready,rc_needs_restore;
static uint8_t bleConnectOk,bleSendEn,s_disconnect_work_pending;
static uint32_t conn_update_timer_id=BR_TIMER_INVALID_HANDLER;
static unsigned used[32];
static uint8_t timer_ev[32];
static void (*timer_cb[32])(uint8_t,void*);
static struct{uint16_t intv_min,intv_max,latency,timeout;uint32_t checksum;} g_last_good_params;
static int ble_conn_params_is_work_range(uint16_t a,uint16_t b,uint16_t c){(void)b;return a>=5u&&c<=100u;}
static uint32_t ble_conn_param_checksum(const void *p){(void)p;return 0u;}
static void ble_conn_params_save(const void *p){(void)p;}
volatile uint16_t key_receive;
static pm_state_t state=PM_STATE_RECONNECTING;
peer_t ble_gap_get_peer(void){return g_peer;}
pm_state_t pm_state_get(void){return state;}
static uint8_t bonds=1;
static peer_t bonded_peer;
uint8_t peer_bonded_count(void){return bonds;}
static bool peer_is_bonded(peer_t p){return bonds!=0u&&p==bonded_peer;}
static void peer_bonded_clear(void){bonds=0;}
static int Qflash_Write(uint32_t addr,uint8_t *data,uint32_t len){assert(addr==BLE_BONDING_STORE_ADDR&&len==4&&data[0]==0);return 0;}
static int hid_kbd_is_any_cccd_enabled(void){return hid_sub;}
static void hid_kbd_force_cccd_enable(peer_t p){assert(p==g_peer);++forced;}
static int ble_dtss_is_subscribed(void){return bleSendEn==0xa6&&dtss_peer&&dtss_chr;}
static uint8_t ble_dtss_ready_channels(void){return ((bleSendEn==0xa6&&dtss_peer&&dtss_chr)?BLE_DTSS_DATA_READY:0u)|(voice_ctrl_ready?BLE_DTSS_CTRL_READY:0u);}
static void ble_dtss_force_cccd_enable(peer_t p){assert(p==g_peer);++forced_voice;}
static int ble_rc_svc_is_subscribed(void){return rc_sub;}
static int ble_rc_svc_needs_restore(void){return rc_needs_restore;}
static void ble_rc_svc_force_cccd_enable(peer_t p){assert(p==g_peer);++forced_rc;}
static void ble_conn_params_apply(peer_t p,const void *v){(void)v;assert(p&&p==g_peer);++updates;}
static void pm_conn_params_set_working(void){assert(g_peer);++working_updates;}
static int vcr_factory_active(void){return factory_active;}
void pm_notify_connected(void){++connected_notify;state=PM_STATE_WORKING;}
void pm_notify_disconnected(void){assert(!g_peer);++disconnected_notify;}
static unsigned rc_on_connect_calls;
static void ble_rc_svc_on_connect(peer_t p){assert(p==g_peer);++rc_on_connect_calls;}
static int voice_ctrl_post_stop(void){++stops;return 1;}
static void ble_dtss_on_disconnect(void){}
static void task_keyscan_reset_on_ble_disconnect(void){key_receive=0;}
static void hid_kbd_on_disconnect(void){}
static void rc_trans_reset(void){}
static void rc_cat1_cancel_pending(void){}
static void ble_rc_svc_on_disconnect(void){}
static void ble_bas_on_disconnect(void){}
static int combo_key_unpair_in_progress(void){return 0;}
static unsigned adv_stops,adv_reject_calls;
void ble_adv_stop(void){++adv_stops;}
void ble_adv_app_wait_reject(void){++adv_reject_calls;}
static unsigned destroys;
void le_conn_destory(peer_t p){(void)p;++destroys;}
void ble_adv_start_by_bonding(void){++restarts;}
uint32_t sdk_timer_add(uint32_t ms,uint8_t ev,void(*cb)(uint8_t,void*),void *arg){unsigned i;(void)ms;(void)arg;for(i=0;i<32;i++)if(!used[i]){used[i]=1;timer_ev[i]=ev;timer_cb[i]=cb;return i;}assert(0);return 255;}
int sdk_timer_del(uint32_t id){assert(id<32&&used[id]);used[id]=0;return 0;}
#include "actual_ble_lifecycle.c"
int main(void){gap_conn_cmpl_t c={(peer_t)1,5};gap_disc_cmpl_t d={(peer_t)1,0};uint8_t old;unsigned i;
 ble_gap_connected(0,0,&c);assert(!g_peer&&!bleConnectOk&&!connected_notify);
 c.result=0;ble_gap_connected(0,0,&c);assert(g_peer&&bleConnectOk==0xa6&&conn_update_timer_id==0);
 assert(s_cccd_retry_tid!=BR_TIMER_INVALID_HANDLER&&s_cccd_retry_count==1);  /* 连上即起自旋，不等 3s 参数定时器 */
 old=s_connection_generation;used[conn_update_timer_id]=0;conn_parm_updata_handle(old,0);assert(updates==1&&s_cccd_retry_tid!=BR_TIMER_INVALID_HANDLER);
 ble_gap_disconnected(0,0,&d);assert(!g_peer&&!bleConnectOk&&disconnected_notify==1&&s_cccd_retry_tid==BR_TIMER_INVALID_HANDLER);
 state=PM_STATE_SLEEP;key_receive=18;ble_gap_process_disconnect_pending();assert(key_receive==18&&!restarts);
 state=PM_STATE_RECONNECTING;ble_gap_connected(0,0,&c);cccd_retry_handle(old,0);assert(updates==1&&!forced&&!forced_voice&&!forced_rc);
 for(i=0;i<100;i++){ble_gap_disconnected(0,0,&d);ble_gap_process_disconnect_pending();ble_gap_connected(0,0,&c);}
 {unsigned count=0;for(i=0;i<32;i++)count+=used[i];assert(count==2);}  /* 参数更新定时器 + CCCD 自旋定时器 */
 /* 全部未就绪: 6 次自旋后强制打开 HID/语音/RC (STB 跳过订阅的回连场景) */
 old=s_connection_generation;
 for(i=0;i<6;i++)cccd_retry_handle(old,0);
 assert(forced==1&&forced_voice==1&&forced_rc==1);
 /* 全部就绪(含 RC 本会话 CONF): 早停, 不再强制也不重装定时器 */
 hid_sub=1;rc_sub=1;rc_needs_restore=0;
 bleSendEn=0xa6;dtss_peer=(peer_t)1;dtss_chr=(peer_t)1;voice_ctrl_ready=1;
 cccd_retry_handle(old,0);
 assert(forced==1&&forced_voice==1&&forced_rc==1&&s_cccd_retry_count==0);
 /* 部分初始化: chr0 已订阅但 chr2 缺, RC 已订阅但本会话无 CONF → 只强语音/RC */
 hid_sub=1;rc_sub=1;rc_needs_restore=1;
 bleSendEn=0xa6;dtss_peer=(peer_t)1;dtss_chr=(peer_t)1;voice_ctrl_ready=0;
 for(i=0;i<6;i++)cccd_retry_handle(old,0);
 assert(forced==1&&forced_voice==2&&forced_rc==2);
 /* 语音/RC 全就绪, 仅 HID 未订阅: 只强 HID */
 hid_sub=0;rc_sub=1;rc_needs_restore=0;voice_ctrl_ready=1;
 for(i=0;i<6;i++)cccd_retry_handle(old,0);
 assert(forced==2&&forced_voice==2&&forced_rc==2);
 /* 恢复出厂后首次配对：连接后 3s 时绑定还没完成（peer_bonded_count()==0），
  * CCCD 自旋仍须照常启动并走到强制使能（旧逻辑这里直接 return，绑定完成后
  * 再也没人打开 CCCD → 按键全部静默丢弃） */
 bonds=0;hid_sub=0;rc_sub=0;rc_needs_restore=0;voice_ctrl_ready=0;bleSendEn=0;dtss_peer=NULL;dtss_chr=NULL;
 ble_gap_connected(0,0,&c);
 old=s_connection_generation;used[conn_update_timer_id]=0;conn_parm_updata_handle(old,0);
 assert(updates==2&&forced==2&&s_cccd_retry_tid!=BR_TIMER_INVALID_HANDLER);
 for(i=0;i<6;i++)cccd_retry_handle(old,0);
 assert(forced==3&&forced_voice==3&&forced_rc==3);
 bonds=1;
 ota_busy=1;ble_gap_disconnected(0,0,&d);ble_gap_process_disconnect_pending();assert(restarts==100);ota_busy=0;/* OTA 期间跳过广播 */
 state=PM_STATE_SLEEP;ble_gap_disconnected(0,0,&d);ble_gap_connected(0,0,&c);assert(!g_peer);
 ble_gap_request_voice_interval();assert(!working_updates);
 state=PM_STATE_RECONNECTING;ble_gap_connected(0,0,&c);
 assert(s_att_mtu==23&&s_conn_interval==0&&conn_update_timer_id!=BR_TIMER_INVALID_HANDLER);
 /* 间隔未知(0)：新连接/回连初期不能当作快链路直接开录，先等首次成功回报。 */
 assert(!ble_gap_voice_interval_ready());
 factory_active=1;assert(ble_gap_voice_interval_ready());ble_gap_request_voice_interval();
 assert(!working_updates&&conn_update_timer_id!=BR_TIMER_INVALID_HANDLER);
 factory_active=0;assert(!ble_gap_voice_interval_ready());
 old=s_connection_generation;ble_gap_request_voice_interval();
 assert(working_updates==1&&conn_update_timer_id==BR_TIMER_INVALID_HANDLER);
 assert(updates==2&&!ble_gap_voice_interval_ready());
 {le_peer_conn_update_cmpl_t u={g_peer,0,9u,0u,800u};ble_gap_conn_update_cmpl(0,0,&u);}
 assert(conn_update_timer_id==BR_TIMER_INVALID_HANDLER&&!s_conn_update_pending&&ble_gap_voice_interval_ready());
 s_conn_interval=8;ble_gap_request_voice_interval();assert(working_updates==1);
 /* 首选请求固定10ms；对端回退11.25ms时本次仍视为就绪，不反复重协商。 */
 s_conn_interval=9;ble_gap_request_voice_interval();assert(working_updates==1&&ble_gap_voice_interval_ready());
 s_conn_interval=19;assert(ble_gap_voice_interval_ready());
 s_conn_interval=20;assert(!ble_gap_voice_interval_ready());
 s_conn_interval=40;assert(!ble_gap_voice_interval_ready());
 factory_active=1;assert(ble_gap_voice_interval_ready());factory_active=0;
 s_conn_interval=48;ble_gap_request_voice_interval();assert(working_updates==2);
 /* 休眠唤醒：不直接发参数请求；挂 50ms 定时器，由主循环回调只发一次。
  * 挂起期间语音侧再请求不重复发；超过900ms无回报才允许语音路径重发一次，不周期重发。 */
 s_conn_update_pending=0; s_conn_interval=40; now_ms=10000;
 ble_gap_schedule_working_restore();
 assert(conn_update_timer_id!=BR_TIMER_INVALID_HANDLER&&s_conn_update_pending);
 assert(s_conn_interval==0&&!ble_gap_voice_interval_ready()); /* 慢链路缓存必须清掉等新回报 */
 {uint32_t tid=conn_update_timer_id;used[tid]=0;conn_parm_updata_handle(s_connection_generation,0);}
 assert(conn_update_timer_id==BR_TIMER_INVALID_HANDLER&&updates==3&&s_conn_update_pending&&s_conn_update_pending_ms==10000);
 ble_gap_request_voice_interval();assert(working_updates==2);
 now_ms+=CONN_UPDATE_RETRY_MS;
 ble_gap_request_voice_interval();assert(working_updates==3&&s_conn_update_pending&&s_conn_update_pending_ms==now_ms);
 assert(conn_update_timer_id==BR_TIMER_INVALID_HANDLER); /* 不做周期重试，避免 STB 永不回报 */
 /* 休眠已确认的间隔≤23.75ms（如18.75ms/lat100）在唤醒时保留，首按可直接开录；
  * 同时仍由延时定时器后台请求10ms/lat0。定时器发出前的旧回报仍必须忽略。 */
 now_ms+=10; s_conn_update_pending=0; s_conn_interval=15;
 ble_gap_schedule_working_restore();
 assert(conn_update_timer_id!=BR_TIMER_INVALID_HANDLER&&s_conn_update_pending&&s_wake_restore_armed);
 assert(s_conn_interval==15&&ble_gap_voice_interval_ready());
 ble_gap_request_voice_interval();assert(working_updates==3&&conn_update_timer_id!=BR_TIMER_INVALID_HANDLER);
 {uint32_t tid=conn_update_timer_id;used[tid]=0;conn_parm_updata_handle(s_connection_generation,0);}
 assert(conn_update_timer_id==BR_TIMER_INVALID_HANDLER&&updates==4&&!s_wake_restore_armed);
 assert(s_conn_update_pending&&s_conn_update_pending_ms==now_ms&&ble_gap_voice_interval_ready());
 {le_peer_conn_update_cmpl_t u={g_peer,0,9u,0u,800u};ble_gap_conn_update_cmpl(0,0,&u);}
 assert(!s_conn_update_pending&&s_conn_interval==9&&ble_gap_voice_interval_ready());
 s_rc_conf_valid=1;
 ble_gap_clear_bonding_info();assert(!bonds&&!s_rc_conf_valid&&!g_pairing_active);
 g_pairing_active=true;ble_gap_pairing_led_restart();
 ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST);
 now_ms+=200;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
 bonds=1;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_SUCCESS&&g_pairing_led_left==4&&blue);
 /* 配对成功按 GY/T 407-2024 §7.2 慢闪两下（500ms 半周期）后熄灭，不得多闪第三下。 */
 now_ms+=500;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_SUCCESS&&g_pairing_led_left==3&&!blue);
 now_ms+=500;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_SUCCESS&&g_pairing_led_left==2&&blue);
 now_ms+=500;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_SUCCESS&&g_pairing_led_left==1&&!blue);
 now_ms+=500;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_IDLE&&g_pairing_led_left==0&&!blue);
 /* 厂测上位机连接后不绑定，只会发 F7 56 46 厂测帧：配对快闪必须停下并熄灭，
  * 且不能破坏原有“正常配对需绑定完成”的成功/失败判定。断连或重配后恢复。 */
 bonds=0;g_pairing_active=true;ble_gap_pairing_led_restart();
 now_ms+=200;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
 ble_gap_pairing_led_hold();assert(g_pairing_led_phase==PAIR_LED_HELD&&!blue);
 now_ms+=400;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_HELD&&!blue);
 g_peer=NULL;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
 g_peer=(peer_t)1;ble_gap_pairing_led_hold();assert(g_pairing_led_phase==PAIR_LED_HELD&&!blue);
 ble_gap_pairing_led_restart();assert(g_pairing_led_phase==PAIR_LED_IDLE&&!blue);
 now_ms+=200;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
 /* APP 只连接模式：触发时只断当前 STB 链路，保留绑定；旧链路断开通知不退出等待；
  * 手机连接后 LED 慢闪两下；期间 SMP 配对请求一律拒绝；手机断开后退出模式。 */
 {peer_t stb=(peer_t)7,phone=(peer_t)9;pairing_req_t pr={phone};unsigned d0=destroys;gap_disc_cmpl_t od={stb,0};gap_conn_cmpl_t pc={phone,0};
  bonds=1;bonded_peer=stb;g_peer=stb;ble_gap_pairing_led_restart();ble_gap_app_connect_begin();
  assert(g_pairing_active&&ble_gap_app_connect_active()&&destroys==d0+1&&bonds==1&&g_peer==stb);
  ble_peer_pair_req(0,0,&pr);assert(pair_accept_calls==1&&pair_accept_last==0);
  ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&!blue);
  now_ms+=200;ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
  ble_gap_disconnected(0,0,&od);assert(!g_peer&&g_pairing_active&&ble_gap_app_connect_active()&&bonds==1);
  /* 已绑定 STB 用旧 LTK 自动回连：必须立即拒绝并进入广播静默窗口，不占用 g_peer、
   * 不亮成功灯、保持等待手机；前 3 次逐条打印，第 10/20 次汇总，手机接入时补总数。 */
  {gap_conn_cmpl_t sc={stb,0};unsigned ds=destroys,ar=adv_reject_calls,as=adv_stops,cn=connected_notify;unsigned n;
   reject_log_lines=0;
   for(n=0;n<25;n++)ble_gap_connected(0,0,&sc);
   assert(destroys==ds+25&&adv_reject_calls==ar+25&&adv_stops==as&&connected_notify==cn&&!g_peer&&!bleConnectOk&&g_pairing_active&&ble_gap_app_connect_active());
   assert(reject_log_lines==5u&&s_app_reject_count==25u);
   ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_FAST&&blue);
  }
  {unsigned rc0=rc_on_connect_calls,f0=forced,fv0=forced_voice,fr0=forced_rc;
   ble_gap_connected(0,0,&pc);assert(g_peer==phone&&ble_gap_app_connect_active());
   assert(reject_log_lines==6u&&s_app_reject_count==0u);
   assert(rc_on_connect_calls==rc0&&s_cccd_retry_tid==BR_TIMER_INVALID_HANDLER);
   /* APP 模式不启动 CCCD 自旋，也不允许调用强制使能路径把 HID/语音/RC 通道打开。 */
   for(i=0;i<CCCD_RETRY_MAX;i++)cccd_retry_handle(s_connection_generation,0);
   assert(rc_on_connect_calls==rc0&&forced==f0&&forced_voice==fv0&&forced_rc==fr0&&s_cccd_retry_tid==BR_TIMER_INVALID_HANDLER);
  }
  ble_peer_pair_req(0,0,&pr);assert(pair_accept_calls==2&&pair_accept_last==0);
  ble_gap_led_indicate();assert(g_pairing_led_phase==PAIR_LED_SUCCESS&&g_pairing_led_left==4&&blue);
  /* iPhone 退出 APP 只取消 UPG 订阅：APP 模式请求任务上下文断链，断连后再退出 APP 模式。 */
  {unsigned dclose=destroys;
   ble_gap_app_connect_request_close();
   assert(ble_gap_app_connect_active()&&destroys==dclose);
   ble_gap_process_disconnect_pending();
   assert(destroys==dclose+1&&g_peer==phone&&ble_gap_app_connect_active());}
  od.peer=phone;ble_gap_disconnected(0,0,&od);assert(!g_pairing_active&&!ble_gap_app_connect_active()&&bonds==1);
  /* 退出 APP 模式后普通对端仍按原 Just Works 自动接受，不被误拒。 */
  ble_peer_pair_req(0,0,&pr);assert(pair_accept_calls==3&&pair_accept_last==1);
 }
 puts("BLE lifecycle: reconnect/timer/CCCD/sleep guards; voice interval unknown/0 and slow links wait, wake restore clears cached interval and is deferred/retried without duplicates, request skips factory and already-fast links, discards stale delayed update, APP connect-only lifecycle/window reject handoff/throttled reject logs/SMP reject/LED and fixture LED transitions PASS");return 0;}
