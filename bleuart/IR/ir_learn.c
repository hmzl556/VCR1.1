#include "app_heap.h"
/* Hardware capture: IRQ only collects; task validates/saves/retries. */
#include "ir_learn.h"
#include "ir_key_map.h"
#include "ir_key_policy.h"
#include "log_level.h"     /* LOG_ON — 学习波形诊断分级 */
#include "br1601x.h"
#include "rcc.h"
#include "gpio.h"
#include "tim.h"
#include "gmem.h"
#include "udp_ota.h"
#include "cat1_skt_udp.h"
#include "co_printf.h"
#include <stdlib.h>
static ir_capture_t *s_capture;
static volatile bool s_active;
static volatile uint8_t s_error;
static volatile uint32_t s_high;
static uint32_t s_start_ms;
static uint8_t s_target;
static ir_learn_cb_t s_cb;
/* 宽度越界（<80µs / >65535 / 段数到上限）才作废整帧 */
#define RX_ERR_BOUNDS     2u
static uint16_t s_retry_count, s_overcapture_count;
static uint8_t s_retry_errors;
static uint8_t s_fail_logged;
/* Task context only: one diagnostic summary per capture attempt, not a
 * blocking UART print for every retry while receiving carrier edges. */
static void report_retries(void)
{
    if (s_retry_count) {
        co_printf("[IR] K%u RX retry=%u hw=%u flags=%u\r\n",
                  (unsigned)s_target, (unsigned)s_retry_count,
                  (unsigned)s_overcapture_count, (unsigned)s_retry_errors);
        s_retry_count=0;
    }
}
static void capture_off(void)
{ TIM3->DINTEN=0;NVIC_DisableIRQ(TIM3_IRQn);TIM_Enable(TIM3,DISABLE);s_active=false; }
void ir_learn_discard(void){if(!s_active){app_heap_free(s_capture);s_capture=0;}}
const ir_raw_t *ir_learn_wave(void){return s_capture?&s_capture->wave:0;}
void ir_learn_init(ir_learn_cb_t cb){s_cb=cb;}
bool ir_learn_is_active(void){return s_active;}
uint8_t ir_learn_get_target(void){return s_target;}
void ir_learn_set_target(uint8_t key){s_target=key;}
static void configure(void)
{
    GPIO_InitType g;TIM_TimeBaseInitType tb;TIM_ICInitType ic;
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM3,ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB|RCC_APB2_PERIPH_AFIO,ENABLE);
    capture_off();TIM3->CCEN=0;TIM3->CCMOD1=0;
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_5;g.GPIO_Mode=GPIO_MODE_AF_PP;
    g.GPIO_Alternate=GPIO_AF2_TIM3;g.GPIO_Pull=GPIO_PULL_UP;GPIO_InitPeripheral(GPIOB,&g);
    TIM_InitTimBaseStruct(&tb);tb.Prescaler=63;tb.Period=65535;tb.CntMode=TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM3,&tb);TIM_ConfigArPreload(TIM3,DISABLE);
    TIM_InitIcStruct(&ic);ic.Channel=TIM_CH_2;ic.IcPolarity=TIM_IC_POLARITY_FALLING;
    ic.IcPrescaler=TIM_IC_PSC_DIV1;ic.IcSelection=TIM_IC_SELECTION_DIRECTTI;ic.IcFilter=0;
    TIM_ICInit(TIM3,&ic);NVIC_SetPriority(TIM3_IRQn,3);
}
static void reset_frame(uint32_t now){ir_capture_init(s_capture,now,1);s_error=0;}
uint8_t ir_learn_last_start_error(void)
{
    return s_active ? (uint8_t)IR_LEARN_START_ACTIVE : s_error;
}
bool ir_learn_start(void)
{
    if(s_active)return false;
    if(!ir_key_learnable(s_target)){s_error=IR_LEARN_START_TARGET;return false;}
    if(udp_ota_session_busy()){s_error=IR_LEARN_START_OTA;return false;}
    if(ir_tx_pending()){s_error=IR_LEARN_START_TX_BUSY;return false;}
    if(cat1_modem_is_busy()){s_error=IR_LEARN_START_MODEM_BUSY;return false;}
    ir_learn_discard();s_capture=app_heap_alloc(sizeof(*s_capture));
    if(!s_capture){s_error=IR_LEARN_START_NO_MEMORY;return false;}
    configure();s_high=0;TIM_SetCnt(TIM3,0);TIM3->STS=0;
    reset_frame(0);s_retry_count=0;s_overcapture_count=0;s_retry_errors=0;s_fail_logged=0;
    s_start_ms=app_now_ms();s_active=true;
    NVIC_ClearPendingIRQ(TIM3_IRQn);TIM3->DINTEN=TIM_INT_UPDATE|TIM_INT_CC2;
    NVIC_EnableIRQ(TIM3_IRQn);TIM_Enable(TIM3,ENABLE);return true;
}
void ir_learn_stop(void)
{
    bool active=s_active;capture_off();if(active)report_retries();ir_learn_discard();
    if(active && s_cb)s_cb(IR_LEARN_EVT_CANCELED,0,0);
}
static uint32_t capture_now(void)
{
    uint32_t hi;uint16_t lo;uint32_t flags;
    NVIC_DisableIRQ(TIM3_IRQn);hi=s_high;lo=TIM3->CNT;flags=TIM3->STS;
    if((flags&TIM_FLAG_UPDATE) && lo<32768u)hi+=65536u;
    NVIC_EnableIRQ(TIM3_IRQn);return hi+lo;
}
static void capture_push(uint32_t width)
{
    if(width<80u || width>65535u || s_capture->wave.count>=IR_RAW_MAX){s_error|=RX_ERR_BOUNDS;return;}
    s_capture->wave.widths[s_capture->wave.count++]=(uint16_t)width;
}
void TIM3_IRQHandler(void)
{
    uint16_t flags=TIM3->STS,cap=TIM3->CCDAT2;uint32_t base=s_high,t,d;
    ir_capture_t *c=s_capture;
    if(!s_active || !c){TIM3->STS=0;return;}
    TIM3->STS=(uint16_t)~flags;
    if(flags&TIM_FLAG_UPDATE){s_high+=65536u;if(cap<32768u)base=s_high;}
    if(flags&TIM_FLAG_CC2OF){
        /* 单个捕获溢出只说明某次载波边沿没读走，不影响 mark 宽度：
         * mark 按首个到最后一个下降沿计，漏一次只让该间隔变成 2 个载波周期（~52µs），
         * 仍远小于 100µs 的 mark 结束判据。实测海信 NEC 的 9ms 引导 mark 有 ~346 次
         * 丢沿机会，原先任意一次丢沿就整帧作废，导致 50+ 次重试全失败。
         * 因此这里只统计，不再置 s_error。 */
        if(s_overcapture_count<65535u)++s_overcapture_count;
    }
    if(s_error){TIM3->DINTEN=TIM_INT_UPDATE;return;}
    if(flags&TIM_FLAG_CC2){
        t=base+cap;if(!c->armed){c->quiet_at=t;return;}
        if(c->seen_fall){d=t-c->last_fall;if(d>=10u && d<=64u && c->periods[d]<65535u)++c->periods[d];}
        if(c->mark && t-c->last_fall>100u){c->mark_end=c->last_fall+8u;capture_push(c->mark_end-c->mark_start);c->mark=0;}
        if(!c->mark){if(c->wave.count)capture_push(t-c->mark_end);else c->started=t;c->mark_start=t;c->mark=1;}
        c->last_fall=t;c->seen_fall=1;
        TIM3->CCDAT1=(uint16_t)(cap+100u);TIM3->DINTEN|=TIM_INT_CC1;
    }else if((flags&TIM_FLAG_CC1) && c->mark){
        c->mark_end=c->last_fall+8u;capture_push(c->mark_end-c->mark_start);c->mark=0;TIM3->DINTEN&=~TIM_INT_CC1;
    }
}
/* 学习诊断：把录到的波形打出来，相当于一台临时红外波形记录仪。
 * 用途：没有协议分析仪时判断被学习遥控器的协议（段数、引导码、载波）。
 * 只在 LOG_VERBOSE>=1 时输出，量产关掉。 */
