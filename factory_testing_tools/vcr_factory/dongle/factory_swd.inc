/* Included by atprocess.c. GPIO pins belong to the external target only during a job. */
#include "gpio.h"
#include "rcc.h"
#include "task.h"
#include "co_timer.h"
#include "rbuf_data.h"
#include "factory_flash_algo.inc"

#define PG_CLK GPIO_PIN_2
#define PG_DIO GPIO_PIN_3
#define PG_RESET GPIO_PIN_0
#define PG_LED5 GPIO_PIN_6
#define PG_BASE 0x01000000u
#define PG_IMAGE_END  0x0103B000u
#define PG_FLASH_END  0x01080000u
#define PG_SECTOR 4096u
#define PG_PAGE 1024u
#define PG_CHUNK 128u
#define PG_CRC_REQUEST 8u
#define PG_CODE 0x20000800u
#define PG_RETURN 0x20001100u
#define PG_BUFFER 0x20001400u
#define PG_STACK 0x20003800u
#define PG_DHCSR 0xE000EDF0u
#define PG_DCRSR 0xE000EDF4u
#define PG_DCRDR 0xE000EDF8u
#define PG_DEMCR 0xE000EDFCu
#define PG_KEY 0xA05F0000u
#define PG_HALT (1u<<17)
#define PG_REG_READY (1u<<16)
#define PG_CONNECT_FAIL 0x20u
#define PG_TARGET_FAIL 0x40u
#define PG_LOADER_FAIL 0x80u
#define PG_ERASE_FAIL 0x100u
#define PG_WRITE_FAIL 0x200u
#define PG_VERIFY_FAIL 0x400u
#define PG_RESET_FAIL 0x800u
#define PG_PROTOCOL_FAIL 0x4000u
#define PG_RESET_ASSERT_MS 20u
#define PG_RESET_RELEASE_MS 30u
#define PG_MODE_ERASE 1u
#define PG_MODE_PROGRAM 2u
#define PG_MODE_VERIFY 3u
#define PG_CHIP_TIMEOUT_MS 60000u
#define PG_FRAME_SIZE (PG_PAGE+14u)
#define PG_UART_NORMAL 0u
#define PG_UART_UP 1u
#define PG_UART_FAST 2u
#define PG_UART_DOWN 3u
#define PG_BAUD_GUARD_MS 100u
#define PG_LEASE_MS 25000u
#define PG_TRIAL_MS 2500u
#define PG_LED5_PWM_MS 10u
#define PG_LED5_BREATH_MS 1000u
#define PG_LED5_CYCLES 5u
#define PG_LED5_TOTAL_MS (PG_LED5_BREATH_MS*PG_LED5_CYCLES)
#define PG_LED5_STEP_MS 20u

static uint8_t pg_written[(PG_IMAGE_END-PG_BASE)/PG_PAGE];
#if defined(__CC_ARM)
__attribute__((section("FACTORY_PAGE"),zero_init))
#endif
static uint8_t pg_frame[PG_FRAME_SIZE];
static tid_t pg_timer=NULL,pg_baud_timer=NULL;
static uint16_t pg_frame_used;
static uint8_t pg_uart_state,pg_trial_confirmed;
static uint32_t pg_baud;
static uint8_t pg_active,pg_mode,pg_touched,pg_held_reset,pg_pins,pg_chip_erased,pg_crc_verified;
static uint32_t pg_written_end,pg_last_seq,pg_last_crc,pg_last_error;
static uint8_t pg_have_reply;
static unsigned pg_last_ack;
static uint32_t pg_dpidr,pg_ctrlstat,pg_dhcsr;
static const char *pg_link_step;
static uint8_t pg_led5_active,pg_led5_high;
static uint32_t pg_led5_since;
/* One-second sine-shaped brightness envelope, sampled every 20 ms. */
static const uint8_t pg_led5_curve[50]={
    0,0,2,4,6,10,14,18,23,29,35,41,47,53,59,65,71,77,82,86,
    90,94,96,98,100,100,100,98,96,94,90,86,82,77,71,65,59,53,47,41,
    35,29,23,18,14,10,6,4,2,0
};

static void pg_pin_pull(uint16_t pin,uint32_t mode,uint32_t pull)
{
    GPIO_InitType g;
    GPIO_InitStruct(&g);
    g.Pin=pin;
    g.GPIO_Mode=mode;
    g.GPIO_Pull=pull;
    GPIO_InitPeripheral(GPIOA,&g);
}

static void pg_pin(uint16_t pin,uint32_t mode)
{
    pg_pin_pull(pin,mode,GPIO_NO_PULL);
}

