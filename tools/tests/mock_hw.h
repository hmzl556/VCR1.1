#ifndef MOCK_HW_H
#define MOCK_HW_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#define ENABLE 1
#define DISABLE 0
#define TIM3_IRQn 16
#define TIM6_IRQn 20
#define RCC_APB1_PERIPH_TIM6 2
#define TIM_INT_UPDATE 1u
#define TIM_FLAG_UPDATE 1u
#define TIM_OCMODE_PWM1 0x60u
#define TIM_OUTPUT_STATE_ENABLE 1u
#define TIM_OC_POLARITY_HIGH 0u
#define TIM_OC_PRE_LOAD_DISABLE 0u
#define IRC_IRQn 31
#define RCC_APB1_PERIPH_TIM3 1
#define RCC_APB2_PERIPH_GPIOB 1
#define RCC_APB2_PERIPH_AFIO 2
#define RCC_AHBPCLKEN_IRCEN 1
#define RCC_AHBRST_IRCRST 1
#define GPIO_PIN_4 16u
#define GPIO_PIN_5 32u
#define GPIO_MODE_AF_PP 2
#define GPIO_PULL_UP 1
#define GPIO_NO_PULL 0
#define GPIO_AF2 2
#define GPIO_AF2_TIM3 2
#define TIM_CNT_MODE_UP 0
#define TIM_CH_2 2
#define TIM_IC_POLARITY_BOTHEDGE 0
#define TIM_IC_POLARITY_FALLING 2
#define TIM_IC_POLARITY_RISING 1
#define TIM_IC_PSC_DIV4 4
#define TIM_IC_SELECTION_DIRECTTI 0
#define TIM_IC_PSC_DIV1 0
#define TIM_INT_CC1 2u
#define TIM_INT_CC2 4u
#define TIM_FLAG_CC1 2u
#define TIM_FLAG_CC2 4u
#define TIM_FLAG_CC2OF 1024u
#define IR_CTRL_ENABLE_Msk 4u
#define IR_CTRL_TX_START_Msk 8u
#define IR_CTRL_CODE_FIFO_RESET_Msk 1u
#define IR_CTRL_REP_FIFO_RESET_Msk 2u
#define IR_STATUS_BUSY 1024u
#define IR_IRQ_FLAG 2048u
#define FlashOperationSuccess 0u
#define co_printf(...) ((void)0)
typedef struct {uint32_t DINTEN, STS, CCDAT1, CCDAT2, CNT, CCEN, CCMOD1, CTRL1, PSC, AR;} TIM_Module;
typedef struct {uint32_t PID;} GPIO_Module;
typedef struct {uint32_t AHBPCLKEN, AHBPRST, APB1PCLKEN, APB2PCLKEN;} RCC_Module;
typedef struct {uint32_t FREQ_CARRIER_ON,FREQ_CARRIER_OFF,LOGIC_ZERO_TIME,LOGIC_ONE_TIME,CTRL,STATUS,CODE_FIFO;} IRC_Module;
typedef struct {unsigned Pin, GPIO_Mode, GPIO_Pull, GPIO_Alternate;} GPIO_InitType;
typedef struct {unsigned Prescaler,Period,CntMode;} TIM_TimeBaseInitType;
typedef struct {unsigned Channel,IcPolarity,IcSelection,IcPrescaler,IcFilter;} TIM_ICInitType;
typedef struct {unsigned OcMode,OutputState,OcPolarity,Pulse;} OCInitType;
static TIM_Module timer3, timer6;
static GPIO_Module portb;
static RCC_Module rcc;
static IRC_Module irc;
#define TIM3 (&timer3)
#define TIM6 (&timer6)
#define GPIOB (&portb)
#define RCC (&rcc)
#define IRC (&irc)
static uint32_t now_ms, ota_busy;
static uint32_t app_now_ms(void){return now_ms;}
static uint32_t udp_ota_session_busy(void){return ota_busy;}
/* 键值下载会话：默认未激活，用例可通过 upg_busy_mock 置位。
 * 组合键在会话中触发配对/解配会先调用 upg_session_end() 收尾会话
 * （已连接+已绑定时按配对组合键是保持现状的例外：不断连也不收尾会话）。 */
static uint8_t upg_busy_mock;
static unsigned upg_end_mock;
static bool upg_session_busy(void){return upg_busy_mock != 0u;}
static void upg_session_end(void){++upg_end_mock;upg_busy_mock=0u;}
/* APP 停在键值下载页（UPG 通知已订阅，5 分钟保鲜内）：用例可通过 upg_sub_mock 置位 */
static uint8_t upg_sub_mock;
static bool ble_upg_is_subscribed(void){return upg_sub_mock != 0u;}
/* 恢复出厂清键值覆盖层：用例可通过 store_erase_mock 观察调用 */
static unsigned store_erase_mock;
static bool upg_store_erase_all(void){++store_erase_mock;return true;}
/* 控制目标持久化桩：夹具默认 1 便于通用路由用例走双控；出厂默认 2 由 test_upg_flow 验证真实存储实现 */
static uint8_t ctrl_target_mock = 1u;
static unsigned ctrl_save_mock;
static uint8_t upg_ctrl_target_load(void){return ctrl_target_mock;}
static bool upg_ctrl_target_save(uint8_t t){ctrl_target_mock=t;++ctrl_save_mock;return true;}

