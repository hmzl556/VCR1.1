/* VCR1-IR board driver on PB12/PB10. Transmit: PB12/TIM1_CH1N carrier with TIM6
 * envelope, PB10 feedback input. Receive: PB12 low, PB10/TIM1_CH3 raw carrier capture.
 * Replaces the retired bridge-B remote receiver on PB10/USART2. */
#include "gpio.h"
#include "rcc.h"
#include "tim.h"
#include "task.h"
#include "co_timer.h"
#include "rbuf_data.h"

#define IRTX_NEC 0u
#define IRTX_RC6 1u
#define IRTX_MAX_SEG 80u
#define IRTX_NEC_PERIOD 1684u
#define IRTX_RC6_PERIOD 1778u
#define IRTX_SLICE_US 128u
#define IRTX_MAX_LATE_US 100u
#define IRTX_TIMEOUT_MS 200u
#define IRTX_SEG_MARK 0x8000u
#define IRTX_SEG_WIDTH 0x7FFFu

static uint16_t irtx_seg[IRTX_MAX_SEG];
static uint8_t irtx_len, irtx_kind, irtx_a, irtx_c;
static uint16_t irtx_carrier_high;
static volatile uint8_t irtx_index, irtx_active, irtx_done, irtx_abort;
static volatile uint8_t irtx_fb_marks, irtx_fb_low, irtx_fb_spaces, irtx_fb_high;
static volatile uint8_t irtx_mark_low, irtx_space_ok;
static volatile uint16_t irtx_rem;
static uint32_t irtx_start_ms;
static volatile uint8_t ircap_active, ircap_ready, ircap_done;
static void ircap_mark_timeout(void);

static void irtx_append(uint8_t *count, uint16_t width, uint8_t mark)
{
    uint16_t flag = mark ? IRTX_SEG_MARK : 0u;
    if (*count >= IRTX_MAX_SEG) return;
    if (*count && ((irtx_seg[*count - 1u] & IRTX_SEG_MARK) == flag)) {
        irtx_seg[*count - 1u] = (uint16_t)(irtx_seg[*count - 1u] + width);
        return;
    }
    irtx_seg[(*count)++] = (uint16_t)(flag | width);
}

static void irtx_build_nec(uint8_t a, uint8_t c)
{
    uint32_t bits = (uint32_t)a | ((uint32_t)(uint8_t)(~a) << 8) |
                    ((uint32_t)c << 16) | ((uint32_t)(uint8_t)(~c) << 24);
    uint8_t n = 0u, i;
    /* TV power NEC: 9 ms mark, 4.5 ms space, 32 LSB-first bits, final 560 us mark. */
    irtx_append(&n, 9000u, 1u);
    irtx_append(&n, 4500u, 0u);
    for (i = 0u; i < 32u; ++i) {
        irtx_append(&n, 560u, 1u);
        irtx_append(&n, (bits & (1UL << i)) ? 1690u : 560u, 0u);
    }
    irtx_append(&n, 560u, 1u);
    irtx_len = n;
}

static void irtx_build_rc6(uint8_t sys, uint8_t cmd)
{
    uint32_t frame = 0x80100000UL | ((uint32_t)(sys & 0x7Fu) << 8) | cmd;
    uint8_t n = 0u, i;
    bool bit;
    /* Gehua RC6-6A-32: 36 kHz, 444 us half-bit, double-width trailer, body MSB first. */
    irtx_append(&n, 2664u, 1u);
    irtx_append(&n, 888u, 0u);
    for (i = 0u; i < 4u; ++i) {
        bit = ((14u >> (3u - i)) & 1u) != 0u;
        irtx_append(&n, 444u, bit);
        irtx_append(&n, 444u, !bit);
    }
    irtx_append(&n, 888u, 0u);
    irtx_append(&n, 888u, 1u);
    for (i = 0u; i < 32u; ++i) {
        bit = ((frame >> (31u - i)) & 1u) != 0u;
        irtx_append(&n, 444u, bit);
        irtx_append(&n, 444u, !bit);
    }
    irtx_append(&n, 2664u, 0u);
    irtx_len = n;
}

