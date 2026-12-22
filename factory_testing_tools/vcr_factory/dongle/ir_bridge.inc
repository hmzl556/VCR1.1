/* Included by app_task.c: receive-only USART2 PB10, leaving PB4/USB/PB5 alone. */
#include "usart.h"
#include <stdio.h>
#include <string.h>

#define IRB_RING_MASK 511u
#define IRB_ERR_ORE   1u
#define IRB_ERR_RING  2u
static volatile uint16_t irb_head,irb_tail;
static volatile uint8_t irb_overrun;
static uint8_t irb_ring[IRB_RING_MASK+1u];
static char irb_line[64];
static char irb_last_bad[40];
static uint8_t irb_used,irb_discard,irb_initialized,irb_active,irb_armed,irb_ping;
static unsigned irb_id;
static tid_t irb_timer=NULL;

void USART2_IRQHandler(void)
{
    if(USART_GetFlagStatus(USART2,USART_FLAG_OREF)!=RESET){(void)USART_ReceiveData(USART2);USART_ClrFlag(USART2,USART_FLAG_OREF);irb_overrun|=IRB_ERR_ORE;}
    while(USART_GetFlagStatus(USART2,USART_FLAG_RXDNE)!=RESET){
        uint8_t c=(uint8_t)USART_ReceiveData(USART2);uint16_t next=(uint16_t)((irb_head+1u)&IRB_RING_MASK);
        if(next==irb_tail)irb_overrun|=IRB_ERR_RING;
        else{irb_ring[irb_head]=c;irb_head=next;}
    }
}
static void irb_init(void)
{
    GPIO_InitType g;USART_InitType u;
    if(irb_initialized)return;
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB|RCC_APB2_PERIPH_AFIO,ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USART2,ENABLE);
    GPIO_InitStruct(&g);g.Pin=GPIO_PIN_10;g.GPIO_Mode=GPIO_MODE_AF_PP;
    g.GPIO_Alternate=GPIO_AF3_USART2;g.GPIO_Pull=GPIO_NO_PULL;GPIO_InitPeripheral(GPIOB,&g);
    USART_DeInit(USART2);USART_StructInit(&u);u.BaudRate=115200;u.WordLength=USART_WL_8B;
    u.StopBits=USART_STPB_1;u.Parity=USART_PE_NO;u.Mode=USART_MODE_RX;u.HardwareFlowControl=USART_HFCTRL_NONE;
    USART_Init(USART2,&u);USART_Enable(USART2,ENABLE);
    USART_ConfigInt(USART2,USART_INT_RXDNE,ENABLE);NVIC_ClearPendingIRQ(USART2_IRQn);NVIC_SetPriority(USART2_IRQn,2);NVIC_EnableIRQ(USART2_IRQn);
    irb_initialized=1;
}
static void irb_timeout(uint8_t ev,void *arg)
{
    (void)ev;(void)arg;irb_active=irb_armed=0;irb_timer=NULL;
    if(irb_ping)USER_UART_EVENT_IND("+VCRIRB:TIMEOUT");else USER_UART_EVENT_IND("+VCRIR:TIMEOUT");
}
int vcr_irb_begin(int ping)
{
    if(irb_active)return 0;
    irb_init();
    /* Ignore anything buffered before the requested test, including a partial line. */
    NVIC_DisableIRQ(USART2_IRQn);irb_tail=irb_head;irb_overrun=0;NVIC_EnableIRQ(USART2_IRQn);
    irb_used=0;irb_discard=1;irb_id=0;irb_ping=(uint8_t)(ping!=0);irb_last_bad[0]=0;
    irb_active=1;irb_armed=0;timer_delete(&irb_timer);
    TIMER_CREATE_ONESHOT(&irb_timer,5000,NULL,irb_timeout);
    return 1;
}
static void irb_parse(void)
{
    unsigned id,a,b,hz;char kind[8],extra;
    if(!irb_active)return;
    /* B periodically advertises a fresh idle capture epoch on its TX-only line. */
    if(sscanf(irb_line,"VCRIRB,2,%u%c",&id,&extra)==1 && id>0 && id<=65535u){
        if(irb_ping){irb_active=irb_armed=0;timer_delete(&irb_timer);USER_UART_EVENT_IND("+VCRIRB:2");}
        else if(!irb_armed){irb_id=id;irb_armed=1;USER_UART_EVENT_IND("+VCRIRREADY:%u",id);}
        else if(id!=irb_id){
            irb_active=irb_armed=0;timer_delete(&irb_timer);
            USER_UART_EVENT_IND("+VCRIRERR:SEQ,%u,%u,%s",irb_id,id,irb_last_bad[0]?irb_last_bad:"NO_RESULT_LINE");
            USER_UART_EVENT_IND("+VCRIR:UARTERR,SEQ");
        }
        return;
    }
    if(sscanf(irb_line,"R,%u,%7[^,],%2X,%2X,%u%c",&id,kind,&a,&b,&hz,&extra)==5 && id==irb_id && irb_armed && a<256u && b<256u && hz>=20000u && hz<=60000u && (!strcmp(kind,"NEC")||!strcmp(kind,"RC6"))){
        irb_active=irb_armed=0;timer_delete(&irb_timer);
        USER_UART_EVENT_IND("+VCRIRHZ:%u",hz);
        USER_UART_EVENT_IND("+VCRIR:%s,%02X,%02X",kind,a,b);return;
    }
    if(sscanf(irb_line,"R,%u,%7[^,]%c",&id,kind,&extra)==2 && id==irb_id && irb_armed && (!strcmp(kind,"INVALID")||!strcmp(kind,"TIMEOUT"))){
        irb_active=irb_armed=0;timer_delete(&irb_timer);USER_UART_EVENT_IND("+VCRIR:%s",kind);return;
    }
    if(irb_armed){
        unsigned i;
        for(i=0;i<sizeof(irb_last_bad)-1u && irb_line[i];i++){
            unsigned char c=(unsigned char)irb_line[i];irb_last_bad[i]=(c>=32u&&c<=126u)?(char)c:'?';
        }
        irb_last_bad[i]=0;
    }
}
void vcr_irb_poll(void)
{
    if(!irb_initialized)return;
    if(irb_overrun){
        uint8_t err;
        NVIC_DisableIRQ(USART2_IRQn);err=irb_overrun;irb_overrun=0;irb_tail=irb_head;NVIC_EnableIRQ(USART2_IRQn);
        irb_used=0;irb_discard=1;
        if(irb_active){
            const char *why=err==(IRB_ERR_ORE|IRB_ERR_RING)?"ORE_RING":err&IRB_ERR_ORE?"ORE":"RING";
            irb_active=irb_armed=0;timer_delete(&irb_timer);
            if(irb_ping)USER_UART_EVENT_IND("+VCRIRB:UARTERR,%s",why);else USER_UART_EVENT_IND("+VCRIR:UARTERR,%s",why);
        }
    }
    while(irb_tail!=irb_head && !irb_overrun){
        char c=(char)irb_ring[irb_tail];irb_tail=(uint16_t)((irb_tail+1u)&IRB_RING_MASK);
        if(c=='\r'||c=='\n'){if(irb_used&&!irb_discard&&!irb_overrun){irb_line[irb_used]=0;irb_parse();}irb_used=irb_discard=0;}
        else if(!irb_discard){if(irb_used>=sizeof(irb_line)-1)irb_discard=1;else irb_line[irb_used++]=c;}
    }
}
