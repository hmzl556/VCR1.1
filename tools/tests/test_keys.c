#include "mock_app.h"
#include "task_keyscan.c"
#define OTA_DL_IDLE 0
#define OTA_LED_ON_MS 1000U
#define OTA_LED_OFF_MS 300U
static unsigned s_dl_phase=2,s_led_blink_active,s_dl_led_on;
static uint32_t s_dl_led_last_ms;
static uint32_t udp_ota_now_ms(void){return now_ms;}
#include "actual_ota_led.h"
void combo_key_process(uint32_t t,const uint32_t hw[5]){(void)t;(void)hw;}
bool combo_key_is_idle(void){return combo_idle;}
bool ir_learn_is_active(void){return learn_active;}
bool ir_learn_start(void){learn_active=true;return true;}
void ir_learn_stop(void){if(learn_active){learn_active=false;task_keyscan_ir_learn_result(IR_LEARN_EVT_CANCELED,0,0);}}
void ir_learn_process(void){}
const ir_raw_t *ir_learn_wave(void){return 0;}
void ir_learn_discard(void){}
bool ir_wave_store_save(unsigned k,const ir_raw_t *w){(void)k;(void)w;return store_ok;}
static unsigned learned_test_key,tx_fail;
bool ir_wave_store_has(unsigned k){return k==learned_test_key;}
void ir_learn_set_target(uint8_t k){last_target=k;}
uint8_t ir_learn_get_target(void){return (uint8_t)last_target;}
bool ir_wave_store_clear(void){return clear_ok;}
static unsigned tv_ir_presses;
bool ir_send_key(uint8_t k){last_ir_key=k;++ir_presses;return !tx_fail;}
bool ir_send_key_tv(uint8_t k){last_ir_key=k;++ir_presses;++tv_ir_presses;return !tx_fail;}
/* 低电告警红外码桩（真实实现在 ir_key_map.c，test_tx 会编译它） */
unsigned ir_lowbat_calls;
bool ir_send_low_battery(void){++ir_lowbat_calls;return true;}
void ir_tx_process(void){}
void ir_tx_repeat(uint8_t k){(void)k;++ir_repeats;}
void ir_tx_release(void){}
static unsigned ir_pending_mock;
bool ir_tx_pending(void){return ir_pending_mock!=0u;}
void ir_user_reset(void){}
static void scan(unsigned t,unsigned mask,unsigned event_key){now_ms=t;keys=mask;key_receive=event_key;task_keyscan_process();}
int main(void){unsigned i;
 pm_value=PM_STATE_RECONNECTING;
 scan(0,1u<<2,2);scan(20,1u<<2,0);
 assert(ir_presses==0&&hid_presses==1&&last_hid_key==1&&last_rc_key==1&&last_rc_usage==1&&wakeup_calls==1);
 scan(5020,1u<<2,0);assert(s_ir_learn_mode==IR_LEARN_MODE_OFF); /* left STB power never learns */
 scan(5030,0,0);scan(5050,0,0);
 scan(5100,2,1);scan(5120,2,0);assert(ir_presses==0&&hid_presses==1&&wakeup_calls==1);
 assert(led1==1&&led2==0);scan(5219,2,0);assert(led1==1);
 /* 电视电源键按下只给 200ms 红脉冲：熄灭后才与「长按 5s 学习模式常亮」区分 */
 scan(5319,2,0);assert(led1==1);
 scan(5320,2,0);assert(led1==0);
 scan(10119,2,0);assert(led1==0);
 i=hid_releases;
 scan(10120,2,0);assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY&&hid_releases==i&&led1==1);
 scan(10130,2,1);assert(!learn_active);
 scan(10140,0,0);scan(10150,2,1);assert(learn_active&&last_target==1);
 learn_active=false;modem_busy=1;task_keyscan_ir_learn_result(IR_LEARN_EVT_DONE,0x51,0xDC);
 assert(s_ir_learn_mode==IR_LEARN_MODE_SAVING);modem_busy=0;scan(10150,0,0);
 assert(s_ir_learn_mode==IR_LEARN_MODE_FEEDBACK&&s_ir_feedback_left==6);
 for(i=1;i<=6;i++)scan(10150+500*i,0,0);
 assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY&&led1==1);
 scan(13160,1u<<11,11);assert(learn_active&&last_target==11);
 learn_active=false;store_ok=false;task_keyscan_ir_learn_result(IR_LEARN_EVT_DONE,0x51,0x37);
 assert(s_ir_feedback_left==10);for(i=1;i<=10;i++)scan(13160+100*i,0,0);
 assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY);
 /* 外壳背面说明：学习模式下按语音键退出，指示灯熄灭。
  * 语音键不在可学习白名单内，按下即结束当前学习会话，而不是被静默忽略。 */
 scan(14160,1u<<16,16);assert(!learn_active&&s_ir_learn_mode==IR_LEARN_MODE_OFF&&led1==0);scan(14160,0,0);
 /* 重新进入学习模式（等价于长按电视电源 5s 后的 WAIT_KEY），继续验证键白名单 */
 s_ir_learn_mode=IR_LEARN_MODE_WAIT_KEY;s_ir_learn_mode_ts_ms=14160;
 s_ir_wait_release=false;s_ir_learn_led_on=true;led1=1;
 scan(14161,0,0);scan(14161,1u<<23,23);assert(!learn_active);scan(14162,0,0);scan(14163,1u<<10,10);assert(learn_active);ota_busy=1;scan(14170,1u<<23,0);
 assert(!learn_active&&s_ir_learn_mode==IR_LEARN_MODE_OFF);ota_busy=0;scan(14180,0,0);
 /* TV short sends only on release, never repeats or sends on learning entry. */
 i=ir_presses;scan(14181,2,1);scan(14201,2,0);assert(ir_presses==i);
 scan(14202,0,0);scan(14232,0,0);assert(ir_presses==i+1&&last_ir_key==1);
 /* No action from released debounce candidates. */
 i=hid_presses;scan(14240,1u<<3,3);scan(14260,0,0);assert(hid_presses==i);
 /* Interrupted voice is stopped and releases its reports when combo takes over. */
 scan(14300,1u<<16,16);scan(14320,1u<<16,0);scan(14370,1u<<16,0);assert(voice_starts==1);
 combo_idle=false;scan(14380,(1u<<16)|(1u<<7),0);assert(voice_stops==1);combo_idle=true;scan(14390,0,0);
 /* Failed persistent reset must not clear BLE bonding. */
 clear_ok=false;scan(15100,(1u<<13)|(1u<<7),0);scan(18100,(1u<<13)|(1u<<7),0);
 scan(18110,0,0);scan(18120,1u<<3,3);assert(factory_rst_state==FACTORY_RST_CANCELLED&&bond_clears==0);
 modem_busy=1;hid_order_len=0;
 s_hid_key_sent=true;task_keyscan_hid_send_release(0);
 s_hid_key_sent=true;task_keyscan_hid_send_press(4);
 s_hid_key_sent=true;task_keyscan_hid_send_release(0);
 modem_busy=0;task_keyscan_hid_flush_deferred();
 assert(hid_order_len==3&&memcmp(hid_order,"RPR",3)==0);
 scan(30000,0,0);scan(30010,0,0);learned_test_key=16;
 i=voice_starts;scan(30100,1u<<16,16);scan(30120,1u<<16,0);scan(30200,1u<<16,0);assert(voice_starts==i+1);
 scan(30210,0,0);scan(30240,0,0);
 connected=false;learned_test_key=11;i=ir_repeats;scan(31000,1u<<11,11);scan(31020,1u<<11,0);scan(31300,1u<<11,0);assert(ir_repeats==i);
 scan(31420,1u<<11,0);assert(ir_repeats==i+1);scan(31430,0,0);scan(31460,0,0);learned_test_key=0;
 connected=false;i=ir_presses;scan(32000,1u<<2,2);scan(32020,1u<<2,0);
 assert(ir_presses==i+1&&last_ir_key==2);scan(32030,0,0);scan(32060,0,0);
 /* Even a stale voice record cannot suppress Bluetooth voice. No BLE
  * recipient means neither microphone nor voice IR is started. */
 connected=true;learned_test_key=16;tx_fail=1;i=voice_starts;
 scan(33000,1u<<16,16);scan(33020,1u<<16,0);scan(33100,1u<<16,0);assert(voice_starts==i+1);
 scan(33110,0,0);scan(33150,0,0);connected=false;learned_test_key=0;tx_fail=0;i=voice_starts;
 scan(34000,1u<<16,16);scan(34020,1u<<16,0);scan(34100,1u<<16,0);assert(voice_starts==i);
 scan(34110,0,0);scan(34150,0,0);
 /* Learned ordinary keys use HID when connected; IR only when disconnected.
  * P5：显式双控模式，先固定回机顶盒，避免前面用例留下的电视模式影响判定。 */
 task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
 connected=true;learned_test_key=11;i=ir_presses;
 {unsigned h=hid_presses;
 scan(35000,1u<<11,11);scan(35020,1u<<11,0);
 assert(hid_presses==h+1&&last_hid_key==11&&ir_presses==i);
 scan(35500,1u<<11,0);assert(ir_presses==i);
 scan(35510,0,0);scan(35550,0,0);}
 learned_test_key=0;
 /* Every remaining non-power learned key preserves its Bluetooth mapping.
  * K12（电视机业务）按表 B.1 固定切电视并只发红外，不在此列；K23（机顶盒业务/直播）
  * 在目标1机顶盒模式下走 HID，但每次还必须同时给电视发切信源红外（客户2026-12-28要求）。 */
 {unsigned list[2]={23,11},n;
 for(n=0;n<2;n++){
  unsigned k=list[n],t=36000+n*1000,h=hid_presses,ir=ir_presses,v=tv_ir_presses;
  connected=true;learned_test_key=k;
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  scan(t,1u<<k,k);scan(t+20,1u<<k,0);
  if(k==23)assert(hid_presses==h+1&&last_hid_key==k&&ir_presses==ir+1&&tv_ir_presses==v+1);
  else assert(hid_presses==h+1&&last_hid_key==k&&ir_presses==ir&&tv_ir_presses==v);
  scan(t+30,0,0);scan(t+70,0,0);
  connected=false;ir=ir_presses;v=tv_ir_presses;
  scan(t+100,1u<<k,k);scan(t+120,1u<<k,0);
  if(k==23)assert(ir_presses==ir+2&&tv_ir_presses==v+1&&last_ir_key==k&&hid_presses==h+1);
  else assert(ir_presses==ir+1&&tv_ir_presses==v&&last_ir_key==k&&hid_presses==h+1);
  scan(t+130,0,0);scan(t+170,0,0);
 }
 learned_test_key=0;}
 /* A UART transaction may span several short key presses: preserve FIFO. */
 connected=true;modem_busy=1;key_active=0;hid_order_len=0;hid_defer_clear();
 for(i=0;i<4;i++){s_hid_key_sent=true;task_keyscan_hid_send_press(4+i);s_hid_key_sent=true;task_keyscan_hid_send_release(0);}
 assert(s_hid_count==8&&!hid_order_len);modem_busy=0;while(s_hid_count)task_keyscan_hid_flush_deferred();
 assert(hid_order_len==8&&!memcmp(hid_order,"PRPRPRPR",8));
 modem_busy=1;hid_order_len=0;
 for(i=0;i<20;i++){s_hid_key_sent=true;task_keyscan_hid_send_press(4);s_hid_key_sent=true;task_keyscan_hid_send_release(0);}
 assert(s_hid_reset_pending);modem_busy=0;while(s_hid_count||s_hid_reset_pending)task_keyscan_hid_flush_deferred();
 assert(hid_order[0]=='R'&&hid_order[1]=='R'&&hid_order[hid_order_len-1]=='R');
 /* K23 TV->STB dual control: HID press must wait until the TV IR frame releases
  * its waveform buffer, otherwise the GATT notify heap probe returns 17. */
 connected=true;modem_busy=0;hid_order_len=0;hid_defer_clear();
 {unsigned h=hid_presses;ir_pending_mock=1;
  s_hid_key_sent=true;task_keyscan_hid_send_press(23);
  assert(hid_presses==h&&s_hid_count==1);
  task_keyscan_hid_flush_deferred();
  assert(hid_presses==h&&s_hid_count==1);
  ir_pending_mock=0;task_keyscan_hid_flush_deferred();
  assert(hid_presses==h+1&&last_hid_key==23&&s_hid_count==0);}
 /* A release arriving before IR finishes stays behind the deferred press. */
 hid_order_len=0;hid_defer_clear();
 ir_pending_mock=1;s_hid_key_sent=true;task_keyscan_hid_send_press(23);
 s_hid_key_sent=true;task_keyscan_hid_send_release(0);
 assert(s_hid_count==2&&!hid_order_len);
 ir_pending_mock=0;while(s_hid_count)task_keyscan_hid_flush_deferred();
 assert(hid_order_len==2&&memcmp(hid_order,"PR",2)==0);
 /* A wake red LED survives outside the normal key state machine unless
  * combo cancellation/release explicitly clears it. Preserve blue ownership. */
 combo_idle=false;led1=1;led2=1;key_state=KEY_STATE_IDLE;
 scan(50000,(1u<<7)|(1u<<8),0);assert(s_ir_suppress_until_release);
 combo_idle=true;scan(50020,0,0);assert(!led1&&led2==1&&!s_ir_suppress_until_release);
 led1=1;scan(50030,0,0);assert(!led1&&led2==1);
 /* The same idle cleanup must not overwrite solid learning indication. */
 s_ir_learn_mode=IR_LEARN_MODE_WAIT_KEY;s_ir_learn_mode_ts_ms=50040;led1=0;
 scan(50040,0,0);assert(led1==1);s_ir_learn_mode=IR_LEARN_MODE_OFF;
 scan(50050,0,0);assert(!led1);
 /* During OTA the blue LED blinks slowly (on 1s / off 300ms) and keyscan must
  * not disturb it: no-key cleanup, press/release and learning cancellation are
  * all suppressed while the session is busy. */
 ota_busy=1;led1=0;led2=1;s_dl_phase=2;s_dl_led_on=1;s_dl_led_last_ms=60000;
 for(i=0;i<1400;i++){
  unsigned mask=(i>=250&&i<280)?(1u<<3):0;
  unsigned expected=((i%1300)<1000)?1u:0u;
  scan(60000+i,mask,i==250?4:0);udp_ota_download_led_poll();
  assert(led2==expected&&led1==0);
  scan(60000+i,mask,0);assert(led2==expected&&led1==0);
 }
 /* Direct ordinary on/off requests are suppressed on both colours while OTA owns them. */
 led1=0;led2=1;task_keyscan_red_led(true);assert(!led1&&led2==1);
 led1=1;task_keyscan_red_led(false);assert(led1);
 led2=1;task_keyscan_blue_led(false);assert(led2==1);
 led2=0;task_keyscan_blue_led(true);assert(led2==0);
 ota_busy=0;task_keyscan_red_led(false);assert(!led1);
 task_keyscan_red_led(true);assert(led1);scan(60700,0,0);assert(!led1);
 /* Key-download failure code: RED LED blinks N times (250ms on/off), holds LED1
  * against ordinary writes while counting, then stays quiet for a settle window
  * so the key-confirmation lamp cannot smear the count. Blue is forced off too:
  * two lamps blinking together make the count unreadable on site. */
 ota_busy=0;upg_busy_mock=0;led1=0;led2=0;
 task_keyscan_show_upg_error(5);assert(task_keyscan_upg_err_active());
 led1=1;task_keyscan_red_led(false);assert(led1==1);   /* counting owns the LED */
 {unsigned k,pulses=0,prev=0;
  for(k=0;k<12;k++){now_ms=70000u+k*250u;upg_err_blink_poll(now_ms);
   if(!prev&&led1)++pulses;prev=led1;}
  assert(pulses==5&&!led1&&task_keyscan_upg_err_active());}
 /* Settle window keeps other writers away, then it releases. */
 assert(task_keyscan_upg_err_active());
 now_ms+=UPG_ERR_LED_HOLD_MS;assert(!task_keyscan_upg_err_active());
 led1=0;task_keyscan_red_led(true);assert(led1==1);
 /* Blue is taken as well: a lit blue lamp next to the red count makes it unreadable. */
 led2=1;task_keyscan_show_upg_error(3);task_keyscan_blue_led(true);assert(led2==0);
 task_keyscan_blue_led(false);assert(led2==0);
 task_keyscan_show_upg_error(0);
 /* Code cleared -> blue works again. */
 task_keyscan_blue_led(true);assert(led2==1);led2=0;
 /* A new download start cancels any pending/active code. */
 task_keyscan_show_upg_error(9);assert(task_keyscan_upg_err_active());
 task_keyscan_show_upg_error(0);assert(!task_keyscan_upg_err_active()&&!led1);
 /* While the UPG session is still open the blink must wait (no LED fight). */
 upg_busy_mock=1;task_keyscan_show_upg_error(3);led1=0;
 now_ms+=1000u;upg_err_blink_poll(now_ms);assert(!led1&&task_keyscan_upg_err_active());
 upg_busy_mock=0;now_ms+=250u;upg_err_blink_poll(now_ms);assert(!led1); /* 首个半周期是暗 */
 now_ms+=250u;upg_err_blink_poll(now_ms);assert(led1);
 task_keyscan_show_upg_error(0);assert(!led1);
 /* MENU hold: short/early release never checks; preserve HID and repeat gate. */
 key_state=KEY_STATE_IDLE;key_active=0;factory_rst_state=FACTORY_RST_IDLE;
 s_ir_learn_mode=IR_LEARN_MODE_OFF;combo_idle=true;ota_busy=0;connected=true;
 hid_order_len=0;hid_defer_clear();manual_check_calls=0;
 i=hid_presses;scan(70000,1u<<18,18);scan(70020,1u<<18,0);
 assert(hid_presses==i+1&&last_hid_key==18);
 scan(75019,1u<<18,0);assert(manual_check_calls==0);
 scan(75020,1u<<18,0);assert(manual_check_calls==1&&hid_presses==i+1);
 scan(79020,1u<<18,0);assert(manual_check_calls==1);
 i=hid_releases;scan(79030,0,0);scan(79060,0,0);assert(hid_releases==i+1);
 scan(80000,1u<<18,18);scan(80020,1u<<18,0);
 scan(84900,0,0);scan(84930,0,0);assert(manual_check_calls==1);
 scan(85000,1u<<18,18);scan(85020,1u<<18,0);scan(90020,1u<<18,0);
 assert(manual_check_calls==2);scan(90030,0,0);scan(90060,0,0);
 /* Disconnected MENU still sends its ordinary IR, then manual check. */
 connected=false;i=ir_presses;scan(91000,1u<<18,18);scan(91020,1u<<18,0);
 scan(96020,1u<<18,0);assert(manual_check_calls==3&&ir_presses==i+1);
 scan(96030,0,0);scan(96060,0,0);
 ota_busy=1;scan(97000,1u<<18,18);scan(97020,1u<<18,0);scan(102020,1u<<18,0);
 assert(manual_check_calls==3);scan(102030,0,0);scan(102060,0,0);ota_busy=0;
 /* Combo takeover cancels pending single-key hold. */
 scan(103000,1u<<18,18);scan(103020,1u<<18,0);combo_idle=false;
 scan(108020,(1u<<18)|(1u<<10),0);assert(manual_check_calls==3);
 combo_idle=true;scan(108030,0,0);
 /* BLUE feedback has three complete 150ms on pulses, survives release. */
 connected=true;combo_idle=true;ota_busy=0;key_state=KEY_STATE_IDLE;key_active=0;
 hid_order_len=0;hid_defer_clear();s_ir_suppress_until_release=false;
 scan(110000,1u<<18,18);scan(110020,1u<<18,0);assert(led2==1);
 scan(115020,1u<<18,0);assert(s_menu_blue_active&&led2==0);
 scan(115030,0,0);scan(115060,0,0);assert(led2==0);
 for(i=1;i<=6;i++){
  scan(115020+150*i,0,0);assert(s_menu_blue_active&&led2==(i&1u));
  scan(115020+150*i+149,0,0);assert(led2==(i&1u));
 }
 scan(116070,0,0);assert(!s_menu_blue_active&&!led2);
 /* If MENU stays held, restore its original blue after the three pulses. */
 scan(117000,1u<<18,18);scan(117020,1u<<18,0);scan(122020,1u<<18,0);
 for(i=1;i<=7;i++)scan(122020+150*i,1u<<18,0);
 assert(!s_menu_blue_active&&led2==1);
 scan(123080,0,0);scan(123110,0,0);assert(!led2);
 /* OTA and special modes preempt feedback rather than being overwritten.
  * OTA owns blue now, so the MENU pulse stops but blue keeps its OTA level. */
 s_menu_blue_active=true;s_menu_blue_phase=1;s_menu_blue_ts=124000;ota_busy=1;led1=1;led2=1;
 scan(124000,0,0);assert(!s_menu_blue_active&&led2==1&&led1==1);ota_busy=0;
 s_menu_blue_active=true;s_menu_blue_phase=1;combo_idle=false;led2=1;
 scan(124010,(1u<<7)|(1u<<8),0);assert(!s_menu_blue_active&&led2==1);
 combo_idle=true;scan(124020,0,0);
 /* Reset shares VOL- with pairing but must reject every third key. */
 {uint32_t hw[5]={(1u<<13)|(1u<<7)|(1u<<12),0,0,0,0};
  factory_rst_state=FACTORY_RST_IDLE;
  factory_reset_process(130000,0,hw);factory_reset_process(133000,0,hw);
  assert(factory_rst_state==FACTORY_RST_IDLE);
  hw[0]=(1u<<13)|(1u<<7);factory_reset_process(134000,0,hw);
  assert(factory_rst_state==FACTORY_RST_COMBO_DETECT);
  hw[0]|=(1u<<12);factory_reset_process(137000,0,hw);
  assert(factory_rst_state==FACTORY_RST_IDLE);
 }
 /* 外壳背面说明 + GY/T 407 §6.2 e)：15s 内无操作自动退出，
  * 期间按语音键可提前退出。两条路径互不替代。
  * 用 ir_learn_mode_process 直接驱动，避免依赖按键状态机时序。 */
 {uint32_t hw0[5]={0,0,0,0,0};
  /* A) 空闲 15s：到点自动退出、灯灭 */
  s_ir_learn_mode=IR_LEARN_MODE_WAIT_KEY;s_ir_learn_mode_ts_ms=200000;
  s_ir_learn_led_ts_ms=200000;s_ir_learn_led_on=true;s_ir_wait_release=false;led1=1;keys=0;
  ir_learn_mode_process(214999,0,hw0);
  assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY);
  ir_learn_mode_process(215000,0,hw0);
  assert(s_ir_learn_mode==IR_LEARN_MODE_OFF&&led1==0);
  /* B) 15s 内按语音键：提前退出，不必等到 15s。
   *    注意 app_keyscan_read_key_id() 在 mock 里读全局 keys，必须一并设置。 */
  s_ir_learn_mode=IR_LEARN_MODE_WAIT_KEY;s_ir_learn_mode_ts_ms=220000;
  s_ir_learn_led_ts_ms=220000;s_ir_learn_led_on=true;s_ir_wait_release=false;led1=1;keys=0;
  ir_learn_mode_process(223000,0,hw0);            /* 空闲 3s，未到 15s */
  assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY);
  {uint32_t hwv[5]={(1u<<16),0,0,0,0};           /* 按下语音键 */
   keys=(1u<<16);
   ir_learn_mode_process(223010,15,hwv);
   assert(s_ir_learn_mode==IR_LEARN_MODE_OFF&&led1==0);}
  /* C) 语音键退出后不得泄漏到正常链路：不启动录音 */
  {unsigned v=voice_starts;
   s_ir_learn_mode=IR_LEARN_MODE_OFF;s_ir_suppress_until_release=true;
   scan(223020,(1u<<16),16);assert(voice_starts==v);
   scan(223030,0,0);scan(223060,0,0);assert(voice_starts==v);}
 }
 /* APP「控制模式」下发的控制目标：1~4 决定锁定与静默范围。
  * 目标 1 = 电视+机顶盒（可切）、2 = 电视电源+机顶盒、3 = 仅机顶盒、4 = 仅电视机。 */
 {
  unsigned t=230000;
  /* --- 目标 2：业务键不得切换模式，直播键仍发机顶盒 --- */
  connected=true;ctrl_target_mock=2u;task_keyscan_set_ctrl_target(2u);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
  {unsigned h=hid_presses,ir=ir_presses;
   scan(t,(1u<<12),12);scan(t+20,(1u<<12),0);assert(hid_presses==h&&ir_presses==ir); /* 电视业务静默 */
   scan(t+30,0,0);scan(t+70,0,0);
   scan(t+100,(1u<<23),23);scan(t+120,(1u<<23),0);                                  /* 直播不切换 */
   assert(hid_presses==h+1&&last_hid_key==23&&ir_presses==ir);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
   scan(t+130,0,0);scan(t+170,0,0);}
  /* 电视电源键在目标 2 仍发电视红外 */
  {unsigned ir=ir_presses;scan(t+200,2,1);scan(t+220,2,0);scan(t+230,0,0);scan(t+260,0,0);
   assert(ir_presses==ir+1&&last_ir_key==1);}
  /* task_keyscan_set_control_mode 在锁定目标下必须被忽略 */
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_TV);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
  /* --- 目标 3：仅机顶盒，电视电源键与电视业务键均静默 --- */
  t=235000;connected=true;ctrl_target_mock=3u;task_keyscan_set_ctrl_target(3u);
  {unsigned ir=ir_presses,h=hid_presses;
   scan(t,2,1);scan(t+20,2,0);assert(led1==1);                    /* 按键确认灯：静默也亮 */
   scan(t+30,0,0);scan(t+60,0,0);assert(ir_presses==ir);          /* 松开不发码 */
   scan(t+100,(1u<<12),12);scan(t+120,(1u<<12),0);
   assert(hid_presses==h&&ir_presses==ir);                        /* 电视业务静默 */
   scan(t+130,0,0);scan(t+170,0,0);
   /* 长按电视电源仍可进学习（学习入口不受控制目标影响） */
   scan(t+200,2,1);scan(t+240,2,0);      /* 消抖完成，进入 PRESSED */
   scan(t+5300,2,0);                     /* 长按 5s 触发学习入口 */
   assert(s_ir_learn_mode==IR_LEARN_MODE_WAIT_KEY);
   scan(t+5310,0,0);
   s_ir_learn_mode=IR_LEARN_MODE_OFF;s_ir_learn_led_ts_ms=t+5310;
   scan(t+5400,(1u<<16),16);scan(t+5420,(1u<<16),0);scan(t+5500,(1u<<16),0);
   scan(t+5510,0,0);scan(t+5560,0,0);
   /* 机顶盒电源键照常 */
   h=hid_presses;scan(t+5600,(1u<<2),2);scan(t+5620,(1u<<2),0);
   assert(hid_presses==h+1);scan(t+5630,0,0);scan(t+5670,0,0);}
  /* --- 目标 4：仅电视机，机顶盒侧静默、频道键改发电视码 --- */
  t=241000;connected=true;ctrl_target_mock=4u;task_keyscan_set_ctrl_target(4u);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_TV);
  {unsigned ir=ir_presses,h=hid_presses;
   scan(t,(1u<<2),2);scan(t+20,(1u<<2),0);assert(hid_presses==h&&ir_presses==ir); /* 机顶盒电源静默 */
   scan(t+30,0,0);scan(t+70,0,0);
   scan(t+100,(1u<<23),23);scan(t+120,(1u<<23),0);assert(hid_presses==h&&ir_presses==ir); /* 直播静默 */
   scan(t+130,0,0);scan(t+170,0,0);
   scan(t+200,(1u<<12),12);scan(t+220,(1u<<12),0);assert(hid_presses==h&&ir_presses==ir); /* 电视业务静默 */
   scan(t+230,0,0);scan(t+270,0,0);
   /* 频道+ 改发电视红外，不走 HID */
   scan(t+300,(1u<<17),17);scan(t+320,(1u<<17),0);
   assert(ir_presses==ir+1&&last_ir_key==17&&hid_presses==h);
   scan(t+330,0,0);scan(t+370,0,0);
   /* 电视电源键照常发电视红外 */
   {unsigned i2=ir_presses;scan(t+400,2,1);scan(t+420,2,0);scan(t+430,0,0);scan(t+460,0,0);
    assert(ir_presses==i2+1&&last_ir_key==1);}
   /* 语音静默：电视无蓝牙链路且目标 4 不允许 */
   {unsigned v=voice_starts;
    scan(t+500,(1u<<16),16);scan(t+520,(1u<<16),0);scan(t+600,(1u<<16),0);
    assert(voice_starts==v);scan(t+610,0,0);scan(t+660,0,0);}}
  /* --- 目标 1：恢复默认可切换 --- */
  t=246000;connected=true;ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  {unsigned h=hid_presses;
   scan(t,(1u<<12),12);scan(t+20,(1u<<12),0);   /* 电视业务：切电视并发电视红外 */
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_TV);
   scan(t+30,(1u<<12),0);scan(t+40,0,0);scan(t+70,0,0);
   {unsigned ir=ir_presses,v=tv_ir_presses;
    scan(t+100,(1u<<23),23);scan(t+120,(1u<<23),0);           /* 直播：电视模式先发电视帧，再切回机顶盒发 HID */
    assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
    assert(hid_presses==h+1&&ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==23);}
   scan(t+130,(1u<<23),0);scan(t+140,0,0);scan(t+200,0,0);scan(t+220,0,0);}
  /* 恢复出厂必须把控制目标清回出厂默认 2（电视机电源+机顶盒单控），不启用双控切换 */
  ctrl_target_mock=3u;ctrl_save_mock=0u;task_keyscan_set_ctrl_target(3u);
  clear_ok=true;store_ok=true;
  scan(250000,(1u<<13)|(1u<<7),0);scan(253000,(1u<<13)|(1u<<7),0);
  scan(253010,0,0);scan(253020,1u<<3,3);
  assert(ctrl_save_mock==1u&&ctrl_target_mock==2u);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
  /* 恢复出厂后 K12 不切电视，K23 只发机顶盒；K1 仍可单独控电视电源。
   * 确认后蓝灯亮 FACTORY_RST_LED_ON_MS(2s) 才回到 IDLE，按键用例放到 255.1s 后。 */
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(255100,0,0);scan(255140,0,0);
   scan(255200,(1u<<12),12);scan(255220,(1u<<12),0);
   assert(hid_presses==h&&ir_presses==ir&&tv_ir_presses==v);
   scan(255230,0,0);scan(255270,0,0);
   scan(255300,(1u<<23),23);scan(255320,(1u<<23),0);
   assert(hid_presses==h+1&&last_hid_key==23&&ir_presses==ir&&tv_ir_presses==v);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
   scan(255330,0,0);scan(255370,0,0);
   scan(255400,2,1);scan(255420,2,0);scan(255430,0,0);scan(255460,0,0);
   assert(ir_presses==ir+1&&last_ir_key==1&&tv_ir_presses==v+1&&hid_presses==h+1);}
  /* 只有 APP 重新设置目标 1 才恢复 K12 切换电视的双控能力 */
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  {unsigned ir=ir_presses,v=tv_ir_presses;
   scan(255500,(1u<<12),12);scan(255520,(1u<<12),0);
   assert(ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==12);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_TV);}
  scan(255530,(1u<<12),0);scan(255540,0,0);scan(255580,0,0);
 }
 /* 按键确认灯：确认按下即点亮，不再等路由结果；颜色由模式与蓝牙连接决定。
  *   语音键        -> 任何模式都蓝灯
  *   电视电源键    -> 红灯（任何模式都只控电视）
  *   电视模式      -> 红灯
  *   机顶盒已连    -> 蓝灯
  *   机顶盒未连    -> 红灯
  * 静默键（真的不发码）也必须亮，这正是本次改动的目的。 */
 {
  unsigned t=260000;
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  /* 先释放上一个用例残留的按键，确保从 IDLE 起步 */
  connected=true;scan(t-200,0,0);scan(t-160,0,0);
  /* 机顶盒 + 已连：普通键蓝灯 */
  led1=0;led2=0;
  scan(t,1u<<3,3);scan(t+20,1u<<3,0);
  assert(led1==0&&led2==1);
  scan(t+30,1u<<3,0);scan(t+40,0,0);scan(t+80,0,0);
  assert(led1==0&&led2==0);
  /* 机顶盒 + 未连：普通键红灯 */
  connected=false;led1=0;led2=0;
  scan(t+200,1u<<3,3);scan(t+220,1u<<3,0);
  assert(led1==1&&led2==0);
  scan(t+230,1u<<3,0);scan(t+240,0,0);scan(t+280,0,0);
  assert(led1==0&&led2==0);
  /* 语音键：未连蓝牙也蓝灯 */
  connected=false;led1=0;led2=0;
  scan(t+400,1u<<16,16);scan(t+420,1u<<16,0);
  assert(led1==0&&led2==1);
  scan(t+430,1u<<16,0);scan(t+440,0,0);scan(t+480,0,0);
  /* 电视模式：普通键红灯（含电视模式下静默的频道+） */
  connected=true;task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_TV);
  led1=0;led2=0;
  scan(t+600,1u<<17,17);scan(t+620,1u<<17,0);      /* 频道+ 电视模式静默 */
  assert(led1==1&&led2==0);
  scan(t+630,1u<<17,0);scan(t+640,0,0);scan(t+680,0,0);
  assert(led1==0&&led2==0);
  /* 语音键在电视模式下仍蓝灯 */
  led1=0;led2=0;
  scan(t+800,1u<<16,16);scan(t+820,1u<<16,0);
  assert(led1==0&&led2==1);
  scan(t+830,1u<<16,0);scan(t+840,0,0);scan(t+880,0,0);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  /* 目标 2：电视业务键静默，但确认灯照亮（机顶盒+已连 -> 蓝） */
  ctrl_target_mock=2u;task_keyscan_set_ctrl_target(2u);connected=true;
  led1=0;led2=0;
  scan(t+1000,1u<<12,12);scan(t+1020,1u<<12,0);
  assert(led1==0&&led2==1);
  scan(t+1030,1u<<12,0);scan(t+1040,0,0);scan(t+1080,0,0);
  /* 目标 4：机顶盒电源键静默，模式为电视，确认灯红灯 */
  ctrl_target_mock=4u;task_keyscan_set_ctrl_target(4u);connected=true;
  led1=0;led2=0;
  scan(t+1200,1u<<2,2);scan(t+1220,1u<<2,0);
  assert(led1==1&&led2==0);
  scan(t+1230,1u<<2,0);scan(t+1240,0,0);scan(t+1280,0,0);
  assert(led1==0&&led2==0);
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
 }
 /* 低电告警（歌华 V2.5 第12章）：按下照常生效，释放后发告警 + 闪灯 3 次 + 休眠。
  * 蓝牙已连走厂商报告 0xB0（蓝灯），未连或未使能则回退红外 0xC3（红灯）。 */
 {
  unsigned t=270000, h, x, k;
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  connected=true;vendor_lowbat_ok=1u;bat_low_mock=1u;
  s_low_bat_flags=0;s_low_bat_left=0;s_low_bat_pending=false;
  pm_value=PM_STATE_WORKING;
  scan(t-200,0,0);scan(t-160,0,0);          /* 从 IDLE 起步 */
  h=hid_presses;x=vendor_lowbat_calls;
  scan(t,1u<<3,3);scan(t+20,1u<<3,0);
  assert(hid_presses==h+1);                 /* 低电不拦截按键 */
  assert(vendor_lowbat_calls==x);           /* 未释放前不告警 */
  scan(t+30,1u<<3,0);scan(t+55,0,0);        /* 距上次按键事件 25ms ≥20ms，判定释放 */
  assert(vendor_lowbat_calls==x+1);         /* 走 BLE 报告 */
  /* 3 次闪烁 = 6 个半周期，亮/灭各 250ms；蓝灯 */
  h=hid_releases;
  for(k=1;k<=6;k++){
   scan(t+55+250*k,0,0);
   if(k==1) assert(hid_releases==h+1);      /* 第一个半周期补发键盘释放 */
   if(k==6) assert(led2==0);               /* 结束熄灭 */
   else assert(led2==((k&1u)?1:0));
  }
  assert(pm_value==PM_STATE_SLEEP);          /* 告警后休眠 */
  assert(ir_lowbat_calls==0);                /* 未走红外 */
  /* 同一次上电只告警一次 */
  pm_value=PM_STATE_WORKING;x=vendor_lowbat_calls;
  scan(t+3000,1u<<3,3);scan(t+3020,1u<<3,0);scan(t+3030,1u<<3,0);scan(t+3060,0,0);
  assert(vendor_lowbat_calls==x&&s_low_bat_left==0);
  /* 蓝牙发送失败 → 回退红外 0xC3，红灯闪 */
  s_low_bat_flags=0;s_low_bat_left=0;s_low_bat_pending=false;
  vendor_lowbat_ok=0u;x=ir_lowbat_calls;led1=0;led2=0;
  pm_value=PM_STATE_WORKING;
  scan(t+4000,1u<<3,3);scan(t+4020,1u<<3,0);scan(t+4030,1u<<3,0);scan(t+4055,0,0);
  assert(ir_lowbat_calls==x+1);              /* 回退红外 */
  scan(t+4055+250,0,0);assert(led1==1&&led2==0);   /* 红灯闪 */
  scan(t+4055+500,0,0);assert(led1==0);
  for(k=3;k<=6;k++)scan(t+4055+250*k,0,0);
  assert(pm_value==PM_STATE_SLEEP&&led1==0);
  bat_low_mock=0;vendor_lowbat_ok=1u;
 }
 /* 充电中低电告警让位：按键仍可用，但不发低电报告、不闪灯、不强制休眠；
  * 已开始的闪灯在充电接入后立即取消，并补发蓝牙键盘释放。 */
 {
  unsigned t=280000, h, x, irx;
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  connected=true;vendor_lowbat_ok=1u;bat_low_mock=1u;bat_charge_mock=1u;
  s_low_bat_flags=0;s_low_bat_left=0;s_low_bat_pending=false;
  pm_value=PM_STATE_WORKING;led1=0;led2=0;
  scan(t-200,0,0);scan(t-160,0,0);
  h=hid_presses;x=vendor_lowbat_calls;irx=ir_lowbat_calls;
  scan(t,1u<<3,3);scan(t+20,1u<<3,0);scan(t+30,1u<<3,0);scan(t+55,0,0);
  assert(hid_presses==h+1);
  assert(vendor_lowbat_calls==x&&ir_lowbat_calls==irx);
  assert(s_low_bat_left==0&&pm_value==PM_STATE_WORKING);
 }
 {
  unsigned t=285000, rel, x;
  s_low_bat_flags=0;s_low_bat_left=0;s_low_bat_pending=false;
  pm_value=PM_STATE_WORKING;led1=0;led2=0;bat_charge_mock=0;
  scan(t-200,0,0);scan(t-160,0,0);
  x=vendor_lowbat_calls;
  scan(t,1u<<3,3);scan(t+20,1u<<3,0);scan(t+30,1u<<3,0);scan(t+55,0,0);
  assert(vendor_lowbat_calls==x+1&&s_low_bat_left==LOW_BAT_BLINK_HALVES);
  rel=hid_releases;
  bat_charge_mock=1u;
  scan(t+56,0,0);
  assert(s_low_bat_left==0&&pm_value==PM_STATE_WORKING);
  assert(hid_releases==rel+1);             /* 补发 0xB0 键盘释放 */
  assert(led1==0&&led2==0);                /* 不残留低电闪灯 */
  assert(vendor_lowbat_calls==x+1);        /* 不重复告警 */
  bat_charge_mock=0;bat_low_mock=0;s_low_bat_flags=0;s_low_bat_left=0;s_low_bat_pending=false;
 }
 /* 只下载了电视机键值（tv_only：有 irtv、无 irstb/blestb）：
  * 2026-12-22 起只在"本次上电刚下载完 irtv"后临时生效（task_keyscan_note_irtv_download）；
  * 重启/恢复出厂后 s_ctrl_flags=0 → 回到默认机顶盒模式（HID），不会每次开机都强制发电视红外；
  * 刚下载完电视键值时要控电视，灯也要显示红灯（与实际发码一致）。 */
 {
  unsigned t=290000;
  pm_value=PM_STATE_WORKING;connected=true;
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);   /* 目标 1，模式回机顶盒 */
  s_ctrl_flags=0u;                                       /* 模拟上电/重启后：无任何易失标志 */
  scan(t-200,0,0);scan(t-160,0,0);
  ir_dl_mock=1u;ir_dl_tv_only=1u;
  /* A) 重启后未下载过、未切换过：默认机顶盒模式，普通键走 HID，蓝灯 */
  assert(!keys_are_tv_only());
  {unsigned h=hid_presses,ir=ir_presses;uint8_t m=task_keyscan_control_mode();
   scan(t,1u<<3,3);scan(t+20,1u<<3,0);
   assert(hid_presses==h+1&&ir_presses==ir&&task_keyscan_control_mode()==m);
   assert(m==TASK_KEYSCAN_MODE_STB&&led1==0&&led2==1);}
  scan(t+30,1u<<3,0);scan(t+40,0,0);scan(t+80,0,0);
  /* B) 本次上电刚下载完 irtv：临时走电视红外，不发 HID，红灯 */
  task_keyscan_note_irtv_download();
  assert(keys_are_tv_only());
  {unsigned h=hid_presses,ir=ir_presses;
   scan(t+100,1u<<3,3);scan(t+120,1u<<3,0);
   assert(hid_presses==h&&ir_presses==ir+1&&task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
   assert(led1==1&&led2==0);}
  scan(t+130,1u<<3,0);scan(t+140,0,0);scan(t+180,0,0);
  /* C) tv_only 状态下按直播键 K23：正在控电视，按脚注 c 先用下载的 irtv 给电视发一帧，
   *    再切机顶盒发 HID（蓝灯），并让 tv_only 让位 */
  {unsigned h=hid_presses, ir=ir_presses, v=tv_ir_presses;
   scan(t+200,1u<<23,23);scan(t+220,1u<<23,0);
   assert(ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==23);
   assert(hid_presses==h+1&&last_hid_key==23);
   assert((s_ctrl_flags&CTRL_FLAG_USER_SET)!=0u);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB&&!keys_are_tv_only());
   assert(led1==0&&led2==1);}
  scan(t+230,1u<<23,0);scan(t+240,0,0);scan(t+280,0,0);
  /* D) 再模拟刚下载完 irtv（只剩 tv_only 标志）：按电视机业务键 K12 切电视并置用户标记，
   *    走电视红外（下载层由 ir_send_key_tv 负责，这里核对确实调用了电视通路） */
  s_ctrl_flags=CTRL_FLAG_TV_DL_TVONLY;
  assert(keys_are_tv_only());
  {unsigned ir=ir_presses, v=tv_ir_presses;
   scan(t+300,1u<<12,12);scan(t+320,1u<<12,0);
   assert(ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==12);}
  assert((s_ctrl_flags&CTRL_FLAG_USER_SET)!=0u&&!keys_are_tv_only()
         &&task_keyscan_control_mode()==TASK_KEYSCAN_MODE_TV);
  assert(led1==1&&led2==0);
  scan(t+330,1u<<12,0);scan(t+340,0,0);scan(t+380,0,0);
  /* E) 电视模式下按直播键 K23：按表 B.1 脚注 c 先向电视发一帧，再切回机顶盒发 HID；
   *    即使仍只有 irtv，tv_only 也必须让位。 */
  {unsigned h=hid_presses, ir=ir_presses, v=tv_ir_presses;
   scan(t+400,1u<<23,23);scan(t+420,1u<<23,0);
   assert(ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==23);
   assert(hid_presses==h+1&&last_hid_key==23);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB&&!keys_are_tv_only());}
  scan(t+430,1u<<23,0);scan(t+440,0,0);scan(t+480,0,0);
  /* F) 普通键回到机顶盒：走 HID，一帧电视红外都不发，蓝灯 */
  {unsigned h=hid_presses,ir=ir_presses;
   scan(t+600,1u<<3,3);scan(t+620,1u<<3,0);
   assert(hid_presses==h+1&&ir_presses==ir&&led1==0&&led2==1);}
  scan(t+630,1u<<3,0);scan(t+640,0,0);scan(t+680,0,0);
  /* G) 模拟再次重启：标志清零后即使之前下过 irtv 也已回到默认机顶盒，不再 tv_only */
  s_ctrl_flags=0u;
  assert(!keys_are_tv_only());
  {unsigned h=hid_presses,ir=ir_presses;
   scan(t+700,1u<<3,3);scan(t+720,1u<<3,0);
   assert(hid_presses==h+1&&ir_presses==ir);}
  scan(t+730,1u<<3,0);scan(t+740,0,0);scan(t+780,0,0);
  ir_dl_mock=0u;ir_dl_tv_only=0u;
  s_ctrl_flags=0u;
 }
 /* 2026-12-26：控制目标 2/3（锁定机顶盒）下载 irtv 后不得被 tv_only 劫持；
  * 普通键仍走机顶盒，K23 仍发 HID/机顶盒红外；目标 4 保持仅电视，且不留下
  * 过期 tv_only 标志（之后改回目标 1 也不会恢复）。 */
 {
  unsigned t=294000;
  pm_value=PM_STATE_WORKING;connected=true;
  s_ctrl_flags=0u;
  scan(t-200,0,0);scan(t-160,0,0);
  ir_dl_mock=1u;ir_dl_tv_only=1u;
  /* 目标 2：已连蓝牙，普通键/直播键走 HID 蓝灯，电视业务键仍静默 */
  ctrl_target_mock=2u;task_keyscan_set_ctrl_target(2u);
  task_keyscan_note_irtv_download();
  assert(!keys_are_tv_only()&&(s_ctrl_flags&CTRL_FLAG_TV_DL_TVONLY)==0u);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t,1u<<3,3);scan(t+20,1u<<3,0);
   assert(hid_presses==h+1&&last_hid_key==3&&ir_presses==ir&&tv_ir_presses==v&&led1==0&&led2==1);}
  scan(t+30,1u<<3,0);scan(t+50,0,0);scan(t+100,0,0);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+120,1u<<23,23);scan(t+140,1u<<23,0);
   assert(hid_presses==h+1&&last_hid_key==23&&ir_presses==ir&&tv_ir_presses==v&&led1==0&&led2==1);}
  scan(t+150,1u<<23,0);scan(t+170,0,0);scan(t+220,0,0);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+240,1u<<12,12);scan(t+260,1u<<12,0);
   assert(hid_presses==h&&ir_presses==ir&&tv_ir_presses==v);}
  scan(t+270,1u<<12,0);scan(t+290,0,0);scan(t+340,0,0);
  /* 目标 2 未连蓝牙：走机顶盒红外，而不是电视红外 */
  connected=false;
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+360,1u<<3,3);scan(t+380,1u<<3,0);
   assert(hid_presses==h&&ir_presses==ir+1&&tv_ir_presses==v&&last_ir_key==3);}
  scan(t+390,1u<<3,0);scan(t+410,0,0);scan(t+460,0,0);
  connected=true;
  /* 目标 3：同样锁定机顶盒，下载 irtv 后普通键与 K23 均走机顶盒 HID */
  s_ctrl_flags=0u;ctrl_target_mock=3u;task_keyscan_set_ctrl_target(3u);
  task_keyscan_note_irtv_download();
  assert(!keys_are_tv_only()&&(s_ctrl_flags&CTRL_FLAG_TV_DL_TVONLY)==0u);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+480,1u<<3,3);scan(t+500,1u<<3,0);
   assert(hid_presses==h+1&&last_hid_key==3&&ir_presses==ir&&tv_ir_presses==v&&led1==0&&led2==1);}
  scan(t+510,1u<<3,0);scan(t+530,0,0);scan(t+580,0,0);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+600,1u<<23,23);scan(t+620,1u<<23,0);
   assert(hid_presses==h+1&&last_hid_key==23&&ir_presses==ir&&tv_ir_presses==v);}
  scan(t+630,1u<<23,0);scan(t+650,0,0);scan(t+700,0,0);
  /* 目标 4（仅电视）：K23 按目标矩阵静默，普通键走电视红外；不置过期标志 */
  s_ctrl_flags=0u;ctrl_target_mock=4u;task_keyscan_set_ctrl_target(4u);
  task_keyscan_note_irtv_download();
  assert(!keys_are_tv_only()&&(s_ctrl_flags&CTRL_FLAG_TV_DL_TVONLY)==0u);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+720,1u<<23,23);scan(t+740,1u<<23,0);
   assert(hid_presses==h&&ir_presses==ir&&tv_ir_presses==v&&led1==1&&led2==0);}
  scan(t+750,1u<<23,0);scan(t+770,0,0);scan(t+820,0,0);
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+840,1u<<3,3);scan(t+860,1u<<3,0);
   assert(hid_presses==h&&ir_presses==ir+1&&tv_ir_presses==v+1&&led1==1&&led2==0);}
  scan(t+870,1u<<3,0);scan(t+890,0,0);scan(t+940,0,0);
  /* 同一次上电把目标改回 1：不因之前下载过 irtv 而恢复 tv_only，仍默认控机顶盒 */
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  assert(!keys_are_tv_only());
  {unsigned h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(t+960,1u<<3,3);scan(t+980,1u<<3,0);
   assert(hid_presses==h+1&&last_hid_key==3&&ir_presses==ir&&tv_ir_presses==v&&led1==0&&led2==1);}
  scan(t+990,1u<<3,0);scan(t+1010,0,0);
  s_ctrl_flags=0u;ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  ir_dl_mock=0u;ir_dl_tv_only=0u;
 }
 /* 2026-12-28 客户要求：目标1普通双控未连蓝牙时，K23 每次按下都先发电视切信源红外，
  * 再发机顶盒红外并切 STB；已在 STB 模式/重复按也必须再次给电视发。 */
 {
  unsigned t=296000, irx, v;
  pm_value=PM_STATE_WORKING;connected=false;ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  s_ctrl_flags=0u;ir_dl_mock=0u;ir_dl_tv_only=0u;
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_TV);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_TV);
  scan(t-200,0,0);scan(t-160,0,0);
  irx=ir_presses;v=tv_ir_presses;
  scan(t,1u<<23,23);scan(t+20,1u<<23,0);
  assert(ir_presses==irx+2&&tv_ir_presses==v+1&&last_ir_key==23);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
  scan(t+30,1u<<23,0);scan(t+40,0,0);scan(t+80,0,0);
  irx=ir_presses;v=tv_ir_presses;
  scan(t+100,1u<<23,23);scan(t+120,1u<<23,0);
  assert(ir_presses==irx+2&&tv_ir_presses==v+1&&last_ir_key==23);
  assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
  scan(t+130,1u<<23,0);scan(t+140,0,0);scan(t+180,0,0);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
 }
 /* 目标1、BLE已连接：STB模式下连续按两次K23，每次都必须电视红外+HID各一次，
  * 第二次不能因已在STB模式跳过电视切信源。 */
 {
  unsigned t=298000,i;
  pm_value=PM_STATE_WORKING;connected=true;ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  s_ctrl_flags=0u;ir_dl_mock=0u;ir_dl_tv_only=0u;
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  scan(t-200,0,0);scan(t-160,0,0);
  for(i=0;i<2;i++){
   unsigned tt=t+i*120u,h=hid_presses,ir=ir_presses,v=tv_ir_presses;
   scan(tt,1u<<23,23);scan(tt+20,1u<<23,0);
   assert(ir_presses==ir+1&&tv_ir_presses==v+1&&last_ir_key==23);
   assert(hid_presses==h+1&&last_hid_key==23);
   assert(task_keyscan_control_mode()==TASK_KEYSCAN_MODE_STB);
   scan(tt+30,1u<<23,0);scan(tt+40,0,0);scan(tt+80,0,0);
  }
 }
 /* KEY_DEBOUNCE_MS 2026-12-15 由 20 降到 10 ms：轻触 15 ms 必须能发码
  * （旧值 20 时 15 ms 不足，会走 debounce drop）；5 ms 就松的仍然丢弃。 */
 {
  unsigned t=300000,n;
  pm_value=PM_STATE_WORKING;connected=false;
  ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
  task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
  scan(t-200,0,0);scan(t-160,0,0);
  n=ir_presses;
  scan(t,1u<<3,3);          /* 读到键号 → DEBOUNCE，ts=t */
  scan(t+15,1u<<3,0);       /* 15 ms 后仍在按：15 >= 10 → 确认并发码 */
  assert(ir_presses==n+1&&last_ir_key==3);
  scan(t+20,0,0);scan(t+40,0,0);scan(t+80,0,0);
  n=ir_presses;
  scan(t+200,1u<<3,3);      /* 按 5 ms 就松 → 不够 10 ms，丢弃 */
  scan(t+205,0,0);
  scan(t+280,0,0);
  assert(ir_presses==n);
  connected=true;
 }
  /* APP 只连接模式（手机 APP 对端）：按键不得走 HID，按无 STB 蓝牙链路处理（本键走机顶盒红外）。 */
  {
   unsigned t=304000,h=hid_presses,ir=ir_presses;
   pm_value=PM_STATE_WORKING;connected=true;app_connect_mock=true;
   ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
   task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
   scan(t-200,0,0);scan(t-160,0,0);
   scan(t,1u<<3,3);scan(t+20,1u<<3,0);
   assert(hid_presses==h&&ir_presses==ir+1&&last_ir_key==3&&led1==1&&led2==0);
   scan(t+30,0,0);scan(t+40,0,0);scan(t+80,0,0);
   app_connect_mock=false;
   h=hid_presses;ir=ir_presses;
   scan(t+200,1u<<3,3);scan(t+220,1u<<3,0);
   assert(hid_presses==h+1&&last_hid_key==3&&ir_presses==ir&&led1==0&&led2==1);
   scan(t+230,0,0);scan(t+240,0,0);scan(t+280,0,0);
  }
  /* 键值下载传输占用期间：普通按键整段忽略，不读 Flash、不发红外、不走 HID、不上报 Tag10；
   * 会话结束后按键恢复正常。防止下载中按键与 Flash/BLE 时序冲突导致 0x28 断链。 */
  {
   unsigned t=306000,h=hid_presses,ir=ir_presses,rc=rc_releases;
   pm_value=PM_STATE_WORKING;connected=true;app_connect_mock=true;upg_busy_mock=1;
   ctrl_target_mock=1u;task_keyscan_set_ctrl_target(1u);
   task_keyscan_set_control_mode(TASK_KEYSCAN_MODE_STB);
   scan(t-200,0,0);scan(t-160,0,0);
   scan(t,1u<<6,6);scan(t+20,1u<<6,6);scan(t+40,1u<<6,0);scan(t+80,0,0);
   assert(hid_presses==h&&ir_presses==ir&&rc_releases==rc);
   upg_busy_mock=0;
   scan(t+160,0,0);   /* 会话结束后先清 suppress_until_release */
   scan(t+200,1u<<6,6);scan(t+220,1u<<6,0);
   assert(ir_presses==ir+1&&last_ir_key==6&&hid_presses==h);
   scan(t+230,0,0);scan(t+240,0,0);scan(t+280,0,0);
  }
  puts("keys: POWER learning, held-entry suppression, silk-number key routing, feedback/save failure, OTA cancel/blue 1s-on-300ms-off LED ownership, UPG fail-code red blink with settle window and session deferral, debounce, voice release, reset failure, deferred HID order, learn 15s idle timeout + voice early exit, control target 1-4 routing/factory reset, press-confirmation LED by mode/connection, low-battery warn BLE/IR + 3 blinks + sleep, APP link avoids HID, UPG busy ignores keys PASS");return 0;}