static void irtx_stop_timer(void)
{
    TIM6->DINTEN = 0u;
    NVIC_DisableIRQ(TIM6_IRQn);
    TIM_Enable(TIM6, DISABLE);
    TIM6->STS = 0u;
    NVIC_ClearPendingIRQ(TIM6_IRQn);
    TIM1->CCDAT1 = 0u;
}

static void irtx_sample_feedback(uint16_t seg)
{
    uint8_t high = (GPIOB->PID & GPIO_PIN_10) ? 1u : 0u;
    if (seg & IRTX_SEG_MARK) {
        if (!high) irtx_mark_low = 1u;
    } else {
        if (!high) irtx_space_ok = 0u;
    }
}

static void irtx_finish_segment(uint16_t seg)
{
    if (seg & IRTX_SEG_MARK) {
        if (irtx_fb_marks < 255u) ++irtx_fb_marks;
        if (irtx_mark_low && irtx_fb_low < 255u) ++irtx_fb_low;
    } else {
        if (irtx_fb_spaces < 255u) ++irtx_fb_spaces;
        if (irtx_space_ok && irtx_fb_high < 255u) ++irtx_fb_high;
    }
}

void TIM6_IRQHandler(void)
{
    uint16_t flags = TIM6->STS, seg;
    if (!(flags & TIM_FLAG_UPDATE)) return;
    TIM6->STS = (uint16_t)~TIM_FLAG_UPDATE;
    if (!irtx_active) {
        if (ircap_active) ircap_mark_timeout();
        else TIM6->DINTEN = 0u;
        return;
    }
    if (TIM6->CNT > IRTX_MAX_LATE_US) {
        irtx_abort = 1u;
        irtx_stop_timer();
        irtx_active = 0u;
        irtx_done = 1u;
        return;
    }
    seg = irtx_seg[irtx_index];
    /* Sample each 128 us slice so a mark is accepted if PB10 is ever low while
     * the LED carrier is active; one boundary sample would depend on carrier phase. */
    irtx_sample_feedback(seg);
    if (irtx_rem > IRTX_SLICE_US) {
        irtx_rem = (uint16_t)(irtx_rem - IRTX_SLICE_US);
        TIM6->AR = (uint16_t)((irtx_rem > IRTX_SLICE_US ? IRTX_SLICE_US : irtx_rem) - 1u);
        return;
    }
    irtx_finish_segment(seg);
    ++irtx_index;
    if (irtx_index >= irtx_len) {
        irtx_stop_timer();
        irtx_active = 0u;
        irtx_done = 1u;
        return;
    }
    seg = irtx_seg[irtx_index];
    irtx_mark_low = 0u;
    irtx_space_ok = 1u;
    irtx_rem = (uint16_t)(seg & IRTX_SEG_WIDTH);
    TIM1->CCDAT1 = (seg & IRTX_SEG_MARK) ? irtx_carrier_high : 0u;
    TIM6->AR = (uint16_t)((irtx_rem > IRTX_SLICE_US ? IRTX_SLICE_US : irtx_rem) - 1u);
}

