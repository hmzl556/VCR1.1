"""Exercise the real command parser and flash guards without connecting a board."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
GPIO = """
#include <stdint.h>
typedef struct { uint32_t Pin, GPIO_Mode, GPIO_Pull; } GPIO_InitType;
#define GPIO_PIN_0 1
#define GPIO_PIN_1 2
#define GPIO_PIN_2 4
#define GPIO_PIN_3 8
#define GPIO_PIN_6 0x40
#define GPIO_MODE_INPUT 0
#define GPIO_MODE_OUTPUT_OD 1
#define GPIO_MODE_OUTPUT_PP 2
#define GPIO_NO_PULL 0
#define GPIO_PULL_DOWN 2
#define GPIOA 0
static unsigned bus_accesses;
static unsigned clock_high, swd_reads, swd_sequence, read_while_high;
static unsigned led5_high,led5_mode,reset_pull;
static void GPIO_InitStruct(GPIO_InitType *g) { memset(g,0,sizeof(*g)); }
static void GPIO_InitPeripheral(int bank,GPIO_InitType *g) {(void)bank;if(g->Pin&GPIO_PIN_6)led5_mode=g->GPIO_Mode;if((g->Pin==GPIO_PIN_0) && g->GPIO_Mode==GPIO_MODE_INPUT)reset_pull=g->GPIO_Pull;bus_accesses++;}
static void GPIO_SetBits(int bank,uint16_t pin){(void)bank;if(pin&GPIO_PIN_2)clock_high=1;if(pin&GPIO_PIN_6)led5_high=1;bus_accesses++;}
static void GPIO_ResetBits(int bank,uint16_t pin){(void)bank;if(pin&GPIO_PIN_2)clock_high=0;if(pin&GPIO_PIN_6)led5_high=0;bus_accesses++;}
static unsigned reset_reads,reset_high_after;
static uint8_t GPIO_ReadInputDataBit(int bank,uint16_t pin){
    (void)bank;bus_accesses++;
    if(pin==GPIO_PIN_0 && reset_high_after && ++reset_reads>=reset_high_after)return 1;
    if(pin==GPIO_PIN_3 && swd_sequence){
        if(clock_high)read_while_high++;
        return swd_reads++==0;
    }
    return 0;
}
"""
RCC = """
#define RCC_APB2_PERIPH_GPIOA 1
#define RCC_APB2_PERIPH_AFIO 2
#define ENABLE 1
static void RCC_EnableAPB2PeriphClk(int periph,int enable){(void)periph;(void)enable;}
"""
TASK = """
typedef void *tid_t;
static void timer_delete(tid_t *timer){*timer=0;}
#define TIMER_CREATE_ONESHOT(timer,ms,arg,callback) do{(void)(ms);(void)(arg);(void)(callback);*(timer)=(void*)1;}while(0)
"""
ALGO = """
#define FLASH_ALGO_RW_OFFSET 4
#define FLASH_ALGO_Init 1
#define FLASH_ALGO_UnInit 3
#define FLASH_ALGO_EraseChip 5
#define FLASH_ALGO_ProgramPage 7
#define FLASH_ALGO_Verify 9
#define FLASH_ALGO_Verify_CRC32 11
#define FLASH_ALGO_FLASH_Transfer 13
static const uint32_t flash_algo_code[]={0};
"""
TIMER = """
static uint32_t co_timer_get_current_ms(void){static uint32_t ms;return ms++;}
"""
TEST = r"""
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define CMD_NO_ERR 0
#define CMD_INVALID_FORMAT 1
#define CMD_RUNING_FAILED 2
static char reply[64];
static unsigned baud;
typedef int (*cmd_rsp_fmt_out_t)(const char *,...);
static int trans_uart_event_ind(const char *format,...) {
    va_list args;va_start(args,format);vsnprintf(reply,sizeof(reply),format,args);va_end(args);return 0;
}
static cmd_rsp_fmt_out_t s_cmd_rsp_fmt_out=trans_uart_event_ind;
#include "factory_swd.inc"

