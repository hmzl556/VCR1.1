from pathlib import Path
import re,sys

def replace(path,a,b):
    s=path.read_text(encoding="utf-8")
    if b in s: return
    if s.count(a)!=1: raise ValueError(f"{path}: {a!r} count {s.count(a)}")
    path.write_text(s.replace(a,b),encoding="utf-8")

def pair_fix(demo):
    at=demo/"user/src/atprocess.c"
    app=demo/"user/src/app_task.c"
    sec=demo/"ble/src/ble_sec.c"
    replace(at, '''    int handle;
    (void)match;
    if (sscanf(arg,"%d",&handle)!=1 || handle<0 || handle>15) return CMD_INVALID_FORMAT;''', '''    int handle;
    char tail;
    (void)match;
    if (*arg++!='=' || sscanf(arg,"%d%c",&handle,&tail)!=1 || handle<0 || handle>15) return CMD_INVALID_FORMAT;''')
    replace(app, '#include "gatt.h"', '#include "gatt.h"\n#include "gap.h"')
    replace(app, '''                if(node->role == MASTER_ROLE) {
                    USER_UART_EVENT_IND("+VCRDOWN:%u", param->disconnect_ind.conhdl);''', '''                if(node->role == MASTER_ROLE) {
                    /* Restore discovery-only security before the next DUT. */
                    gap_set_sec_level(GAP_SECURITY_MODE1_LEVEL1);
                    USER_UART_EVENT_IND("+VCRDOWN:%u", param->disconnect_ind.conhdl);''')
    replace(app, '''    if(!node || node->role!=MASTER_ROLE || !node->ccc_enable) return 0;
    node->smp_state=SMP_PAIRING;''', '''    if(!node || node->role!=MASTER_ROLE || !node->ccc_enable) return 0;
    /* Explicit post-ARM pairing: temporary Just Works encryption, no bonding. */
    gap_set_io_cap(IO_CAPABILITY_NOINPUTNOOUTPUT);
    gap_set_bondable(false);
    gap_set_sec_level(GAP_SECURITY_MODE1_LEVEL2);
    gap_set_mitm_protect(false);
    node->smp_state=SMP_PAIRING;''')
    replace(sec, '#include "app_ble.h"', '#include "app_ble.h"\n#include "rbuf_data.h"')
    replace(sec, '''    else { param.sec_pair_failed.conhdl=param.sec_ency_cmp.conhdl; ble_event_callback(BLE_SMP_PAIR_FAILED,&param); }''', '''    else {
        trans_uart_event_ind("+VCRPAIRERR:%u,ENC,%02X",param.sec_ency_cmp.conhdl,arg->status);
        param.sec_pair_failed.conhdl=param.sec_ency_cmp.conhdl;
        ble_event_callback(BLE_SMP_PAIR_FAILED,&param);
    }''')
    replace(sec, '''    param.sec_pair_failed.conhdl = ble_get_conhdl_by_conidx(arg->peer);
    ble_event_callback(BLE_SMP_PAIR_FAILED, &param);''', '''    param.sec_pair_failed.conhdl = ble_get_conhdl_by_conidx(arg->peer);
    trans_uart_event_ind("+VCRPAIRERR:%u,SMP,%02X",param.sec_pair_failed.conhdl,arg->reason);
    ble_event_callback(BLE_SMP_PAIR_FAILED, &param);''')

