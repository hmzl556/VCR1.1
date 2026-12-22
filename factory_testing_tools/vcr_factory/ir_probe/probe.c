/* Dedicated VCR factory IR probe B. No BLE, CAT1, keyscan, or product UI. */
#include "br1601x.h"
#include "gpio.h"
#include "rcc.h"
#include "tim.h"
#include "lpuart.h"
#include "iwdg.h"
#include "ir_raw.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* Startup vector references these RTOS handlers; this bare-metal tool never uses them. */
void vPortSVCHandler(void) { for (;;) {} }
void xPortPendSVHandler(void) { for (;;) {} }
/* The ROM/SDK startup may log before peripherals are initialized. */
int co_printf(const char *fmt, ...) { (void)fmt;return 0; }

static ir_capture_t cap;
static volatile uint32_t high;
static volatile unsigned active, fault;
static uint32_t last_beacon;
static unsigned sequence;

static void write_line(const char *s)
{
    while (*s) {
        LPUART_SendData(LPUART1,(uint8_t)*s++);
        while (LPUART_GetFlagStatus(LPUART1,LPUART_FLAG_TXC)==RESET) {}
        LPUART_ClrFlag(LPUART1,LPUART_FLAG_TXC);
    }
}

/* Keep the original module physically fitted, but disabled. Never drive its UART high. */
static void cat1_off(void)
{
    GPIO_InitType g;
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA|RCC_APB2_PERIPH_GPIOB|RCC_APB2_PERIPH_AFIO,ENABLE);
    GPIO_ResetBits(GPIOB,GPIO_PIN_2);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_2;g.GPIO_Mode=GPIO_MODE_OUTPUT_PP;g.GPIO_Pull=GPIO_NO_PULL;
    GPIO_InitPeripheral(GPIOB,&g);
}
static void cat1_uart_safe(void)
{
    GPIO_InitType g;
    GPIO_ResetBits(GPIOA,GPIO_PIN_4);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_4;g.GPIO_Mode=GPIO_MODE_OUTPUT_PP;g.GPIO_Pull=GPIO_NO_PULL;
    GPIO_InitPeripheral(GPIOA,&g);
    g.Pin=GPIO_PIN_5;g.GPIO_Mode=GPIO_MODE_INPUT;g.GPIO_Pull=GPIO_NO_PULL;GPIO_InitPeripheral(GPIOA,&g);
}
/* PB7 blue LED (active high): steady power/running indication, not an IR PASS. */
static void blue_led_on(void)
{
    GPIO_InitType g;
    GPIO_SetBits(GPIOB,GPIO_PIN_7);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_7;g.GPIO_Mode=GPIO_MODE_OUTPUT_PP;g.GPIO_Pull=GPIO_NO_PULL;
    GPIO_InitPeripheral(GPIOB,&g);
}
static void uart_init(void)
{
    GPIO_InitType g;LPUART_InitType u;
    RCC_ConfigLpuartClk(RCC_LPUART1CLK,RCC_LPUARTCLK_SRC_APB1);RCC_EnableLpuartClk(ENABLE);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_1;g.GPIO_Mode=GPIO_MODE_AF_PP;
    g.GPIO_Alternate=GPIO_AF4_LPUART1;g.GPIO_Pull=GPIO_NO_PULL;GPIO_InitPeripheral(GPIOB,&g);
    LPUART_DeInit(LPUART1);u.BaudRate=115200;u.Parity=LPUART_PE_NO;u.RtsThreshold=LPUART_RTSTH_FIFOFU;
    u.HardwareFlowControl=LPUART_HFCTRL_NONE;u.Mode=LPUART_MODE_TX;LPUART_Init(LPUART1,&u);
}

static void timer_init(void)
{
    GPIO_InitType g;TIM_TimeBaseInitType b;TIM_ICInitType i;
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM3,ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB|RCC_APB2_PERIPH_AFIO,ENABLE);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_5;g.GPIO_Mode=GPIO_MODE_AF_PP;
    g.GPIO_Alternate=GPIO_AF2_TIM3;g.GPIO_Pull=GPIO_PULL_UP;GPIO_InitPeripheral(GPIOB,&g);
    TIM_Enable(TIM3,DISABLE);TIM3->DINTEN=0;TIM3->CCEN=0;TIM3->CCMOD1=0;
    TIM_InitTimBaseStruct(&b);b.Prescaler=63;b.Period=65535;b.CntMode=TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM3,&b);TIM_ConfigArPreload(TIM3,DISABLE);
    TIM_InitIcStruct(&i);i.Channel=TIM_CH_2;i.IcPolarity=TIM_IC_POLARITY_FALLING;
    i.IcPrescaler=TIM_IC_PSC_DIV1;i.IcSelection=TIM_IC_SELECTION_DIRECTTI;i.IcFilter=0;
    TIM_ICInit(TIM3,&i);TIM_SetCnt(TIM3,0);TIM3->STS=0;NVIC_ClearPendingIRQ(TIM3_IRQn);
    NVIC_SetPriority(TIM3_IRQn,1);TIM3->DINTEN=TIM_INT_UPDATE;NVIC_EnableIRQ(TIM3_IRQn);TIM_Enable(TIM3,ENABLE);
}