static void pg_drive(uint16_t pin,uint32_t bit)
{
    if(bit)GPIO_SetBits(GPIOA,pin);
    else GPIO_ResetBits(GPIOA,pin);
}

static void pg_led5_write(uint8_t on)
{
    if(pg_led5_high==on)return;
    if(on)GPIO_SetBits(GPIOA,PG_LED5);
    else GPIO_ResetBits(GPIOA,PG_LED5);
    pg_led5_high=on;
}

static void pg_led5_stop(void)
{
    if(!pg_led5_active && !pg_led5_high)return;
    pg_led5_active=0;
    pg_led5_write(0);
}

static void pg_led5_start(void)
{
    pg_pin(PG_LED5,GPIO_MODE_OUTPUT_PP);
    pg_led5_high=1;
    pg_led5_stop();
    pg_led5_since=co_timer_get_current_ms();
    pg_led5_active=1;
}

void vcr_flash_led_poll(void)
{
    uint32_t elapsed,cycle,phase,index,level,on_ms;
    if(!pg_led5_active)return;
    elapsed=co_timer_get_current_ms()-pg_led5_since;
    if(elapsed>=PG_LED5_TOTAL_MS){pg_led5_stop();return;}
    cycle=elapsed%PG_LED5_BREATH_MS;
    phase=cycle%PG_LED5_PWM_MS;
    index=(cycle/PG_LED5_STEP_MS)%(sizeof(pg_led5_curve)/sizeof(pg_led5_curve[0]));
    level=pg_led5_curve[index];
    on_ms=(level+5u)/10u;
    pg_led5_write(phase<on_ms);
}

static void pg_delay(void)
{
    volatile unsigned count;
#if defined(__CC_ARM)
    if(pg_baud==921600u) {
        __NOP(); __NOP(); __NOP(); __NOP();
        __NOP(); __NOP(); __NOP(); __NOP();
        return;
    }
#endif
    for(count=0;count<5;count++){}
}

static void pg_reset_assert(void)
{
    pg_drive(PG_RESET,0);
    pg_pin(PG_RESET,GPIO_MODE_OUTPUT_OD);
}

static int pg_reset_hold(void)
{
    uint32_t start=co_timer_get_current_ms();
    unsigned tries;
    pg_reset_assert();
    for(tries=0;tries<200000u;tries++) {
        if((uint32_t)(co_timer_get_current_ms()-start)>=PG_RESET_ASSERT_MS)
            return !GPIO_ReadInputDataBit(GPIOA,PG_RESET);
    }
    return 0;
}

static int pg_reset_release(void)
{
    uint32_t start=co_timer_get_current_ms();
    unsigned tries;
    /* Return the pin to input. The target pull-up charges its reset network. */
    pg_pin(PG_RESET,GPIO_MODE_INPUT);
    for(tries=0;tries<200000u;tries++) {
        if(GPIO_ReadInputDataBit(GPIOA,PG_RESET))return 1;
        if((uint32_t)(co_timer_get_current_ms()-start)>=PG_RESET_RELEASE_MS)break;
    }
    return 0;
}

#if defined(__CC_ARM)
/* Fast 921600-mode bit-bang path: GPIOA BSRR/BRR/IDR inlined, no driver call per bit. */
#define PG_GPIO_BSRR (*(volatile uint32_t *)0x40010818u)
#define PG_GPIO_BRR  (*(volatile uint32_t *)0x40010828u)
#define PG_GPIO_IDR  (*(volatile uint32_t *)0x40010810u)
#define PG_FAST_DELAY() do { \
    __NOP(); __NOP(); __NOP(); __NOP(); \
    __NOP(); __NOP(); __NOP(); __NOP(); \
} while(0)
#endif

static void pg_clock(void)
{
#if defined(__CC_ARM)
    if(pg_baud==921600u) {
        PG_GPIO_BRR=PG_CLK;
        PG_FAST_DELAY();
        PG_GPIO_BSRR=PG_CLK;
        PG_FAST_DELAY();
        return;
    }
#endif
    /* Idle high, as in CMSIS-DAP. Change direction before the next falling edge. */
    GPIO_ResetBits(GPIOA,PG_CLK);
    pg_delay();
    GPIO_SetBits(GPIOA,PG_CLK);
    pg_delay();
}