int vcr_irtx_start(uint8_t kind, uint8_t a, uint8_t c)
{
    uint16_t period;
    TIM_TimeBaseInitType tb;
    if (irtx_active || ircap_active) return 0;
    if (kind == IRTX_NEC) {
        irtx_build_nec(a, c);
        period = IRTX_NEC_PERIOD;
    } else if (kind == IRTX_RC6) {
        irtx_build_rc6(a, c);
        period = IRTX_RC6_PERIOD;
    } else return 0;
    if (!irtx_len || irtx_len > IRTX_MAX_SEG) return 0;
    irtx_kind = kind;
    irtx_a = a;
    irtx_c = c;
    irtx_carrier_high = (uint16_t)((period + 1u) / 3u);
    irtx_index = 0u;
    irtx_abort = 0u;
    irtx_done = 0u;
    irtx_fb_marks = irtx_fb_low = irtx_fb_spaces = irtx_fb_high = 0u;
    irtx_mark_low = 0u;
    irtx_space_ok = 1u;
    irtx_rem = (uint16_t)(irtx_seg[0] & IRTX_SEG_WIDTH);

    NVIC_DisableIRQ(TIM6_IRQn);
    TIM6->DINTEN = 0u;
    TIM_Enable(TIM6, DISABLE);
    TIM6->STS = 0u;

    /* Capture mode reprograms TIM1 to 1 MHz; restore 64 MHz carrier timing here. */
    TIM_Enable(TIM1, DISABLE);
    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = 0u;
    tb.Period = (uint16_t)(period - 1u);
    tb.CntMode = TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM1, &tb);
    /* Only OC1N is enabled: with CC1NP=0, OC1N follows OC1REF (CCR1=0 leaves PB12 low). */
    TIM1->CCDAT1 = irtx_carrier_high;
    TIM_SetCnt(TIM1, 0u);
    TIM1->STS = 0u;
    TIM_Enable(TIM1, ENABLE);

    TIM6->AR = (uint16_t)((irtx_rem > IRTX_SLICE_US ? IRTX_SLICE_US : irtx_rem) - 1u);
    TIM_SetCnt(TIM6, 0u);
    TIM6->STS = 0u;
    irtx_start_ms = co_timer_get_current_ms();
    irtx_active = 1u;
    NVIC_ClearPendingIRQ(TIM6_IRQn);
    TIM6->DINTEN = TIM_INT_UPDATE;
    NVIC_EnableIRQ(TIM6_IRQn);
    TIM_Enable(TIM6, ENABLE);
    return 1;
}

void vcr_irtx_init(void)
{
    GPIO_InitType g;
    TIM_TimeBaseInitType tb;
    OCInitType oc;
    RCC_EnableAPB2PeriphClk(RCC_APB2_PERIPH_TIM1 | RCC_APB2_PERIPH_GPIOB | RCC_APB2_PERIPH_AFIO, ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_TIM6, ENABLE);
    RCC_ConfigTim1Clk(RCC_TIM1CLK_SRC_SYSCLK);

    /* PB10 is the open-collector LED-current feedback; the board has a 10 k pull-up. */
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_10;
    g.GPIO_Mode = GPIO_MODE_INPUT;
    g.GPIO_Pull = GPIO_PULL_UP;
    GPIO_InitPeripheral(GPIOB, &g);

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_12;
    g.GPIO_Mode = GPIO_MODE_AF_PP;
    g.GPIO_Alternate = GPIO_AF1_TIM1;
    g.GPIO_Pull = GPIO_NO_PULL;
    GPIO_InitPeripheral(GPIOB, &g);

    NVIC_DisableIRQ(TIM6_IRQn);
    TIM_Enable(TIM1, DISABLE);
    TIM_Enable(TIM6, DISABLE);
    TIM1->DINTEN = 0u;
    TIM6->DINTEN = 0u;
    TIM1->CCEN = 0u;
    TIM1->CCMOD1 = 0u;

    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = 0u;
    tb.Period = IRTX_RC6_PERIOD - 1u;
    tb.CntMode = TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM1, &tb);
    TIM_InitOcStruct(&oc);
    oc.OcMode = TIM_OCMODE_PWM1;
    oc.OutputState = TIM_OUTPUT_STATE_DISABLE;
    oc.OutputNState = TIM_OUTPUT_NSTATE_ENABLE;
    oc.Pulse = 0u;
    oc.OcPolarity = TIM_OC_POLARITY_HIGH;
    oc.OcNPolarity = TIM_OCN_POLARITY_HIGH;
    oc.OcIdleState = TIM_OC_IDLE_STATE_RESET;
    oc.OcNIdleState = TIM_OCN_IDLE_STATE_RESET;
    TIM_InitOc1(TIM1, &oc);
    TIM_EnableOc1Preload(TIM1, TIM_OC_PRE_LOAD_DISABLE);
    TIM_EnableCtrlPwmOutputs(TIM1, ENABLE);
    TIM1->STS = 0u;
    TIM_SetCnt(TIM1, 0u);
    TIM_Enable(TIM1, ENABLE);

    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = 63u;
    tb.Period = 65535u;
    tb.CntMode = TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM6, &tb);
    TIM_ConfigArPreload(TIM6, DISABLE);
    TIM6->STS = 0u;
    TIM_SetCnt(TIM6, 0u);
    NVIC_SetPriority(TIM6_IRQn, 2u);
    NVIC_ClearPendingIRQ(TIM6_IRQn);
}