/* 下载层（ETV）：默认无下载值，用例可通过 ir_dl_mock / ir_dl_seq_mock 打开。
 * ir_dl_tv_only 模拟"只下载了电视机键值"：irstb 没有、irtv 每键都有，
 * 用来验证非电视专属键会改走电视通道（联调期要求）。 */
static uint8_t ir_dl_mock;
static uint8_t ir_dl_tv_only;
static uint16_t ir_dl_seq_mock, ir_learn_seq_mock;
static unsigned ir_dl_sent, ir_dl_repeats;
static bool ir_dl_last_tv, ir_dl_rep_tv;
static uint8_t ir_dl_rep_key, ir_dl_rep_idx;
static bool ir_dl_available(uint8_t key, bool tv)
{
    if (ir_dl_tv_only) { (void)key; return tv; }
    (void)key; (void)tv;
    return ir_dl_mock != 0u;
}
static uint16_t ir_dl_seq(bool tv){(void)tv;return ir_dl_seq_mock;}
/* 某一侧是否下载过键值：tv_only 时只有 irtv，机顶盒侧为空 */
static bool ir_dl_file_available(bool tv)
{
    if (ir_dl_tv_only) { return tv; }
    return ir_dl_mock != 0u;
}
/* 蓝牙键值文件（只读 blestb）：默认没有，避免触发 tv_only 之外的改道逻辑 */
static bool ble_key_file_available(void){return false;}
static bool ir_dl_send(uint8_t key, bool tv){(void)key;ir_dl_last_tv=tv;++ir_dl_sent;return true;}
static bool ir_dl_send_repeat(uint8_t key, bool tv, uint8_t idx)
{ir_dl_last_tv=tv;++ir_dl_sent;++ir_dl_repeats;ir_dl_rep_key=key;ir_dl_rep_tv=tv;ir_dl_rep_idx=idx;return true;}
/* 学习区序号：test_wave_store 直接用真实的 ir_wave_store.c，那里已有实现 */
#ifndef MOCK_NO_WAVE_STORE_SEQ
static uint32_t ir_wave_store_seq(void){return ir_learn_seq_mock;}
#endif
static void RCC_EnableAPB1PeriphClk(unsigned a,unsigned b){(void)a;(void)b;}
static void RCC_EnableAPB2PeriphClk(unsigned a,unsigned b){(void)a;(void)b;}
static void GPIO_InitStruct(GPIO_InitType *p){memset(p,0,sizeof(*p));}
static unsigned ir_mock_pin_mode[16],ir_mock_pin_af[16];
static void GPIO_InitPeripheral(GPIO_Module *p,GPIO_InitType *v){unsigned i;(void)p;
 for(i=0;i<16;i++)if(v->Pin&(1u<<i)){ir_mock_pin_mode[i]=v->GPIO_Mode;ir_mock_pin_af[i]=v->GPIO_Alternate;}}
static void GPIO_ResetBits(GPIO_Module *p,unsigned v){(void)p;(void)v;}
static void NVIC_DisableIRQ(unsigned a){(void)a;}
static void NVIC_EnableIRQ(unsigned a){(void)a;}
static void NVIC_ClearPendingIRQ(unsigned a){(void)a;}
static void NVIC_SetPriority(unsigned a,unsigned b){(void)a;(void)b;}
static void TIM_Enable(TIM_Module *p,unsigned a){p->CTRL1=a;}
static void TIM_InitTimBaseStruct(TIM_TimeBaseInitType *p){memset(p,0,sizeof(*p));}
static void TIM_InitTimeBase(TIM_Module *p,TIM_TimeBaseInitType *v){p->PSC=v->Prescaler;p->AR=v->Period;}
static void TIM_InitIcStruct(TIM_ICInitType *p){memset(p,0,sizeof(*p));}
static void TIM_ICInit(TIM_Module *p,TIM_ICInitType *v){(void)v;p->CCMOD1=0x0100u;p->CCEN=0x10u;}
static void TIM_SetCnt(TIM_Module *p,uint16_t v){p->CNT=v;}
static uint16_t TIM_GetCnt(TIM_Module *p){return p->CNT;}
static void TIM_InitOcStruct(OCInitType *p){memset(p,0,sizeof(*p));}
static void TIM_InitOc1(TIM_Module *p,OCInitType *o){p->CCDAT1=o->Pulse;p->CCMOD1=o->OcMode;p->CCEN=1u;}
static void TIM_EnableOc1Preload(TIM_Module *p,unsigned a){(void)p;(void)a;}
static void TIM_ConfigArPreload(TIM_Module *p,unsigned a){(void)p;(void)a;}
#endif