static void pg_shift_out(uint32_t bits,unsigned count)
{
#if defined(__CC_ARM)
    if(pg_baud==921600u) {
        while(count--) {
            if(bits&1u)PG_GPIO_BSRR=PG_DIO;
            else PG_GPIO_BRR=PG_DIO;
            PG_GPIO_BRR=PG_CLK;
            PG_FAST_DELAY();
            PG_GPIO_BSRR=PG_CLK;
            PG_FAST_DELAY();
            bits>>=1;
        }
        return;
    }
#endif
    while(count--) {
        pg_drive(PG_DIO,bits&1u);
        pg_clock();
        bits>>=1;
    }
}

static uint32_t pg_shift_in(unsigned count)
{
    unsigned i;
    uint32_t bits=0;
#if defined(__CC_ARM)
    if(pg_baud==921600u) {
        for(i=0;i<count;i++) {
            PG_GPIO_BRR=PG_CLK;
            PG_FAST_DELAY();
            if(PG_GPIO_IDR&PG_DIO)bits|=(uint32_t)1u<<i;
            PG_GPIO_BSRR=PG_CLK;
            PG_FAST_DELAY();
        }
        return bits;
    }
#endif
    for(i=0;i<count;i++) {
        GPIO_ResetBits(GPIOA,PG_CLK);
        pg_delay();
        bits|=(uint32_t)GPIO_ReadInputDataBit(GPIOA,PG_DIO)<<i;
        GPIO_SetBits(GPIOA,PG_CLK);
        pg_delay();
    }
    return bits;
}

static uint32_t pg_parity(uint32_t word)
{
    word^=word>>16; word^=word>>8; word^=word>>4;
    return (0x6996u>>(word&15u))&1u;
}

static int pg_transfer(unsigned ap,unsigned read,unsigned address,uint32_t *word)
{
    unsigned attempt;
    unsigned fields=ap|(read<<1)|(address&12u);
    unsigned request=0x81u|(fields<<1)|(pg_parity(fields)<<5);
    for(attempt=0;attempt<24;attempt++) {
        uint32_t ack, parity=0, value=0;
        pg_shift_out(request,8);
        pg_pin(PG_DIO,GPIO_MODE_INPUT);
        pg_clock();
        ack=pg_shift_in(3);
        pg_last_ack=(unsigned)ack;
        if(ack==1 && read) {
            value=pg_shift_in(32);
            parity=pg_shift_in(1);
        }
        if(ack!=1 && ack!=2 && ack!=4) {
            unsigned extra;
            for(extra=0;extra<33;extra++)pg_clock();
        }
        pg_clock();
        pg_pin(PG_DIO,GPIO_MODE_OUTPUT_PP);
        if(ack==1 && !read) {
            pg_shift_out(*word,32);
            pg_shift_out(pg_parity(*word),1);
        }
        if(ack==1)pg_shift_out(0,8);
        pg_drive(PG_DIO,1);
        if(ack==1) {
            if(!read)return 1;
            if(parity!=pg_parity(value))return 0;
            *word=value;
            return 1;
        }
        if(ack!=2)return 0;
    }
    return 0;
}

static int pg_dp_write(unsigned reg,uint32_t value)
{
    return pg_transfer(0,0,reg,&value);
}

static int pg_dp_read(unsigned reg,uint32_t *value)
{
    return pg_transfer(0,1,reg,value);
}

static int pg_ap_write(unsigned reg,uint32_t value)
{
    return pg_transfer(1,0,reg,&value);
}

static int pg_read(uint32_t address,uint32_t *value)
{
    return pg_ap_write(4,address) && pg_transfer(1,1,12,value) && pg_dp_read(12,value);
}

static int pg_write(uint32_t address,uint32_t value)
{
    uint32_t flush;
    return pg_ap_write(4,address) && pg_ap_write(12,value) && pg_dp_read(12,&flush);
}

static int pg_wait_value(uint32_t address,uint32_t mask,uint32_t expected,unsigned tries)
{
    uint32_t value;
    while(tries--) {
        if(!pg_read(address,&value))return 0;
        if((value&mask)==expected)return 1;
    }
    return 0;
}

static int pg_register(unsigned reg,uint32_t value)
{
    /* DCRDR and DCRSR writes remain ordered on the same MEM-AP. Drain after DCRSR. */
    return pg_ap_write(4,PG_DCRDR) && pg_ap_write(12,value) && pg_write(PG_DCRSR,0x10000u|reg) &&
        pg_wait_value(PG_DHCSR,PG_REG_READY,PG_REG_READY,100);
}