static void report_waveform(const ir_raw_t *w)
{
    uint32_t sum = 0u;
    unsigned i, head = (w->count < 12u) ? w->count : 12u;

    for (i = 0u; i < w->count; ++i) sum += w->widths[i];
    co_printf("[IR] learn K%u n=%u car=%luus(%lukHz) tot=%lums head=",
              (unsigned)s_target, (unsigned)w->count,
              (unsigned long)(w->period_ticks / 64u),
              (unsigned long)(64000u / w->period_ticks),
              (unsigned long)((sum + 500u) / 1000u));
    for (i = 0u; i < head; ++i) co_printf("%u,", (unsigned)w->widths[i]);
    co_printf("...\r\n");
}

/* 失败诊断：溢出时 ir_capture_complete() 不会执行，载波直方图只能在这里算。
 * 输出载波峰值格（µs）、落在峰值 ±3 µs 的样本占比、错误码、已录段数与前 8 段宽度。
 * 只在 LOG_VERBOSE>=1 且前 3 次失败时输出，避免几十次重试刷屏。 */
static void report_failure(const ir_capture_t *c)
{
    unsigned i, peak = 0u, best = 0u, total = 0u, accepted = 0u;
    unsigned head = (c->wave.count < 8u) ? c->wave.count : 8u;

    for (i = 10u; i <= 64u; ++i) {
        total += c->periods[i];
        if (c->periods[i] > best) {
            best = c->periods[i];
            peak = i;
        }
    }
    for (i = (peak > 3u) ? (peak - 3u) : 10u; i <= peak + 3u && i <= 64u; ++i) {
        accepted += c->periods[i];
    }
    co_printf("[IR] learn K%u FAIL err=%u rx=%u n=%u bad=%lu pk=%uus(%ukHz) acc=%u/%u head=",
              (unsigned)s_target, (unsigned)s_error, (unsigned)c->error,
              (unsigned)c->wave.count, (unsigned long)c->bad_width,
              (unsigned)peak, peak ? (unsigned long)((1000u + peak / 2u) / peak) : 0ul,
              (unsigned)accepted, (unsigned)total);
    for (i = 0u; i < head; ++i) co_printf("%u,", (unsigned)c->wave.widths[i]);
    co_printf("...\r\n");
}

