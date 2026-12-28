#include "mock_merge.h"
#include "pm_state.c"
static unsigned bonds,entered,exited,sleeps,resumes,restarts,working_restores,standby_params;
static unsigned business_pending;
static bool ir_busy;static uint8_t hb_pending;
static peer_t conn_peer;
void pm_conn_params_set_working(void){assert(0);}
void pm_conn_params_set_standby(void){++standby_params;}
void ble_gap_schedule_working_restore(void){++working_restores;}
static bool app_connect_active;
bool ble_gap_app_connect_active(void){return app_connect_active;}
volatile bool g_pairing_active;
volatile uint8_t g_audio_pcm_enabled;
uint8_t peer_bonded_count(void){return bonds;}
peer_t ble_gap_get_peer(void){return conn_peer;}
bool task_keyscan_ir_busy(void){return ir_busy;}
uint8_t cat1_modem_is_busy(void){return modem_busy;}
uint8_t rc_cat1_has_work(void){return modem_busy || business_pending;}
uint8_t heartbeat_needs_cat1_poll(void){return hb_pending;}
void pm_standby_enter(void){++entered;}
void pm_standby_exit(void){++exited;}
void pm_standby_exit_for_sleep(void){++exited;}
uint8_t pm_sleep_enter(void){++sleeps;if(!conn_peer)pm_notify_disconnected();return 1;}
void rc_cat1_init(void){}
void sdk_timer_resume(void){++resumes;}
void sdk_timer_pause(void){}
void ble_adv_start_by_bonding(void){++restarts;}
int main(void){
 pm_state_init();assert(pm_state_get()==PM_STATE_SILENT);
 now_ms=59000;pm_activity_notify(PM_ACTIVITY_KEY);now_ms=60001;pm_state_process();assert(!sleeps);
 bonds=1;pm_state_sync_after_ble_init();assert(pm_state_get()==PM_STATE_RECONNECTING);
 pm_notify_connected();assert(pm_state_get()==PM_STATE_WORKING);

 /* 硬阻止：红外 / OTA / 键值下载 / 语音 —— 无条件拒绝低功耗 */
 ir_busy=true;now_ms=100000;pm_state_process();assert(!entered);
 pm_state_transition(PM_STATE_SLEEP);assert(!sleeps);ir_busy=false;
 ota_busy=1;pm_state_transition(PM_STATE_SLEEP);assert(!sleeps);ota_busy=0;
 upg_busy_mock=1;pm_state_transition(PM_STATE_STANDBY);assert(!entered);
 pm_state_transition(PM_STATE_SLEEP);assert(!sleeps);
 now_ms+=600000;pm_state_process();assert(!entered&&pm_state_get()==PM_STATE_WORKING);
 upg_busy_mock=0;
 /* APP 停在键值下载页（UPG 通知已订阅）：文件之间的空档同样不进待机/休眠 */
 upg_sub_mock=1;pm_state_transition(PM_STATE_STANDBY);assert(!entered);
 pm_state_transition(PM_STATE_SLEEP);assert(!sleeps);
 now_ms+=600000;pm_state_process();assert(!entered&&pm_state_get()==PM_STATE_WORKING);
 upg_sub_mock=0;
 g_audio_pcm_enabled=1;pm_state_transition(PM_STATE_STANDBY);assert(!entered);g_audio_pcm_enabled=0;

 /* 软阻止（CAT1 待发）：先拒绝，等满 PM_CAT1_WAIT_BEFORE_SLEEP_MS 后放行，
  * 数据留在队列里，避免 4G 无网时永远不休眠 */
 modem_busy=1;pm_state_transition(PM_STATE_STANDBY);assert(!entered);
 now_ms+=PM_CAT1_WAIT_BEFORE_SLEEP_MS-1u;pm_state_transition(PM_STATE_STANDBY);assert(!entered);
 now_ms+=2u;pm_state_transition(PM_STATE_STANDBY);assert(entered==1);
 pm_activity_notify(PM_ACTIVITY_KEY);assert(exited==1&&pm_state_get()==PM_STATE_WORKING);

 /* 软阻止消失后窗口复位，下一次重新计时 */
 modem_busy=0;pm_state_transition(PM_STATE_STANDBY);assert(entered==2);
 pm_activity_notify(PM_ACTIVITY_KEY);assert(exited==2);
 hb_pending=1;pm_state_transition(PM_STATE_STANDBY);assert(entered==2);
 hb_pending=0;pm_state_transition(PM_STATE_STANDBY);assert(entered==3);
 pm_activity_notify(PM_ACTIVITY_KEY);assert(exited==3);

 /* 时间回绕 */
 now_ms=0xfffffff0u;pm_activity_notify(PM_ACTIVITY_KEY);now_ms=0x20;assert(pm_get_idle_ms()==48);
 pm_state_transition(PM_STATE_STANDBY);assert(entered==4);
 pm_activity_notify(PM_ACTIVITY_KEY);assert(exited==4&&pm_state_get()==PM_STATE_WORKING);

 pm_state_transition(PM_STATE_STANDBY);assert(entered==5);
 assert(standby_params==0); /* STANDBY -> SLEEP 不重复请求已经生效的待机参数 */
 g_pairing_active=true;pm_state_transition(PM_STATE_SLEEP);
 assert(sleeps==1&&resumes==1&&restarts==1&&!g_pairing_active&&pm_state_get()==PM_STATE_RECONNECTING);
 assert(exited==5);
 pm_notify_connected();assert(pm_state_get()==PM_STATE_WORKING);
 conn_peer=(peer_t)1;
 now_ms+=200000;pm_state_transition(PM_STATE_STANDBY);assert(entered==6);
 pm_state_transition(PM_STATE_SLEEP);
 assert(sleeps==2&&working_restores==1&&restarts==1&&standby_params==0&&pm_state_get()==PM_STATE_WORKING);
 /* 从 WORKING 直接休眠才请求待机参数，保持连接唤醒后延时恢复工作参数。 */
 pm_state_transition(PM_STATE_SLEEP);
 assert(sleeps==3&&standby_params==1&&working_restores==2&&pm_state_get()==PM_STATE_WORKING);
 /* APP 只连接模式：触发时主动断掉 STB 链路，旧绑定仍在也不能切回连态；手机断开后
  * 真实 ble_gap_disconnected() 已先清 app 标志，再通知 PM 才按绑定回连。 */
 app_connect_active=true;pm_notify_disconnected();assert(pm_state_get()==PM_STATE_PAIRING);
 app_connect_active=false;pm_notify_connected();assert(pm_state_get()==PM_STATE_WORKING);
 pm_notify_disconnected();assert(pm_state_get()==PM_STATE_RECONNECTING);
 pm_notify_connected();assert(pm_state_get()==PM_STATE_WORKING);
 puts("PM: SILENT/bond sync, IR/OTA/UPG/voice hard guards, CAT1 soft guard bounded then allowed, "
      "window reset, standby exit before sleep, retained-connection wake (skip duplicate standby, delayed working restore), retained-stack reconnect PASS");
 return 0;}
