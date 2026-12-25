#include "mock_merge.h"
#include "heartbeat.c"
static unsigned powered,ready,queues,queue_fail,power_calls;
static pm_state_t state=PM_STATE_WORKING;
pm_state_t pm_state_get(void){return state;}
uint8_t rc_cat1_udp_is_ready(void){return ready;}
uint8_t rc_cat1_is_powered(void){return powered;}
void rc_cat1_power_up(void){powered=1;++power_calls;}
int remote_queue_tag0A_heartbeat(void){++queues;return queue_fail?-2:0;}
uint8_t cat1_modem_is_busy(void){return modem_busy;}
int main(void){uint32_t due;unsigned n;
 heartbeat_init();assert(heartbeat_enabled());due=s_next_due_ms;now_ms=100;
 heartbeat_set_period_s(1800);assert(s_next_due_ms==due);
 heartbeat_set_period_s(2);due=s_next_due_ms;now_ms=due;state=PM_STATE_STANDBY;
 heartbeat_poll();assert(heartbeat_pending()&&!powered&&!queues);
 state=PM_STATE_WORKING;modem_busy=1;heartbeat_poll();assert(!powered);modem_busy=0;
 ota_busy=1;heartbeat_poll();assert(!powered);ota_busy=0;
 heartbeat_poll();assert(powered&&s_pending==2&&heartbeat_needs_cat1_poll());
 heartbeat_set_period_s(3);assert(s_pending==2);n=power_calls;heartbeat_poll();assert(power_calls==n);
 ready=1;queue_fail=1;heartbeat_on_udp_ready();assert(s_pending==1);
 heartbeat_poll();assert(s_pending==1);queue_fail=0;heartbeat_poll();assert(!heartbeat_pending());
 /* V1.3：on_udp_ready 不再直接入队（Tag0x0A 需先采集定位），故此处为 3 次 */
 now_ms=s_next_due_ms;heartbeat_poll();assert(!heartbeat_pending()&&queues==3);
 /* V1.3 新增门控：定位采集未完成时不得组帧，且必须继续推进 CAT1 poll */
 s_pending=1;mock_cellinfo_busy=1;n=queues;now_ms=s_next_due_ms;heartbeat_poll();
 assert(queues==n&&heartbeat_pending()&&heartbeat_needs_cat1_poll());
 mock_cellinfo_busy=0;heartbeat_poll();assert(queues==n+1&&!heartbeat_pending());
 heartbeat_set_period_s(0);now_ms+=999999;heartbeat_poll();assert(!heartbeat_due()&&!heartbeat_pending());
 now_ms=0xFFFFFF00u;heartbeat_set_period_s(1);now_ms+=999;assert(!heartbeat_due());now_ms++;assert(heartbeat_due());
 powered=0;ready=0;heartbeat_set_period_s(1);now_ms=s_next_due_ms;heartbeat_poll();n=power_calls;
 for(unsigned j=0;j<10;j++){now_ms=s_next_due_ms;heartbeat_poll();assert(s_pending==2&&power_calls==n);}
 powered=0;heartbeat_poll();assert(!heartbeat_pending());
 /* 86400 s (24 h) expires exactly at 24 h: longer than the old 23.3 h raw clock wrap. */
 now_ms=1000u;heartbeat_set_period_s(86400ul);due=s_next_due_ms;
 assert(due==1000u+86400000u);
 now_ms=due-1u;assert(!heartbeat_due());now_ms=due;assert(heartbeat_due());
 /* Above the signed 32-bit limit the period clamps to 2147483 s (~24.8 days), not ~49 days. */
 now_ms=500u;heartbeat_set_period_s(4294967ul);
 assert(heartbeat_get_period_s()==2147483u);assert(s_next_due_ms==500u+2147483000u);
 now_ms=s_next_due_ms-1u;assert(!heartbeat_due());now_ms=s_next_due_ms;assert(heartbeat_due());
 puts("heartbeat: unchanged period, standby deferral, OTA/CAT1 exclusion, setup protection, queue-full retry, cellinfo gate, disable, clock wrap, 86400s period, signed-limit clamp PASS");return 0;}