void ir_learn_process(void)
{
    uint32_t now;bool complete,failed;int ok;ir_capture_t *c=s_capture;
    if(!s_active || !c)return;
    if(udp_ota_session_busy()){ir_learn_stop();return;}
    if(app_now_ms()-s_start_ms>=15000u){capture_off();report_retries();ir_learn_discard();if(s_cb)s_cb(IR_LEARN_EVT_TIMEOUT,0,0);return;}
    now=capture_now();NVIC_DisableIRQ(TIM3_IRQn);
    if(!c->armed && now-c->quiet_at>=20000u && (GPIOB->PID&GPIO_PIN_5))c->armed=1;
    complete=c->seen_fall && !c->mark && c->wave.count && now-c->last_fall>=20000u;
    failed=s_error || (c->seen_fall && now-c->started>270000u);
    if(complete || failed)TIM3->DINTEN=TIM_INT_UPDATE;
    NVIC_EnableIRQ(TIM3_IRQn);if(!complete && !failed)return;
    ok=!failed && ir_capture_complete(c)==1;
    if(ok){
        capture_off();report_retries();
        if(LOG_ON(1))report_waveform(&c->wave);
        if(s_cb)s_cb(IR_LEARN_EVT_DONE,0,0);
    }
    else{
        if(LOG_ON(1) && s_fail_logged<3u){++s_fail_logged;report_failure(c);}
        if(s_retry_count<65535u)++s_retry_count;
        s_retry_errors|=s_error;
        NVIC_DisableIRQ(TIM3_IRQn);reset_frame(now);s_capture->quiet_at=now;
        TIM3->STS=0;TIM3->DINTEN=TIM_INT_UPDATE|TIM_INT_CC2;NVIC_EnableIRQ(TIM3_IRQn);
    }
}