void vcr_irtx_poll(void)
{
    const char *status;
    if (!irtx_done) {
        if (irtx_active && (uint32_t)(co_timer_get_current_ms() - irtx_start_ms) > IRTX_TIMEOUT_MS) {
            TIM6->DINTEN = 0u;
            NVIC_DisableIRQ(TIM6_IRQn);
            irtx_stop_timer();
            irtx_abort = 1u;
            irtx_active = 0u;
            irtx_done = 1u;
        } else return;
    }
    irtx_done = 0u;
    if (irtx_abort) status = "ABORT";
    else if (irtx_fb_marks && irtx_fb_low == irtx_fb_marks &&
             irtx_fb_spaces && irtx_fb_high == irtx_fb_spaces) status = "PASS";
    else status = "FAIL";
    USER_UART_EVENT_IND("+VCRTX:%s,%02X,%02X,%s,%u/%u,%u/%u",
                        irtx_kind == IRTX_NEC ? "NEC" : "RC6", irtx_a, irtx_c, status,
                        (unsigned)irtx_fb_low, (unsigned)irtx_fb_marks,
                        (unsigned)irtx_fb_high, (unsigned)irtx_fb_spaces);
}

/* Receive mode uses the same VCR1-IR circuit as the remote: PB12 stays low
 * (Q1 off) and the raw active-low carrier from PB10/TIM1_CH3 is captured.
 * Falling edges are timestamped at 1 MHz; TIM6 closes a mark after 300 us
 * without another captured carrier edge. The margin covers short feedback or
 * interrupt gaps inside a long mark while staying well below the shortest
 * RC6 space (444 us). Decoding mirrors the remote learning path. */
#define IRCAP_MAX 160u
#define IRCAP_MAX_US 65535u
#define IRCAP_GAP_US 20000u
#define IRCAP_MARK_US 300u
#define IRCAP_TIMEOUT_MS 300u
#define IRCAP_KIND_RAW 0u
#define IRCAP_KIND_RC6 1u
#define IRCAP_KIND_NEC 2u

typedef struct {
    uint16_t count, period_ticks;
    uint32_t kind, frame;
    uint16_t widths[IRCAP_MAX];
} ircap_raw_t;

static ircap_raw_t ircap_wave;
static uint16_t ircap_periods[65];
static volatile uint16_t ircap_last_fall, ircap_mark_start, ircap_mark_end;
static volatile uint8_t ircap_mark, ircap_seen_fall, ircap_fault;
static uint32_t ircap_start_ms;
static uint8_t ircap_reason;
static uint16_t ircap_peak, ircap_acc, ircap_total, ircap_pt, ircap_bad_width;
static volatile uint16_t ircap_dbg_first, ircap_dbg_last, ircap_dbg_cnt;
static volatile uint8_t ircap_dbg_edges, ircap_dbg_c4;

static void ircap_push(uint32_t width)
{
    if (width < 80u || width > IRCAP_MAX_US || ircap_wave.count >= IRCAP_MAX) {
        ircap_bad_width = (uint16_t)width;
        ircap_fault = 1u;
        return;
    }
    ircap_wave.widths[ircap_wave.count++] = (uint16_t)width;
}