static int pg_invoke(uint32_t entry,uint32_t a,uint32_t b,uint32_t c,uint32_t d,
                     uint32_t stack_arg,uint32_t *result)
{
    uint32_t pc;
    if(!pg_write(PG_STACK,stack_arg) ||
        !pg_register(0,a) || !pg_register(1,b) || !pg_register(2,c) || !pg_register(3,d) ||
        !pg_register(9,PG_CODE+FLASH_ALGO_RW_OFFSET) || !pg_register(20,1) ||
        !pg_register(13,PG_STACK) || !pg_register(14,PG_RETURN|1u) ||
        !pg_register(16,0x01000000u) || !pg_register(15,(PG_CODE+entry)&~1u) ||
        !pg_write(PG_DHCSR,PG_KEY|1u) ||
        !pg_wait_value(PG_DHCSR,PG_HALT,PG_HALT,16000) ||
        !pg_write(PG_DCRSR,15) || !pg_wait_value(PG_DHCSR,PG_REG_READY,PG_REG_READY,100) ||
        !pg_read(PG_DCRDR,&pc) || ((pc&~1u)!=PG_RETURN && (pc&~1u)!=PG_RETURN+2u) ||
        !pg_write(PG_DCRSR,0) || !pg_wait_value(PG_DHCSR,PG_REG_READY,PG_REG_READY,100) ||
        !pg_read(PG_DCRDR,result))return 0;
    return 1;
}

static int pg_call(uint32_t entry,uint32_t a,uint32_t b,uint32_t c)
{
    uint32_t result;
    return pg_invoke(entry,a,b,c,0,0,&result) && result==0;
}

static int pg_fill(uint32_t address,const uint8_t *bytes,unsigned length)
{
    unsigned i;
    uint32_t word,status;
    /* PG_BUFFER is 1 KiB aligned. Both callers fit in one TAR increment region. */
    if(!pg_ap_write(4,address))return 0;
    for(i=0;i<length;i+=4) {
        word=~0u;
        if(bytes)memcpy(&word,bytes+i,4);
        if(!pg_ap_write(12,word))return 0;
    }
    return pg_dp_read(12,&word) && pg_dp_read(4,&status) && (status&0xB2u)==0;
}

static int pg_flash_read_register(uint32_t command,unsigned length,uint32_t *value)
{
    uint32_t result;
    return pg_write(PG_BUFFER,~0u) &&
        pg_invoke(FLASH_ALGO_FLASH_Transfer,command,0,1,PG_BUFFER,length,&result) &&
        result==0 && pg_read(PG_BUFFER,value);
}

static int pg_capacity_512(uint32_t jedec)
{
    return ((jedec>>16)&0xFFu)==0x13u && (jedec&0xFFu)!=0 && (jedec&0xFFu)!=0xFFu;
}

static void pg_release(int hold_reset)
{
    timer_delete(&pg_timer);
    if(pg_pins) {
        pg_pin(PG_CLK|PG_DIO,GPIO_MODE_INPUT);
        if(hold_reset)pg_reset_assert();
        else pg_pin_pull(PG_RESET,GPIO_MODE_INPUT,GPIO_PULL_DOWN);
    }
    pg_held_reset=(uint8_t)hold_reset;
    pg_active=pg_mode=0;
    pg_chip_erased=pg_crc_verified=0;
    pg_written_end=0;
}

static void pg_normal_baud(void)
{
    pg_frame_used=0;
    pg_uart_state=PG_UART_NORMAL;
    if(trans_uart_baud_update(115200u))s_cmd_rsp_fmt_out("+VCRPG:SLOW");
}

static void pg_expired(uint8_t event,void *arg)
{
    (void)event;
    (void)arg;
    pg_timer=NULL;
    pg_release(pg_touched);
    if(pg_uart_state!=PG_UART_NORMAL)pg_normal_baud();
}

static void pg_change_baud(uint8_t event,void *arg)
{
    (void)event;
    (void)arg;
    pg_baud_timer=NULL;
    if(pg_uart_state==PG_UART_UP && trans_uart_baud_update(pg_baud)) {
        pg_uart_state=PG_UART_FAST;
        TIMER_CREATE_ONESHOT(&pg_timer,pg_baud==921600u?PG_TRIAL_MS:PG_LEASE_MS,NULL,pg_expired);
        if(pg_timer) {
            s_cmd_rsp_fmt_out("+VCRPG:FAST");
            return;
        }
    }
    pg_normal_baud();
}

static int pg_schedule_baud(uint8_t state)
{
    pg_uart_state=state;
    TIMER_CREATE_ONESHOT(&pg_baud_timer,PG_BAUD_GUARD_MS,NULL,pg_change_baud);
    return pg_baud_timer!=NULL;
}

