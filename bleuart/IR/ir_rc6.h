/** @file ir_rc6.h @brief Nonblocking Gehua RC6 transmission on PB4, 36kHz. */
#ifndef IR_RC6_H
#define IR_RC6_H
#include <stdint.h>
#include <stdbool.h>
#include "ir_raw.h"

/* Call after irc_init(). TIM3_CH1 owns carrier during TX; TIM6 owns envelope.
 * Learning reconfigures TIM3 on its next start. Raw replay allocates a bounded buffer in task context; no busy waits. */
bool ir_rc6_send(uint32_t frame);
/** @param duty_percent 载波占空比百分比（50/33/25/20）；0 或越界按 1/3 兜底 */
bool ir_rc6_send_wave(const ir_raw_t *wave, bool repeat, uint8_t duty_percent);
/* 调用方把堆上的 waveform 所有权交给发送层：成功时返回 true 且不要再 free，
 * 发送结束由 ir_rc6_is_busy() 释放；失败时返回 false，所有权仍在调用方。 */
bool ir_rc6_send_wave_owned(ir_raw_t *wave, bool repeat, uint8_t duty_percent);
bool ir_rc6_is_busy(void);
void ir_rc6_stop(void);
uint32_t ir_rc6_error_count(void);
#endif