void TIM1_CC_IRQHandler(void)
{
    uint16_t flags = TIM1->STS, t = TIM1->CCDAT3, d;
    TIM1->STS = (uint16_t)~flags;
    if (!ircap_active || ircap_fault) return;
    if (flags & TIM_FLAG_CC3) {
        if (!ircap_ready) return;
        if (!ircap_dbg_edges) ircap_dbg_first = t;
        if (ircap_dbg_edges < 255u) ++ircap_dbg_edges;
        ircap_dbg_last = t;
        TIM6->CNT = 0u;
        if (ircap_seen_fall) {
            d = (uint16_t)(t - ircap_last_fall);
            if (d >= 10u && d <= 64u && ircap_periods[d] < 65535u) ++ircap_periods[d];
        }
        if (ircap_mark && (uint16_t)(t - ircap_last_fall) > IRCAP_MARK_US) {
            ircap_mark_end = (uint16_t)(ircap_last_fall + 8u);
            ircap_push((uint16_t)(ircap_mark_end - ircap_mark_start));
            ircap_mark = 0u;
        }
        if (!ircap_mark) {
            if (ircap_wave.count) ircap_push((uint16_t)(t - ircap_mark_end));
            ircap_mark_start = t;
            ircap_mark = 1u;
        }
        ircap_last_fall = t;
        ircap_seen_fall = 1u;
    }
}

/* TIM6 expires after IRCAP_MARK_US without a captured carrier falling edge. */
static void ircap_mark_timeout(void)
{
    if (!ircap_active || ircap_fault || !ircap_mark) return;
    /* Ignore a stale TIM6 update if a fresh carrier edge already reloaded it. */
    if ((uint16_t)(TIM1->CNT - ircap_last_fall) < IRCAP_MARK_US - 4u) return;
    ircap_dbg_cnt = TIM1->CNT;
    if (ircap_dbg_c4 < 255u) ++ircap_dbg_c4;
    ircap_mark_end = (uint16_t)(ircap_last_fall + 8u);
    ircap_push((uint16_t)(ircap_mark_end - ircap_mark_start));
    ircap_mark = 0u;
}

static int ircap_near(uint32_t x, uint32_t wanted, uint32_t tolerance)
{
    return x + tolerance >= wanted && x <= wanted + tolerance;
}

static int ircap_rc6_decode(uint32_t *frame)
{
    uint8_t half[76], i, j, n = 0u, units;
    uint32_t f = 0u;
    static const uint8_t prefix[12] = {1,0,1,0,1,0,0,1,0,0,1,1};
    if (ircap_wave.count < 5u || !ircap_near(ircap_wave.widths[0], 2664u, 400u) ||
        !ircap_near(ircap_wave.widths[1], 888u, 220u)) return 0;
    for (i = 2u; i < ircap_wave.count; ++i) {
        uint16_t w = ircap_wave.widths[i];
        int error;
        units = (uint8_t)((w + 222u) / 444u);
        error = (int)w - (int)units * 444;
        if (!units || units > 3u || error < -180 || error > 180 || n + units > 76u) return 0;
        for (j = 0u; j < units; ++j) half[n++] = (uint8_t)(!(i & 1u));
    }
    if (n == 75u) half[n++] = 0u;
    if (n != 76u) return 0;
    for (i = 0u; i < 12u; ++i) if (half[i] != prefix[i]) return 0;
    for (i = 12u; i < 76u; i += 2u) {
        if (half[i] == half[i + 1u]) return 0;
        f = (f << 1) | half[i];
    }
    *frame = f;
    return (f >> 16) == 0x8010u;
}