void vcr_flash_pins_idle(void)
{
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA|RCC_APB2_PERIPH_AFIO,ENABLE);
    pg_pin(GPIO_PIN_1|PG_CLK|PG_DIO,GPIO_MODE_INPUT);
    /* Hold a floating RESET input low until the powered target pull-up is connected. */
    pg_pin_pull(PG_RESET,GPIO_MODE_INPUT,GPIO_PULL_DOWN);
    pg_pin(PG_LED5,GPIO_MODE_OUTPUT_PP);
    pg_led5_high=1;
    pg_led5_stop();
}

static int pg_mode_set(uint8_t mode)
{
    if(pg_mode==mode)return 1;
    if(pg_mode && !pg_call(FLASH_ALGO_UnInit,pg_mode,0,0))return 0;
    pg_mode=0;
    if(!pg_call(FLASH_ALGO_Init,PG_BASE,12000000u,mode))return 0;
    pg_mode=mode;
    return 1;
}

static int pg_attach(int reset_held)
{
    unsigned i;
    pg_link_step=reset_held?"DPIDR_RESET":"DPIDR_RUN";
    pg_shift_out(~0u,32);pg_shift_out(~0u,32);pg_shift_out(0xE79Eu,16);
    pg_shift_out(~0u,32);pg_shift_out(~0u,32);pg_shift_out(0,8);
    if(!pg_dp_read(0,&pg_dpidr)) {
        /* FAULT can latch a DP error. Clear it once and retry the identity read. */
        if(pg_last_ack!=4 || !pg_dp_write(0,0x1Eu) || !pg_dp_read(0,&pg_dpidr))return 0;
    }
    if((pg_dpidr&0xFFFu)!=0x477u)return 0;
    pg_link_step=reset_held?"POWER_RESET":"POWER_RUN";
    if(!pg_dp_write(0,0x1Eu) || !pg_dp_write(8,0) || !pg_dp_write(4,0x50000000u))return 0;
    for(i=0;i<100;i++) {
        if(pg_dp_read(4,&pg_ctrlstat) && (pg_ctrlstat&0xA0000000u)==0xA0000000u)break;
    }
    if(i==100)return 0;
    pg_link_step=reset_held?"MEMAP_RESET":"MEMAP_RUN";
    if(!pg_ap_write(0,0x23000052u) || !pg_write(PG_DHCSR,PG_KEY|3u))return 0;
    if(reset_held) {
        pg_link_step="RESET_CATCH";
        if(!pg_write(PG_DEMCR,1u))return 0;
        pg_link_step="RESET_CATCH_RELEASE";
        if(!pg_reset_release())return 0;
    }
    pg_link_step=reset_held?"HALT_RESET":"HALT_RUN";
    for(i=0;i<1200;i++) {
        if(!pg_read(PG_DHCSR,&pg_dhcsr))return 0;
        if((pg_dhcsr&PG_HALT)!=0)return 1;
    }
    return 0;
}

static void pg_swd_drive(void)
{
    pg_drive(PG_CLK|PG_DIO,1);
    pg_pin(PG_CLK|PG_DIO,GPIO_MODE_OUTPUT_PP);
}

static uint32_t pg_begin(void)
{
    unsigned i;
    uint32_t reg;
    if(pg_active)return PG_PROTOCOL_FAIL;
    pg_touched=pg_held_reset;
    memset(pg_written,0,sizeof(pg_written));
    pg_written_end=0;
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOA|RCC_APB2_PERIPH_AFIO,ENABLE);
    pg_pin(GPIO_PIN_1|PG_CLK|PG_DIO,GPIO_MODE_INPUT);
    pg_pins=1;
    pg_last_ack=0;
    pg_dpidr=pg_ctrlstat=pg_dhcsr=0;
    pg_link_step="RESET_LOW";
    if(!pg_reset_hold())return PG_CONNECT_FAIL;
    pg_link_step="RESET_RELEASE";
    if(!pg_reset_release())return PG_CONNECT_FAIL;
    /* Match the known-good probe workflow: connect before the APP switches to CAT1. */
    pg_swd_drive();
    if(!pg_attach(0)) {
        s_cmd_rsp_fmt_out("+VCRPG:RESET,%s,%u",pg_link_step,pg_last_ack);
        pg_pin(PG_CLK|PG_DIO,GPIO_MODE_INPUT);
        pg_link_step="RESET_LOW";
        if(!pg_reset_hold())return PG_CONNECT_FAIL;
        pg_swd_drive();
        if(!pg_attach(1))return PG_CONNECT_FAIL;
    }
    if(!pg_read(0xE000ED00u,&reg) || ((reg>>4)&0xFFFu)!=0xC20u)return PG_TARGET_FAIL;
    for(i=0;i<sizeof(flash_algo_code)/sizeof(flash_algo_code[0]);i++)
        if(!pg_write(PG_CODE+i*4u,flash_algo_code[i]))return PG_LOADER_FAIL;
    for(i=0;i<sizeof(flash_algo_code)/sizeof(flash_algo_code[0]);i++)
        if(!pg_read(PG_CODE+i*4u,&reg) || reg!=flash_algo_code[i])return PG_LOADER_FAIL;
    if(!pg_write(PG_RETURN,0xE7FEBE00u))return PG_LOADER_FAIL;
    if(!pg_mode_set(PG_MODE_VERIFY))return PG_LOADER_FAIL;
    if(!pg_flash_read_register(0x9Fu,3,&reg)) {
        s_cmd_rsp_fmt_out("+VCRPG:LINK,JEDEC_READ_FAILED");
        return PG_TARGET_FAIL;
    }
    /* JEDEC capacity 0x13 is exactly 2^19 bytes. Refuse smaller and larger parts. */
    if(!pg_capacity_512(reg)) {
        s_cmd_rsp_fmt_out("+VCRPG:LINK,JEDEC_CAPACITY,ID=%02X%02X%02X",
            (unsigned)(reg&0xFFu),(unsigned)((reg>>8)&0xFFu),(unsigned)((reg>>16)&0xFFu));
        return PG_TARGET_FAIL;
    }
    pg_active=1;
    return 0;
}