/* Independent 1 us timer; preserve the original learning capture's mark grouping. */
/* Caller masks TIM3 for the entire timestamp/state snapshot. */
static uint32_t now_locked(void)
{
    uint32_t h;uint16_t lo;
    h=high;lo=TIM3->CNT;
    if ((TIM3->STS&TIM_FLAG_UPDATE) && lo<32768u)h+=65536u;
    return h+lo;
}
static void push(uint32_t width)
{
    if(width<80u || width>65535u || cap.wave.count>=IR_RAW_MAX){fault=1;return;}
    cap.wave.widths[cap.wave.count++]=(uint16_t)width;
}
void TIM3_IRQHandler(void)
{
    uint16_t flags=TIM3->STS, t=TIM3->CCDAT2;uint32_t h=high, edge,d;
    TIM3->STS=(uint16_t)~flags;
    if(flags&TIM_FLAG_UPDATE){high+=65536u;if(t<32768u)h=high;}
    if(!active || fault)return;
    if(flags&TIM_FLAG_CC2){
        edge=h+t;
        if(!cap.armed){cap.quiet_at=edge;return;}
        if(cap.seen_fall){d=edge-cap.last_fall;if(d>=10u&&d<=64u&&cap.periods[d]<65535u)++cap.periods[d];}
        if(cap.mark && edge-cap.last_fall>100u){cap.mark_end=cap.last_fall+8u;push(cap.mark_end-cap.mark_start);cap.mark=0;}
        if(!cap.mark){if(cap.wave.count)push(edge-cap.mark_end);else cap.started=edge;cap.mark_start=edge;cap.mark=1;}
        cap.last_fall=edge;cap.seen_fall=1;
        TIM3->CCDAT1=(uint16_t)(t+100u);TIM3->DINTEN|=TIM_INT_CC1;
    }else if((flags&TIM_FLAG_CC1)&&cap.mark){cap.mark_end=cap.last_fall+8u;push(cap.mark_end-cap.mark_start);cap.mark=0;TIM3->DINTEN&=~TIM_INT_CC1;}
}
static void arm(unsigned id)
{
    uint32_t n;
    NVIC_DisableIRQ(TIM3_IRQn);n=now_locked();TIM3->DINTEN=TIM_INT_UPDATE;
    ir_capture_init(&cap,n,1);fault=0;sequence=id;last_beacon=n-200000u;active=1;
    TIM3->STS=(uint16_t)~(TIM_FLAG_CC2|TIM_FLAG_CC1|TIM_FLAG_CC2OF);
    TIM3->DINTEN=TIM_INT_UPDATE|TIM_INT_CC2;NVIC_EnableIRQ(TIM3_IRQn);
}
static void reply_error(const char *why)
{
    char output[48];sprintf(output,"R,%u,%s\r\n",sequence,why);write_line(output);
}
static void report_result(void)
{
    uint32_t f=0, hz;unsigned j;char output[72];
    if(fault||ir_capture_complete(&cap)!=1){reply_error("INVALID");return;}
    hz=(64000000u+cap.wave.period_ticks/2u)/cap.wave.period_ticks;
    if(cap.wave.kind==IR_GEHUA_KIND){f=cap.wave.frame;sprintf(output,"R,%u,RC6,%02X,%02X,%lu\r\n",sequence,(unsigned)((f>>8)&0x7f),(unsigned)(f&255),(unsigned long)hz);}
    else if(cap.wave.kind==IR_NEC_KIND){
        for(j=0;j<32;j++)if(cap.wave.widths[3+2*j]>1000u)f|=1ul<<j;
        if(((f^(f>>8))&255u)!=255u){reply_error("INVALID");return;}
        sprintf(output,"R,%u,NEC,%02X,%02X,%lu\r\n",sequence,(unsigned)(f&255),(unsigned)((f>>16)&255),(unsigned long)hz);
    }else {reply_error("INVALID");return;}
    write_line(output);
}
static void poll_capture(void)
{
    uint32_t n;unsigned done,timeout,announce=0;char output[24];
    if(!active)return;
    NVIC_DisableIRQ(TIM3_IRQn);n=now_locked();
    if(!cap.armed && n-cap.quiet_at>=20000u && (GPIOB->PID&GPIO_PIN_5))cap.armed=1;
    if(cap.armed && !cap.seen_fall && (GPIOB->PID&GPIO_PIN_5) && n-last_beacon>=200000u){last_beacon=n;announce=1;}
    done=fault||(cap.seen_fall&&!cap.mark&&cap.wave.count&&n-cap.last_fall>=20000u);
    timeout=cap.seen_fall && n-cap.started>=270000u;
    if(done||timeout){active=0;TIM3->DINTEN=TIM_INT_UPDATE;}
    NVIC_EnableIRQ(TIM3_IRQn);
    if(announce){sprintf(output,"VCRIRB,2,%u\r\n",sequence);write_line(output);}
    if(timeout||done){if(timeout)reply_error("TIMEOUT");else report_result();arm(sequence%65535u+1u);}
}
int main(void)
{
    /* PB2 low immediately. PA4/PA5 use the product's powered-off safe states.
       Connect Keil under reset via T1/RESET when downloading again. */
    cat1_off();cat1_uart_safe();blue_led_on();
    IWDG_WriteConfig(IWDG_WRITE_ENABLE);IWDG_SetPrescalerDiv(IWDG_PRESCALER_DIV256);
    IWDG_CntReload(1250U);IWDG_ReloadKey();IWDG_Enable();
    uart_init();timer_init();arm(1u);
    for(;;){
        poll_capture();IWDG_ReloadKey();
    }
}