static int ircap_nec_decode(void)
{
    unsigned i;
    uint32_t bits = 0u;
    if (ircap_wave.count != 67u || !ircap_near(ircap_wave.widths[0], 9000u, 1800u) ||
        !ircap_near(ircap_wave.widths[1], 4500u, 900u)) return 0;
    for (i = 0u; i < 32u; ++i) {
        if (!ircap_near(ircap_wave.widths[2u + 2u * i], 562u, 220u)) return 0;
        if (ircap_near(ircap_wave.widths[3u + 2u * i], 1687u, 400u)) bits |= 1UL << i;
        else if (!ircap_near(ircap_wave.widths[3u + 2u * i], 562u, 220u)) return 0;
    }
    if (!ircap_near(ircap_wave.widths[66], 562u, 220u)) return 0;
    if ((((bits >> 16) ^ (bits >> 24)) & 0xFFu) != 0xFFu) return 0;
    ircap_wave.frame = bits;
    return 1;
}

static int ircap_complete(void)
{
    unsigned i, peak = 10u, accepted = 0u, total = 0u;
    uint32_t sum = 0u;
    ircap_reason = 0u;
    for (i = 10u; i <= 64u; ++i) {
        total += ircap_periods[i];
        if (ircap_periods[i] > ircap_periods[peak]) peak = i;
    }
    for (i = (peak > 3u) ? (peak - 3u) : 10u; i <= peak + 3u && i <= 64u; ++i) {
        accepted += ircap_periods[i];
        sum += (uint32_t)i * ircap_periods[i];
    }
    ircap_peak = (uint16_t)peak;
    ircap_acc = (uint16_t)accepted;
    ircap_total = (uint16_t)total;
    ircap_pt = 0u;
    if (accepted < 32u) { ircap_reason = 1u; return 0; }
    if (accepted * 100u < total * 80u) { ircap_reason = 2u; return 0; }
    ircap_wave.period_ticks = (uint16_t)((sum * 64u + accepted / 2u) / accepted);
    ircap_pt = ircap_wave.period_ticks;
    if (ircap_wave.period_ticks < 1067u || ircap_wave.period_ticks > 3200u) { ircap_reason = 3u; return 0; }
    ircap_wave.kind = IRCAP_KIND_RAW;
    if (ircap_rc6_decode(&ircap_wave.frame)) {
        ircap_wave.kind = IRCAP_KIND_RC6;
        ircap_wave.frame &= ~0x8000UL;
    } else if (ircap_nec_decode()) {
        ircap_wave.kind = IRCAP_KIND_NEC;
    } else { ircap_reason = 4u; return 0; }
    return 1;
}

static void ircap_stop_hw(void)
{
    GPIO_InitType g;
    NVIC_DisableIRQ(TIM1_CC_IRQn);
    TIM1->DINTEN = 0u;
    TIM1->CCEN &= ~(uint32_t)(TIM_CCEN_CC3EN | TIM_CCEN_CC4EN);
    TIM1->CCMOD2 = 0u;
    TIM_Enable(TIM1, DISABLE);
    NVIC_ClearPendingIRQ(TIM1_CC_IRQn);
    TIM6->DINTEN = 0u;
    TIM_Enable(TIM6, DISABLE);
    TIM6->STS = 0u;
    NVIC_ClearPendingIRQ(TIM6_IRQn);
    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_10;
    g.GPIO_Mode = GPIO_MODE_INPUT;
    g.GPIO_Pull = GPIO_PULL_UP;
    GPIO_InitPeripheral(GPIOB, &g);
}