def protocol_v2(demo):
    if '+VCRFT:2,BR1601A01,FACTORY' in (demo/'user/src/atprocess.c').read_text(encoding='utf-8') and 'vcr_rc6_decode' in (demo/'user/src/app_task.c').read_text(encoding='utf-8') and 'VCRPAIR' in (demo/'user/src/atprocess.c').read_text(encoding='utf-8'):
        pair_fix(demo)
        return
    # A01 physical RAM bank extends to 0x20004000 (also used by DUT).
    replace(demo/"prj/dat.sct","RW_IRAM0 0x20001c00 0x00001c00","RW_IRAM0 0x20001c00 0x00002400")
    replace(demo/"prj/dat.sct",".ANY (IRAM1)",".ANY (+RW,+ZI,IRAM1)")
    cfg=demo/"user/src/cfg.c"
    s=cfg.read_text(encoding="utf-8")
    for field,first in (("gattc_svcuuid",1),("gattc_wrtchar_uuid",4),("gattc_ntfchar_uuid",3)):
        s=re.sub(r"(\."+field+r"\.u\.uuid128\s*=\s*)\{[^}]+\}",
                 r"\g<1>{0x%02x,0x79,0x8b,0x33,0xb4,0x23,0xcf,0x0d,0x0c,0x4e,0xbc,0xa0,0x61,0x4e,0x76,0xc1}"%first,s)
    cfg.write_text(s,encoding="utf-8")
    app=demo/"user/src/app_task.c"
    replace(app,"node->addr[2], node->addr[1], node->addr[0], node->addr_type);\n                     timer_delete(&s_create_tid);",
        "node->addr[2], node->addr[1], node->addr[0], node->addr_type);\n                     timer_delete(&s_create_tid);\n                     prf_dtsc_enable_prf(node->conhdl);")
    replace(app,"node->ccc_enable = true;\n                    /// update credit",
        "node->ccc_enable = true;\n                    USER_UART_EVENT_IND(\"+VCRGATT:%u\",node->conhdl);\n                    /// update credit")
    at=demo/"user/src/atprocess.c"
    replace(at,'+VCRFT:1,BR1601A01,SCAN_LINK','+VCRFT:2,BR1601A01,FACTORY')
    replace(at,'const cmd_info_t cmd_table[] = {', '''extern void vcr_ir_arm(void);
static int at_vcr_ir_handler(const char *match,const char *arg)
{
    (void)match;
    if (*arg) return CMD_INVALID_FORMAT;
    vcr_ir_arm();
    return CMD_NO_ERR;
}

const cmd_info_t cmd_table[] = {
    {"VCRIR", at_vcr_ir_handler},''')
    main=demo/"user/src/main.c"
    replace(main,"    /* USB Dongle: keep USART/DMA and BLE scheduling available continuously. */",
        "    extern void vcr_ir_poll(void);\n    /* USB Dongle: keep USART/DMA and BLE scheduling available continuously. */")
    replace(main,"        task_schedule();\n    }\n}","        task_schedule();\n        vcr_ir_poll();\n    }\n}")
    replace(demo/"user/inc/app_ble_cfg.h",
        "#define SEC_PARAM_BOND                      1",
        "#define SEC_PARAM_BOND                      0")
    sec=demo/"ble/src/ble_sec.c"
    replace(sec,"    ble_event_callback(BLE_SMP_ENCRY_SUCCESS, &param);",
        "    if (arg->status == 0) ble_event_callback(BLE_SMP_ENCRY_SUCCESS, &param);\n"
        "    else { param.sec_pair_failed.conhdl=param.sec_ency_cmp.conhdl; ble_event_callback(BLE_SMP_PAIR_FAILED,&param); }")
    replace(app,"                if(node) {\n                    if(node->role == 0) {",
        "                if(node) {\n                    USER_UART_EVENT_IND(\"+VCRPAIR:%u,OK\",node->conhdl);\n                    if(node->role == 0) {")
    replace(app,"       case BLE_SMP_PAIR_FAILED: \n            {\n                conn_record_t *node = user_device_find_by_conhdl(param->sec_pair_failed.conhdl);\n                if(node) {",
        "       case BLE_SMP_PAIR_FAILED: \n            {\n                conn_record_t *node = user_device_find_by_conhdl(param->sec_pair_failed.conhdl);\n                if(node) {\n                    USER_UART_EVENT_IND(\"+VCRPAIR:%u,FAIL\",node->conhdl);")
    replace(at,"extern void vcr_ir_arm(void);",
        """extern int vcr_pair_start(uint16_t handle);
static int at_vcr_pair_handler(const char *match,const char *arg)
{
    int handle;
    (void)match;
    if (sscanf(arg,"%d",&handle)!=1 || handle<0 || handle>15) return CMD_INVALID_FORMAT;
    return vcr_pair_start((uint16_t)handle) ? CMD_NO_ERR : CMD_RUNING_FAILED;
}
extern void vcr_ir_arm(void);""")
    replace(at,'    {"VCRIR", at_vcr_ir_handler},',
        '    {"VCRPAIR", at_vcr_pair_handler},\n    {"VCRIR", at_vcr_ir_handler},')
    s=app.read_text(encoding="utf-8")
    if "void vcr_ir_arm(void)" not in s:
        s+=r'''


int vcr_pair_start(uint16_t handle)
{
    conn_record_t *node=user_device_find_by_conhdl(handle);
    if(!node || node->role!=MASTER_ROLE || !node->ccc_enable) return 0;
    node->smp_state=SMP_PAIRING;
    ble_sec_encrypt_req(handle);
    return 1;
}

/* Active-low demodulated IR receiver OUT -> PB5; TIM3_CH2 at 1 MHz.
 * One capture per AT+VCRIR. Validate real NEC envelope and both complements. */
#include "gpio.h"
#include "tim.h"
#include "rcc.h"
static volatile uint16_t vcr_ir_width[80], vcr_ir_last;
static volatile uint8_t vcr_ir_count, vcr_ir_started, vcr_ir_done, vcr_ir_kind;
static tid_t vcr_ir_tid=NULL;
static void vcr_ir_timeout(uint8_t ev, void *arg)
{
    (void)ev;(void)arg;
    NVIC_DisableIRQ(TIM3_IRQn); TIM3->DINTEN=0; TIM_Enable(TIM3,DISABLE);
    vcr_ir_kind=0;
    if (!vcr_ir_done) USER_UART_EVENT_IND("+VCRIR:TIMEOUT");
}


void vcr_ir_arm(void)
{
    GPIO_InitType g; TIM_TimeBaseInitType tb; TIM_ICInitType ic;
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM3,ENABLE);
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_GPIOB|RCC_APB2_PERIPH_AFIO,ENABLE);
    timer_delete(&vcr_ir_tid);
    NVIC_DisableIRQ(TIM3_IRQn);
    TIM_Enable(TIM3,DISABLE); TIM3->DINTEN=0; TIM3->CCEN=0; TIM3->CCMOD1=0;
    GPIO_InitStruct(&g); g.Pin=GPIO_PIN_5; g.GPIO_Mode=GPIO_MODE_AF_PP;
    g.GPIO_Alternate=GPIO_AF2_TIM3; g.GPIO_Pull=GPIO_PULL_UP; GPIO_InitPeripheral(GPIOB,&g);
    TIM_InitTimBaseStruct(&tb); tb.Prescaler=63; tb.Period=65535; tb.CntMode=TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM3,&tb);
    TIM_InitIcStruct(&ic); ic.Channel=TIM_CH_2; ic.IcPolarity=TIM_IC_POLARITY_BOTHEDGE;
    ic.IcPrescaler=TIM_IC_PSC_DIV1; ic.IcSelection=TIM_IC_SELECTION_DIRECTTI; ic.IcFilter=0;
    TIM_ICInit(TIM3,&ic); TIM_SetCnt(TIM3,0); TIM3->STS=0;
    vcr_ir_count=vcr_ir_started=vcr_ir_done=vcr_ir_kind=0;
    NVIC_ClearPendingIRQ(TIM3_IRQn); NVIC_SetPriority(TIM3_IRQn,3);
    TIM3->DINTEN=TIM_INT_CC2; NVIC_EnableIRQ(TIM3_IRQn); TIM_Enable(TIM3,ENABLE);
    TIMER_CREATE_ONESHOT(&vcr_ir_tid,5000,NULL,vcr_ir_timeout);
}
void TIM3_IRQHandler(void)
{
    uint16_t flags=TIM3->STS, t=TIM3->CCDAT2, w=(uint16_t)(t-vcr_ir_last);
    TIM3->STS=(uint16_t)~flags;
    if(flags&TIM_FLAG_CC2OF) { vcr_ir_started=vcr_ir_count=0; return; }
    if(!(flags&TIM_FLAG_CC2) || vcr_ir_done) return;
    vcr_ir_last=t;
    if(!vcr_ir_started) { vcr_ir_started=1; return; }
    if(!vcr_ir_count) {
        if(w>=7000 && w<=11000) vcr_ir_kind=1;
        else if(w>=2264 && w<=3064) vcr_ir_kind=2;
        else return;
    }
    if(vcr_ir_count>=80) { TIM3->DINTEN=0; vcr_ir_done=1;return; }
    vcr_ir_width[vcr_ir_count++]=w;
    if(vcr_ir_kind==1 && vcr_ir_count==67) { TIM3->DINTEN=0; vcr_ir_done=1; }
}
/* Same RC6-6A-32 Manchester prefix and half-bit timing as DUT ir_raw.c. */
static int vcr_rc6_decode(uint32_t *frame)
{
    uint8_t half[76],i,j,n=0,units;
    static const uint8_t prefix[12]={1,0,1,0,1,0,0,1,0,0,1,1};
    uint32_t f=0;
    if(vcr_ir_count<5 || vcr_ir_width[1]<668 || vcr_ir_width[1]>1108)return 0;
    for(i=2;i<vcr_ir_count;i++) {
        uint16_t w=vcr_ir_width[i];
        int error;
        units=(w+222)/444;
        error=(int)w-(int)units*444;
        if(!units || units>3 || error < -180 || error > 180 || n+units>76)return 0;
        for(j=0;j<units;j++)half[n++]=(uint8_t)(!(i&1));
    }
    if(n==75)half[n++]=0;
    if(n!=76)return 0;
    for(i=0;i<12;i++)if(half[i]!=prefix[i])return 0;
    for(i=12;i<76;i+=2){if(half[i]==half[i+1])return 0;f=(f<<1)|half[i];}
    *frame=f;return (f>>16)==0x8010;
}
void vcr_ir_poll(void)
{
    uint8_t i, ok=1;
    uint32_t bits=0;
    if(vcr_ir_kind==2 && !vcr_ir_done && vcr_ir_count>4 &&
       (uint16_t)(TIM3->CNT-vcr_ir_last)>5000u) {
        NVIC_DisableIRQ(TIM3_IRQn);TIM3->DINTEN=0;vcr_ir_done=1;
    }
    if(!vcr_ir_done) return;
    vcr_ir_done=0; timer_delete(&vcr_ir_tid); TIM_Enable(TIM3,DISABLE);
    if(vcr_ir_kind==2) {
        vcr_ir_kind=0;
        if(vcr_rc6_decode(&bits)) USER_UART_EVENT_IND("+VCRIR:RC6,%02X,%02X",(uint8_t)(bits>>8)&0x7F,(uint8_t)bits);
        else USER_UART_EVENT_IND("+VCRIR:INVALID");
        return;
    }
    vcr_ir_kind=0;
    if(vcr_ir_width[1]<3500 || vcr_ir_width[1]>5500 ||
       vcr_ir_width[66]<350 || vcr_ir_width[66]>900) ok=0;
    for(i=0;i<32;i++) {
        uint16_t mark=vcr_ir_width[2+2*i], space=vcr_ir_width[3+2*i];
        if(mark<350 || mark>900) ok=0;
        if(space>=1250 && space<=2100) bits|=1UL<<i;
        else if(space<350 || space>900) ok=0;
    }
    if(((uint8_t)bits^(uint8_t)(bits>>8))!=255 ||
       ((uint8_t)(bits>>16)^(uint8_t)(bits>>24))!=255) ok=0;
    if(ok) USER_UART_EVENT_IND("+VCRIR:NEC,%02X,%02X",(uint8_t)bits,(uint8_t)(bits>>16));
    else USER_UART_EVENT_IND("+VCRIR:INVALID");
}
'''
        app.write_text(s,encoding="utf-8")
    pair_fix(demo)

if __name__=="__main__":
    protocol_v2(Path(sys.argv[1]))