static uint32_t pg_erase_chip(void)
{
    static const uint32_t samples[]={PG_BASE,PG_BASE+0x40000u,PG_FLASH_END-PG_CHUNK};
    uint32_t start,status,verified;
    unsigned i,attempt;
    if(pg_chip_erased || !pg_mode_set(PG_MODE_ERASE))return PG_LOADER_FAIL;
    pg_touched=1;
    if(!pg_call(FLASH_ALGO_EraseChip,0,0,0))return PG_ERASE_FAIL;
    start=co_timer_get_current_ms();
    for(attempt=0;attempt<20000u;attempt++) {
        if(!pg_flash_read_register(5u,1,&status) || (status&0xFFu)==0xFFu)
            return PG_ERASE_FAIL;
        if((status&1u)==0)break;
        if((uint32_t)(co_timer_get_current_ms()-start)>=PG_CHIP_TIMEOUT_MS)return PG_ERASE_FAIL;
    }
    if(attempt==20000u)return PG_ERASE_FAIL;
    if(!pg_fill(PG_BUFFER,NULL,PG_CHUNK))return PG_ERASE_FAIL;
    for(i=0;i<sizeof(samples)/sizeof(samples[0]);i++) {
        if(!pg_invoke(FLASH_ALGO_Verify,samples[i],PG_CHUNK,PG_BUFFER,0,0,&verified) ||
            verified!=samples[i]+PG_CHUNK)return PG_ERASE_FAIL;
    }
    pg_chip_erased=1;
    return 0;
}