int vcr_ircap_arm(void)
{
    GPIO_InitType g;
    TIM_TimeBaseInitType tb;
    TIM_ICInitType ic;
    if (ircap_active || irtx_active) return 0;
    ircap_active = 0u;
    ircap_stop_hw();

    GPIO_InitStruct(&g);
    g.Pin = GPIO_PIN_10;
    g.GPIO_Mode = GPIO_MODE_AF_PP;
    g.GPIO_Alternate = GPIO_AF1_TIM1;
    g.GPIO_Pull = GPIO_PULL_UP;
    GPIO_InitPeripheral(GPIOB, &g);

    /* Output CH1N stays enabled with CCR1=0, keeping PB12 low to hold Q1 off. */
    TIM1->CCDAT1 = 0u;
    TIM_InitTimBaseStruct(&tb);
    tb.Prescaler = 63u;
    tb.Period = 65535u;
    tb.CntMode = TIM_CNT_MODE_UP;
    TIM_InitTimeBase(TIM1, &tb);
    /* Apply /64 again explicitly: capture timestamps and TIM6 watchdog must count 1 us. */
    TIM_ConfigPrescaler(TIM1, 63u, TIM_PSC_RELOAD_MODE_IMMEDIATE);
    TIM_InitIcStruct(&ic);
    ic.Channel = TIM_CH_3;
    ic.IcPolarity = TIM_IC_POLARITY_FALLING;
    ic.IcSelection = TIM_IC_SELECTION_DIRECTTI;
    ic.IcPrescaler = TIM_IC_PSC_DIV1;
    ic.IcFilter = 0u;
    TIM_ICInit(TIM1, &ic);
    TIM1->DINTEN = 0u;
    TIM_SetCnt(TIM1, 0u);
    TIM1->STS = 0u;
    NVIC_ClearPendingIRQ(TIM1_CC_IRQn);

    /* TIM6 is the mark-end watchdog for capture; TX mode reuses it for envelope. */
    TIM6->DINTEN = 0u;
    TIM_Enable(TIM6, DISABLE);
    TIM6->AR = IRCAP_MARK_US - 1u;
    TIM_SetCnt(TIM6, 0u);
    TIM6->STS = 0u;
    NVIC_ClearPendingIRQ(TIM6_IRQn);

    ircap_wave.count = 0u;
    ircap_wave.period_ticks = 0u;
    ircap_wave.kind = IRCAP_KIND_RAW;
    ircap_wave.frame = 0u;
    {
        unsigned i;
        for (i = 10u; i <= 64u; ++i) ircap_periods[i] = 0u;
    }
    ircap_last_fall = 0u;
    ircap_mark_start = 0u;
    ircap_mark_end = 0u;
    ircap_mark = 0u;
    ircap_seen_fall = 0u;
    ircap_fault = 0u;
    ircap_bad_width = 0u;
    ircap_dbg_first = ircap_dbg_last = ircap_dbg_cnt = 0u;
    ircap_dbg_edges = ircap_dbg_c4 = 0u;
    ircap_ready = 0u;
    ircap_done = 0u;
    ircap_start_ms = co_timer_get_current_ms();
    ircap_active = 1u;
    NVIC_SetPriority(TIM1_CC_IRQn, 2u);
    NVIC_SetPriority(TIM6_IRQn, 2u);
    NVIC_EnableIRQ(TIM1_CC_IRQn);
    NVIC_EnableIRQ(TIM6_IRQn);
    TIM1->DINTEN = TIM_INT_CC3;
    TIM6->DINTEN = TIM_INT_UPDATE;
    TIM_Enable(TIM1, ENABLE);
    TIM_Enable(TIM6, ENABLE);
    return 1;
}