static void command(const char *body,uint32_t mask) {
    char frame[300],expected[64];
    snprintf(frame,sizeof(frame),"=%s,%08X",body,pg_crc(body,strlen(body)));
    snprintf(expected,sizeof(expected),"+VCRPG:%.8s,%08X",body,mask);
    pg_uart_state=PG_UART_FAST;
    assert(at_vcrpg_handler("VCRPG",frame)==CMD_NO_ERR);
    if(strcmp(reply,expected))fprintf(stderr,"%s: received %s, expected %s\n",body,reply,expected);
    assert(!strcmp(reply,expected));
}

int main(void) {
    char body[280];
    uint8_t frame[PG_FRAME_SIZE]={0xA5,0x5A};
    uint32_t seq=0x12345678u,address=0x01004000u,crc;
    unsigned i;
    assert(pg_crc("123456789",9)==0xCBF43926u);
    vcr_flash_pins_idle();
    assert(reset_pull==GPIO_PULL_DOWN);
    pg_pins=1;
    pg_release(0);
    assert(reset_pull==GPIO_PULL_DOWN);
    pg_pins=0;
    bus_accesses=0;
    assert(pg_capacity_512(0x1340EFu));
    assert(!pg_capacity_512(0x1240EFu) && !pg_capacity_512(0x1440EFu));
    assert(!pg_capacity_512(0x1340FFu) && !pg_capacity_512(0xFFFFFFFFu));
    assert(at_vcrpg_handler("VCRPG","?")==CMD_NO_ERR);
    assert(!strcmp(reply,"+VCRPG:5,A02,512,CHIP_ERASE,CRC32,921600"));
    assert(at_vcrpg_handler("VCRPG",">")==CMD_NO_ERR && pg_uart_state==PG_UART_UP);
    pg_change_baud(0,0);
    assert(baud==460800 && !strcmp(reply,"+VCRPG:FAST"));
    s_cmd_rsp_fmt_out=NULL;
    assert(!pg_receive_byte(0xA5) && at_vcrpg_handler("VCRPG","?")==CMD_RUNING_FAILED);
    s_cmd_rsp_fmt_out=trans_uart_event_ind;
    memset(frame+10,0xFF,PG_PAGE);
    memcpy(frame+2,&seq,4);
    memcpy(frame+6,&address,4);
    memcpy(frame+10,"\x00\xC0\x00\x20\x09\x40\x00\x01\x70\x47",10);
    memcpy(frame+26,"fw:03080000\n",12);
    crc=pg_crc(frame+2,PG_PAGE+8);
    assert(crc==0xEFF77093u);
    memcpy(frame+10+PG_PAGE,&crc,4);
    for(i=0;i<sizeof(frame);i++)assert(pg_receive_byte(frame[i]));
    assert(pg_last_seq==seq && pg_last_error==PG_PROTOCOL_FAIL && !strcmp(reply,"OK"));
    assert(pg_uart_state==PG_UART_DOWN && bus_accesses==0);
    pg_change_baud(0,0);
    assert(baud==115200 && !strcmp(reply,"+VCRPG:SLOW"));
    pg_uart_state=PG_UART_FAST;
    frame[20]^=1;
    for(i=0;i<sizeof(frame);i++)assert(pg_receive_byte(frame[i]));
    assert(pg_uart_state==PG_UART_DOWN && !strcmp(reply,"OK") && bus_accesses==0);
    pg_change_baud(0,0);
    assert(at_vcrpg_handler("VCRPG","^")==CMD_NO_ERR);
    pg_change_baud(0,0);
    assert(baud==921600 && !strcmp(reply,"+VCRPG:FAST"));
    memset(frame+6,0,4);
    crc=pg_crc(frame+2,PG_PAGE+8);
    memcpy(frame+10+PG_PAGE,&crc,4);
    for(i=0;i<sizeof(frame);i++)assert(pg_receive_byte(frame[i]));
    assert(pg_trial_confirmed && !pg_have_reply && pg_timer && pg_uart_state==PG_UART_FAST &&
           !strcmp(reply,"OK") && bus_accesses==0);
    frame[20]^=1;
    for(i=0;i<sizeof(frame);i++)assert(pg_receive_byte(frame[i]));
    assert(pg_uart_state==PG_UART_FAST && bus_accesses==0);
    pg_expired(0,0);
    assert(baud==115200 && !strcmp(reply,"+VCRPG:SLOW") && bus_accesses==0);
    pg_have_reply=0;
    assert(at_vcrpg_handler("VCRPG","=00000001,B,00000000,,00000000")==CMD_INVALID_FORMAT);
    command("00000001,E,01004000,",PG_PROTOCOL_FAIL);
    assert(bus_accesses==0);
    pg_active=1;
    command("00000002,E,0103B000,",PG_PROTOCOL_FAIL);
    assert(bus_accesses==0);
    pg_active=1;
    pg_chip_erased=1;
    pg_written[0]=pg_written[0x4000/PG_PAGE]=1;
    command("00000055,F,00000000,",PG_PROTOCOL_FAIL);
    assert(!pg_active);
    pg_active=1;
    pg_chip_erased=1;
    command("00000003,F,00000000,",PG_VERIFY_FAIL);
    assert(bus_accesses==0);
    command("00000003,F,00000000,",PG_VERIFY_FAIL);
    command("00000003,X,00000000,",PG_PROTOCOL_FAIL);
    command("00000004,X,00000000,",0);
    assert(!pg_active && bus_accesses==0);
    memcpy(body,"00000005,P,01004000,",20);
    memset(body+20,'0',256);
    body[276]=0;
    assert(at_vcrpg_handler("VCRPG",body)==CMD_INVALID_FORMAT);
    assert(bus_accesses==0);
    pg_active=1;
    pg_chip_erased=1;
    pg_crc_verified=1;
    assert(pg_operation('E',PG_BASE,0,0)==PG_PROTOCOL_FAIL);
    assert(pg_operation('P',PG_BASE,0,PG_CHUNK)==PG_PROTOCOL_FAIL);
    assert(pg_operation('P',PG_IMAGE_END,0,PG_CHUNK)==PG_PROTOCOL_FAIL);
    assert(bus_accesses==0);
    pg_active=1;
    pg_chip_erased=1;
    command("00000006,C,01000000,0040000000000000",PG_PROTOCOL_FAIL);
    reset_high_after=4;
    assert(pg_reset_release() && reset_reads==4);
    reset_high_after=0;
    assert(!pg_reset_release());
    assert(pg_reset_hold());
    reset_reads=0;
    reset_high_after=1;
    assert(!pg_reset_hold());
    clock_high=1;
    swd_sequence=1;
    assert(pg_shift_in(3)==1 && swd_reads==3 && !read_while_high && clock_high);

    pg_led5_start();
    assert(pg_led5_active && !pg_led5_high && led5_mode==GPIO_MODE_OUTPUT_PP);
    for(i=0;i<PG_LED5_TOTAL_MS;i++) {
        vcr_flash_led_poll();
        if((i+1)%1000u==500u) assert(pg_led5_high && pg_led5_active);
        if((i+1)%1000u==0) assert(!pg_led5_high && (i+1==PG_LED5_TOTAL_MS || pg_led5_active));
    }
    assert(!pg_led5_active && !pg_led5_high);
    pg_led5_start();
    assert(pg_led5_active);
    pg_uart_state=PG_UART_NORMAL;
    assert(at_vcrpg_handler("VCRPG",">")==CMD_NO_ERR);
    assert(!pg_led5_active && pg_led5_high==0);
    puts("SWD command CRC, bounds, session, verification guards and LED5 breathing passed.");
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="vcr-swd-test-") as directory:
    root = Path(directory)
    files = {"gpio.h": GPIO, "rcc.h": RCC, "task.h": TASK,"co_timer.h": TIMER,
             "rbuf_data.h": "static int trans_uart_baud_update(unsigned rate){baud=rate;return 1;}",
             "factory_flash_algo.inc": ALGO, "test.c": TEST}
    for name, content in files.items():
        (root / name).write_text(content, encoding="ascii")
    program = root / "test.exe"
    subprocess.run(["gcc", "-std=c99", "-Wall", "-Wextra", "-Werror",
                    "-I", str(root), "-I", str(HERE), str(root / "test.c"),
                    "-o", str(program)], check=True)
    subprocess.run([str(program)], check=True)