static uint32_t pg_operation(char op,uint32_t address,const uint8_t *bytes,unsigned length)
{
    unsigned page;
    uint32_t span,crc,result;
    if(op=='B' && !address && !length)return pg_begin();
    if(op=='X' && !address && !length){pg_release(pg_touched);return 0;}
    if(!pg_active)return PG_PROTOCOL_FAIL;
    if(op=='E' && address==PG_BASE && !length)
        return pg_chip_erased?PG_PROTOCOL_FAIL:pg_erase_chip();
    if(!pg_chip_erased)return PG_PROTOCOL_FAIL;
    if(op=='F' && !address && !length) {
        if(!pg_crc_verified)return PG_VERIFY_FAIL;
        if((pg_mode && !pg_call(FLASH_ALGO_UnInit,pg_mode,0,0)) ||
            !pg_write(PG_DEMCR,0))return PG_RESET_FAIL;
        if(!pg_reset_hold() || !pg_write(PG_DHCSR,PG_KEY))
            return PG_RESET_FAIL;
        if(!pg_reset_release())return PG_RESET_FAIL;
        pg_touched=0;
        pg_release(0);
        return 0;
    }
    if(op=='C' && address==PG_BASE && length==PG_CRC_REQUEST && !pg_crc_verified) {
        memcpy(&span,bytes,4);
        memcpy(&crc,bytes+4,4);
        if(!pg_written[0] || !pg_written[0x4000u/PG_PAGE] ||
            !span || span>PG_IMAGE_END-PG_BASE ||
            span!=((pg_written_end-PG_BASE+PG_SECTOR-1u)&~(PG_SECTOR-1u)))return PG_PROTOCOL_FAIL;
        if(!pg_mode_set(PG_MODE_VERIFY))return PG_LOADER_FAIL;
        if(!pg_invoke(FLASH_ALGO_Verify_CRC32,address,span,crc,0,0,&result)) {
            s_cmd_rsp_fmt_out("+VCRPG:LINK,VERIFY_CRC_READ,ADDR=%08X,LEN=%08X",
                              (unsigned)address,(unsigned)span);
            return PG_VERIFY_FAIL;
        }
        if(result!=0) {
            s_cmd_rsp_fmt_out("+VCRPG:LINK,VERIFY_CRC_MISMATCH,ADDR=%08X,LEN=%08X,EXP=%08X",
                              (unsigned)address,(unsigned)span,(unsigned)crc);
            return PG_VERIFY_FAIL;
        }
        pg_crc_verified=1;
        return 0;
    }
    if(address<PG_BASE || address>=PG_IMAGE_END)return PG_PROTOCOL_FAIL;
    page=(address-PG_BASE)/PG_PAGE;
    if(op=='P' && length==PG_PAGE && !(address&(PG_PAGE-1u))) {
        if(pg_crc_verified || pg_written[page])return PG_PROTOCOL_FAIL;
        if(!pg_mode_set(PG_MODE_PROGRAM))return PG_LOADER_FAIL;
        if(!pg_fill(PG_BUFFER,bytes,PG_PAGE))return PG_WRITE_FAIL;
        if(!pg_call(FLASH_ALGO_ProgramPage,address,PG_PAGE,PG_BUFFER))return PG_WRITE_FAIL;
        pg_written[page]=1;
        if(address+PG_PAGE>pg_written_end)pg_written_end=address+PG_PAGE;
        return 0;
    }
    return PG_PROTOCOL_FAIL;
}

static int pg_hex(const char *text,unsigned length,uint32_t *value)
{
    *value=0;
    while(length--) {
        unsigned c=(unsigned char)*text++;
        if(c>='0' && c<='9')c-='0';
        else if(c>='A' && c<='F')c=c-'A'+10u;
        else return 0;
        *value=(*value<<4)|c;
    }
    return 1;
}

static uint32_t pg_crc(const void *data,unsigned length)
{
    const uint8_t *bytes=data;
    uint32_t crc=~0u;
    unsigned bit;
    while(length--) {
        crc^=*bytes++;
        for(bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1u)?0xEDB88320u:0);
    }
    return ~crc;
}

static void pg_reply(uint32_t seq,char op,uint32_t address,const uint8_t *bytes,unsigned length,uint32_t crc)
{
    uint32_t error;
    if(pg_uart_state!=PG_UART_FAST || (op=='B' && pg_baud==921600u && !pg_trial_confirmed))
        error=PG_PROTOCOL_FAIL;
    else if(pg_have_reply && seq==pg_last_seq)error=crc==pg_last_crc?pg_last_error:PG_PROTOCOL_FAIL;
    else if(pg_active && (op=='B' || seq!=pg_last_seq+1u))error=PG_PROTOCOL_FAIL;
    else {
        timer_delete(&pg_timer);
        error=pg_operation(op,address,bytes,length);
        if(!error && op=='F' && !address && !length)pg_led5_start();
        if(!error && pg_active) {
            TIMER_CREATE_ONESHOT(&pg_timer,PG_LEASE_MS,NULL,pg_expired);
            if(!pg_timer)error=PG_PROTOCOL_FAIL;
        }
        pg_have_reply=1;pg_last_seq=seq;pg_last_crc=crc;pg_last_error=error;
    }
    if(error==PG_CONNECT_FAIL)
        s_cmd_rsp_fmt_out("+VCRPG:LINK,%s,ACK=%u,DP=%08X,CTRL=%08X,DHCSR=%08X",
                          pg_link_step,pg_last_ack,(unsigned)pg_dpidr,
                          (unsigned)pg_ctrlstat,(unsigned)pg_dhcsr);
    s_cmd_rsp_fmt_out("+VCRPG:%08X,%08X",(unsigned)seq,(unsigned)error);
    if(pg_uart_state==PG_UART_FAST && (error || op=='F' || op=='X')) {
        if(error)pg_release(pg_touched);
        if(!pg_schedule_baud(PG_UART_DOWN))pg_normal_baud();
    }
}

