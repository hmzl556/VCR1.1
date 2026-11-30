/**
 * @file board_pins.h
 *
 * 本产品板（4G 语音遥控器，BR1601A01 / FS2101 兼容）的引脚归属表 —— 全工程唯一来源。
 *
 * 新增外设引脚时只需改本文件；app_gpio.h、dev_log_lpuart.c 等都从这里取，
 * 不再各自定义，避免出现「同一个引脚被两个模块各配一次」的静默故障。
 *
 * 归属来自量产固件 20IWDG\bleuart：
 *   bsp\common\src\co_printf.c      日志 LPUART1 TX
 *   inc\userhard.h                  LED1/LED2/LTE_EN
 *   src\app_keyscan.c               KEYSCAN 行/列
 *   IR\irc.c  IR\ir_learn.c         红外发射 / 红外学习
 *   src\bat_adc.c                   电池 ADC
 *   cat1\cat1\cat1_usart1.c         CAT1 4G 串口
 *   src\app_audio_pcm.c             语音 PCM ADC
 *
 * | 引脚 | 用途                          | 归属方        |
 * |------|-------------------------------|---------------|
 * | PA0  | KEYSCAN 行                    | 按键          |
 * | PA1  | KEYSCAN 行                    | 按键          |
 * | PA2  | KEYSCAN 行                    | 按键          |
 * | PA3  | KEYSCAN 行                    | 按键          |
 * | PA4  | USART1_TX (CAT1 4G)  AF3      | 4G 模组       |
 * | PA5  | USART1_RX (CAT1 4G)  AF3      | 4G 模组       |
 * | PA6  | KEYSCAN 行                    | 按键          |
 * | PB1  | LPUART1_TX (日志)    AF4      | 调试日志      |
 * | PB2  | LTE_EN (4G 模组使能)          | 4G 模组       |
 * | PB3  | LED1 (电源灯)                 | 指示灯        |
 * | PB4  | IRC_TX (红外载波)    AF2      | 红外发射      |
 * | PB5  | TIM3 输入 (红外学习) AF2      | 红外学习      |
 * | PB6  | ADC 电池检测 (CH5)  analog    | 电池          |
 * | PB7  | LED2 (连接状态灯)             | 指示灯        |
 * | PB8  | KEYSCAN 列                    | 按键          |
 * | PB9  | KEYSCAN 列                    | 按键          |
 * | PB10 | KEYSCAN 列                    | 按键          |
 * | PB11 | ADC 语音 PCM        analog    | 语音          |
 * | PB12 | ADC 语音 PCM        analog    | 语音          |
 * | PB13 | ADC 语音 PCM        analog    | 语音          |
 */

#ifndef __BOARD_PINS_H__
#define __BOARD_PINS_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "device.h"

/* 端口编号：仅用于编译期冲突检查（#if 无法比较 GPIOA/GPIOB 指针） */
#define BOARD_PORT_A_ID     0u
#define BOARD_PORT_B_ID     1u

/*---------------------------------------------------------------------------
 * 本工程当前实际使用的引脚
 *-------------------------------------------------------------------------*/

/* 调试日志：LPUART1 TX，与量产固件 co_printf.c 的 BR1601A01 分支一致。
 * 注意 LPUART1 只配 TX，RX 本产品不使用（PB2 已作为 LTE_EN）。 */
#define BOARD_LOG_PORT_ID   BOARD_PORT_B_ID
#define BOARD_LOG_PORT      GPIOB
#define BOARD_LOG_PIN       GPIO_PIN_1
#define BOARD_LOG_PIN_IDX   1u
#define BOARD_LOG_AF        GPIO_AF4_LPUART1

/* 指示灯：与量产固件 userhard.h 的 SETLED1/SETLED2 一致 */
#define BOARD_LED1_PORT_ID  BOARD_PORT_B_ID
#define BOARD_LED1_PORT     GPIOB
#define BOARD_LED1_PIN      GPIO_PIN_3
#define BOARD_LED1_PIN_IDX  3u

#define BOARD_LED2_PORT_ID  BOARD_PORT_B_ID
#define BOARD_LED2_PORT     GPIOB
#define BOARD_LED2_PIN      GPIO_PIN_7
#define BOARD_LED2_PIN_IDX  7u

/*---------------------------------------------------------------------------
 * 已量产占用、本工程禁止使用的引脚
 *-------------------------------------------------------------------------*/

/* PA0-PA6：KEYSCAN（PA4/PA5 在 KEYSCAN 里不复用，但同属 CAT1 串口） */
#define BOARD_RESERVED_PA(i)  ((i) == 0u || (i) == 1u || (i) == 2u || (i) == 3u \
                            || (i) == 4u || (i) == 5u || (i) == 6u)

/* PB2 = LTE_EN，PB4 = 红外发射，PB5 = 红外学习，PB6 = 电池 ADC，
 * PB8/9/10 = KEYSCAN 列，PB11/12/13 = 语音 PCM。PB1/PB3/PB7 由本工程占用。 */
#define BOARD_RESERVED_PB(i)  ((i) == 2u || (i) == 4u || (i) == 5u || (i) == 6u \
                            || (i) == 8u || (i) == 9u || (i) == 10u  \
                            || (i) == 11u || (i) == 12u || (i) == 13u)

/*---------------------------------------------------------------------------
 * 编译期冲突检查
 *-------------------------------------------------------------------------*/
#if (BOARD_LOG_PORT_ID == BOARD_PORT_A_ID) && BOARD_RESERVED_PA(BOARD_LOG_PIN_IDX)
#error "board_pins: log UART TX 落在已占用引脚上"
#endif
#if (BOARD_LOG_PORT_ID == BOARD_PORT_B_ID) && BOARD_RESERVED_PB(BOARD_LOG_PIN_IDX)
#error "board_pins: log UART TX 落在已占用引脚上"
#endif

#if (BOARD_LED1_PORT_ID == BOARD_PORT_A_ID) && BOARD_RESERVED_PA(BOARD_LED1_PIN_IDX)
#error "board_pins: LED1 落在已占用引脚上"
#endif
#if (BOARD_LED1_PORT_ID == BOARD_PORT_B_ID) && BOARD_RESERVED_PB(BOARD_LED1_PIN_IDX)
#error "board_pins: LED1 落在已占用引脚上"
#endif

#if (BOARD_LED2_PORT_ID == BOARD_PORT_A_ID) && BOARD_RESERVED_PA(BOARD_LED2_PIN_IDX)
#error "board_pins: LED2 落在已占用引脚上"
#endif
#if (BOARD_LED2_PORT_ID == BOARD_PORT_B_ID) && BOARD_RESERVED_PB(BOARD_LED2_PIN_IDX)
#error "board_pins: LED2 落在已占用引脚上"
#endif

#if (BOARD_LOG_PORT_ID == BOARD_LED1_PORT_ID) && (BOARD_LOG_PIN_IDX == BOARD_LED1_PIN_IDX)
#error "board_pins: 日志 TX 与 LED1 抢同一引脚"
#endif
#if (BOARD_LOG_PORT_ID == BOARD_LED2_PORT_ID) && (BOARD_LOG_PIN_IDX == BOARD_LED2_PIN_IDX)
#error "board_pins: 日志 TX 与 LED2 抢同一引脚"
#endif
#if (BOARD_LED1_PORT_ID == BOARD_LED2_PORT_ID) && (BOARD_LED1_PIN_IDX == BOARD_LED2_PIN_IDX)
#error "board_pins: LED1 与 LED2 抢同一引脚"
#endif

#ifdef __cplusplus
}
#endif

#endif /* __BOARD_PINS_H__ */
