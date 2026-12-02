"""Release CAT1 UART pins when the modem is powered off, against GPIO/USART mocks."""
from pathlib import Path
import tempfile,subprocess
r=Path(__file__).resolve().parents[1]
s=(r/'bleuart/cat1/cat1/cat1_usart1.c').read_text(encoding='utf-8')
a=s.index('void USART1_CAT1_PinsRelease(void)')
b=s.index('void USART1_CAT1_IRQHandler(void)',a)
mock=r"""#include <stdint.h>
#include <assert.h>
#include <stdio.h>
typedef struct{unsigned Pin,GPIO_Mode,GPIO_Pull,GPIO_Alternate;}GPIO_InitType;
#define GPIOA 1
#define USART1 2
#define USART1_IRQn 37
#define USART_DMAREQ_RX 1
#define USART_DMAREQ_TX 2
#define DISABLE 0
#define ENABLE 1
#define USART_FLAG_OREF 8
#define GPIO_MODE_OUTPUT_PP 1
#define GPIO_MODE_INPUT 3
#define GPIO_NO_PULL 0
#define USART1_CFG_GPIO_PORT GPIOA
#define USART1_CFG_TX_PIN 0x10
#define USART1_CFG_RX_PIN 0x20
static unsigned uart_on=1,dma_req=1,odr=0xffff,odr_at_init,ore,nvic;
static GPIO_InitType seen[2];
static unsigned nseen;
static void USART_Enable(unsigned u,unsigned on){assert(u==USART1);uart_on=on;}
static void USART_EnableDMA(unsigned u,unsigned b,unsigned on){assert(u==USART1&&b==3);dma_req=on;}
static unsigned USART_ReceiveData(unsigned u){assert(u==USART1);return 0;}
static void USART_ClrFlag(unsigned u,unsigned f){assert(u==USART1&&f==USART_FLAG_OREF);++ore;}
static void NVIC_ClearPendingIRQ(int i){assert(i==USART1_IRQn);++nvic;}
static void GPIO_ResetBits(unsigned p,unsigned pins){assert(p==GPIOA);odr&=~pins;}
static void GPIO_InitStruct(GPIO_InitType*p){*p=(GPIO_InitType){0};}
static void GPIO_InitPeripheral(unsigned p,GPIO_InitType*g){assert(p==GPIOA);odr_at_init=odr;seen[nseen++]=*g;}
"""
main=r"""
int main(void){
 USART1_CAT1_PinsRelease();
 assert(!uart_on&&!dma_req&&ore==1&&nvic==1);
 assert(nseen==2);
 assert(seen[0].Pin==0x10&&seen[0].GPIO_Mode==GPIO_MODE_OUTPUT_PP&&!seen[0].GPIO_Pull);
 assert(seen[1].Pin==0x20&&seen[1].GPIO_Mode==GPIO_MODE_INPUT&&!seen[1].GPIO_Pull);
 /* TX drive低必须在切成输出之前写入 ODR，避免切换瞬间出现高电平毛刺 */
 assert(!(odr_at_init&0x10)&&(odr_at_init&0x20));
 puts("cat1 pins: modem-off park disables USART/DMA, TX low-before-mode, RX no-pull, ORE/pending cleared PASS");return 0;
}
"""
with tempfile.TemporaryDirectory(prefix='vcr_cat1_pins_') as d:
 p=Path(d);(p/'pins.c').write_text(mock+s[a:b]+main,encoding='utf-8');exe=p/'pins.exe'
 subprocess.run(['gcc','-std=c99','-O2','-Wall','-Wextra','-Werror',str(p/'pins.c'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