void vcr_ircap_poll(void)
{
    uint16_t now;
    uint8_t done, timeout;
    if (!ircap_active) return;
    if (!ircap_ready) {
        /* Idle line is high; the host waits for READY before triggering DUT TX. */
        NVIC_DisableIRQ(TIM1_CC_IRQn);
        if (GPIOB->PID & GPIO_PIN_10) ircap_ready = 1u;
        NVIC_EnableIRQ(TIM1_CC_IRQn);
        if (ircap_ready) USER_UART_EVENT_IND("+VCRCAP:READY");
        return;
    }
    NVIC_DisableIRQ(TIM1_CC_IRQn);
    now = TIM1->CNT;
    done = (ircap_fault || (ircap_seen_fall && !ircap_mark && ircap_wave.count &&
            (uint16_t)(now - ircap_last_fall) >= IRCAP_GAP_US));
    timeout = (uint32_t)(co_timer_get_current_ms() - ircap_start_ms) >= IRCAP_TIMEOUT_MS;
    if (done || timeout) {
        ircap_active = 0u;
        ircap_done = 1u;
        TIM1->DINTEN &= (uint16_t)~(TIM_INT_CC3 | TIM_INT_CC4);
    }
    NVIC_EnableIRQ(TIM1_CC_IRQn);
    if (!ircap_done) return;
    ircap_done = 0u;
    if (timeout && !done) {
        ircap_stop_hw();
        USER_UART_EVENT_IND("+VCRCAP:TIMEOUT");
        return;
    }
    if (ircap_fault) {
        unsigned n = ircap_wave.count, w = ircap_bad_width;
        unsigned e = ircap_dbg_edges, t0 = ircap_dbg_first, tl = ircap_dbg_last;
        unsigned cn = ircap_dbg_cnt, c4 = ircap_dbg_c4;
        unsigned psc = TIM1->PSC, ar = TIM1->AR;
        ircap_stop_hw();
        USER_UART_EVENT_IND("+VCRCAP:DBG,e=%u,t0=%u,tl=%u,cn=%u,c4=%u", e, t0, tl, cn, c4);
        USER_UART_EVENT_IND("+VCRCAP:INVALID,OVF,n=%u,w=%u,psc=%u,ar=%u", n, w, psc, ar);
        return;
    }
    if (!ircap_complete()) {
        const char *why = "FRAME";
        if (ircap_reason == 1u) why = "CARRIER_FEW";
        else if (ircap_reason == 2u) why = "CARRIER_SPREAD";
        else if (ircap_reason == 3u) why = "CARRIER_RANGE";
        ircap_stop_hw();
        if (ircap_wave.count) {
            unsigned lim = ircap_wave.count < 10u ? ircap_wave.count : 10u;
            /* Raw widths precede the summary so the host can retain them for diagnosis. */
            USER_UART_EVENT_IND("+VCRCAP:W,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
                                (unsigned)(lim > 0u ? ircap_wave.widths[0] : 0u),
                                (unsigned)(lim > 1u ? ircap_wave.widths[1] : 0u),
                                (unsigned)(lim > 2u ? ircap_wave.widths[2] : 0u),
                                (unsigned)(lim > 3u ? ircap_wave.widths[3] : 0u),
                                (unsigned)(lim > 4u ? ircap_wave.widths[4] : 0u),
                                (unsigned)(lim > 5u ? ircap_wave.widths[5] : 0u),
                                (unsigned)(lim > 6u ? ircap_wave.widths[6] : 0u),
                                (unsigned)(lim > 7u ? ircap_wave.widths[7] : 0u),
                                (unsigned)(lim > 8u ? ircap_wave.widths[8] : 0u),
                                (unsigned)(lim > 9u ? ircap_wave.widths[9] : 0u));
        }
        USER_UART_EVENT_IND("+VCRCAP:INVALID,%s,n=%u,p=%u,pk=%u,a=%u,t=%u",
                            why, (unsigned)ircap_wave.count, (unsigned)ircap_pt,
                            (unsigned)ircap_peak, (unsigned)ircap_acc, (unsigned)ircap_total);
        return;
    }
    {
        uint32_t frame = ircap_wave.frame;
        unsigned hz = (64000000u + ircap_wave.period_ticks / 2u) / ircap_wave.period_ticks;
        if (ircap_wave.kind == IRCAP_KIND_RC6) {
            USER_UART_EVENT_IND("+VCRCAP:RC6,%02X,%02X,%u",
                                (unsigned)((frame >> 8) & 0x7Fu), (unsigned)(frame & 0xFFu), hz);
        } else if (ircap_wave.kind == IRCAP_KIND_NEC) {
            USER_UART_EVENT_IND("+VCRCAP:NEC,%02X,%02X,%u",
                                (unsigned)(frame & 0xFFu), (unsigned)((frame >> 16) & 0xFFu), hz);
        }
    }
    ircap_stop_hw();
}