/* Intercept a binary page before the SDK AT parser sees its raw payload. */
static int pg_receive_byte(uint8_t value)
{
    uint32_t seq,address,crc;
    if(pg_uart_state!=PG_UART_FAST || s_cmd_rsp_fmt_out!=(cmd_rsp_fmt_out_t)trans_uart_event_ind)return 0;
    if(!pg_frame_used && value!=0xA5u)return 0;
    if(pg_frame_used==1 && value!=0x5Au) {
        pg_frame_used=value==0xA5u?1u:0u;
        return 1;
    }
    pg_frame[pg_frame_used++]=value;
    if(pg_frame_used!=PG_FRAME_SIZE)return 1;
    pg_frame_used=0;
    memcpy(&seq,pg_frame+2,4);
    memcpy(&address,pg_frame+6,4);
    memcpy(&crc,pg_frame+10+PG_PAGE,4);
    if(crc!=pg_crc(pg_frame+2,PG_PAGE+8)) {
        /* A corrupt trial frame must not change baud before the host's trial timeout. */
        if(pg_baud==921600u && !pg_active && !pg_have_reply)return 1;
        pg_release(pg_touched);
        s_cmd_rsp_fmt_out("+VCRPG:LINK,PAGE_FRAME_CRC");
        s_cmd_rsp_fmt_out("+VCRPG:%08X,%08X",(unsigned)seq,(unsigned)PG_PROTOCOL_FAIL);
        s_cmd_rsp_fmt_out("OK");
        if(!pg_schedule_baud(PG_UART_DOWN))pg_normal_baud();
        return 1;
    }
    /* Address zero is a UART-only probe before the first operation of a fast session. */
    if(pg_baud==921600u && !pg_have_reply && !pg_active && address==0) {
        pg_trial_confirmed=1;
        s_cmd_rsp_fmt_out("+VCRPG:%08X,00000000",(unsigned)seq);
        s_cmd_rsp_fmt_out("OK");
        return 1;
    }
    pg_reply(seq,'P',address,pg_frame+10,PG_PAGE,crc);
    s_cmd_rsp_fmt_out("OK");
    return 1;
}

static int at_vcrpg_handler(const char *match,const char *argument)
{
    unsigned body,length,i;
    uint32_t seq,address,crc,value;
    uint8_t bytes[PG_CRC_REQUEST];
    const char *line=argument+1;
    (void)match;
    /* The SDK shares the AT parser with BLE. Keep target programming on USB UART. */
    if(s_cmd_rsp_fmt_out!=(cmd_rsp_fmt_out_t)trans_uart_event_ind)return CMD_RUNING_FAILED;
    if(!strcmp(argument,"?")) {
        s_cmd_rsp_fmt_out("+VCRPG:5,A02,512,CHIP_ERASE,CRC32,921600");
        return CMD_NO_ERR;
    }
    if(!strcmp(argument,">") || !strcmp(argument,"^")) {
        if(pg_uart_state!=PG_UART_NORMAL || pg_active)return CMD_RUNING_FAILED;
        pg_led5_stop();
        pg_have_reply=0;
        pg_trial_confirmed=0;
        pg_baud=*argument=='^'?921600u:460800u;
        if(pg_schedule_baud(PG_UART_UP))return CMD_NO_ERR;
        pg_uart_state=PG_UART_NORMAL;
        return CMD_RUNING_FAILED;
    }
    if(!strcmp(argument,"!")) {
        s_cmd_rsp_fmt_out("+VCRPG:PINS,RESET=%u,CLK=%u,DIO=%u,HOLD=%u",
            (unsigned)GPIO_ReadInputDataBit(GPIOA,PG_RESET),
            (unsigned)GPIO_ReadInputDataBit(GPIOA,PG_CLK),
            (unsigned)GPIO_ReadInputDataBit(GPIOA,PG_DIO),(unsigned)pg_held_reset);
        return CMD_NO_ERR;
    }
    length=strlen(argument);
    if(*argument!='=' || (length!=30 && length!=30+2*PG_CRC_REQUEST) ||
        line[8]!=',' || line[10]!=',' || line[19]!=',' ||
        !pg_hex(line,8,&seq) || !pg_hex(line+11,8,&address))return CMD_INVALID_FORMAT;
    body=length-10;
    if(line[body]!=',' || !pg_hex(line+body+1,8,&crc) || crc!=pg_crc(line,body))
        return CMD_INVALID_FORMAT;
    length=(body-20)/2;
    for(i=0;i<length;i++) {
        if(!pg_hex(line+20+i*2,2,&value))return CMD_INVALID_FORMAT;
        bytes[i]=(uint8_t)value;
    }
    pg_reply(seq,line[9],address,bytes,length,crc);
    return CMD_NO_ERR;
}
