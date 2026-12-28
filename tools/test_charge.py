"""Exercise actual PB0/CHRG charge state machine and LED arbiter on host."""
from pathlib import Path
import subprocess, tempfile

r = Path(__file__).resolve().parents[1]
src = (r / "bleuart/src/bat_adc.c").read_text(encoding="utf-8")
hdr = (r / "bleuart/inc/bat_adc.h").read_text(encoding="utf-8")
assert "#define BAT_CHARGE_INDICATOR_ENABLE" in hdr
defs = src[src.index("#define BAT_CHARGE_FULL_MV"):src.index("static uint8_t s_bat_level_display")]
charge = src[src.index("/* BEGIN: charge indicator"):src.index("/* END: charge indicator")]
hard = (r / "bleuart/src/userhard.c").read_text(encoding="utf-8")
led = hard[hard.index("static uint8_t s_led_red_req;"):hard.index("// 初始化 GPIO")]

# Constants come from the firmware source above, not duplicated here.
mock = r'''#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <windows.h>
#define BAT_CHARGE_INDICATOR_ENABLE 1U
#define APP_LED_OVERRIDE_NONE  0U
#define APP_LED_OVERRIDE_RED   1U
#define APP_LED_OVERRIDE_BLUE  2U
typedef enum { BAT_CHARGE_IDLE=0, BAT_CHARGE_CHARGING=1,
               BAT_CHARGE_CHECKING=2, BAT_CHARGE_FULL=3 } bat_charge_state_t;
#define ENABLE 1u
#define RESET 0u
#define GPIO_PIN_0 1u
#define GPIO_PIN_3 8u
#define GPIO_PIN_7 128u
#define GPIO_MODE_INPUT 0u
#define GPIO_PULL_UP 2u
#define RCC_APB2_PERIPH_GPIOB 2u
#define RCC_APB2_PERIPH_AFIO 1u
typedef struct { uint32_t Pin, GPIO_Mode, GPIO_Pull; } GPIO_InitType;
static unsigned gpio_b;
#define GPIOB (&gpio_b)
static unsigned gpio_out, pb0_low, gpio_clocks, gpio_cfgs, cfg_pin, cfg_mode, cfg_pull;
static void RCC_EnableAPB2PeriphClk(unsigned p, unsigned en) { (void)p; assert(en == ENABLE); gpio_clocks++; }
static void GPIO_InitStruct(GPIO_InitType *g) { g->Pin = 0; g->GPIO_Mode = 0; g->GPIO_Pull = 0; }
static void GPIO_InitPeripheral(void *port, GPIO_InitType *g) {
    assert(port == GPIOB); cfg_pin = g->Pin; cfg_mode = g->GPIO_Mode; cfg_pull = g->GPIO_Pull; gpio_cfgs++;
}
static void GPIO_SetBits(void *port, uint32_t pin) { assert(port == GPIOB); gpio_out |= pin; }
static void GPIO_ResetBits(void *port, uint32_t pin) { assert(port == GPIOB); gpio_out &= ~pin; }
static uint8_t GPIO_ReadInputDataBit(void *port, uint32_t pin) {
    assert(port == GPIOB && pin == GPIO_PIN_0); return pb0_low ? 0u : 1u;
}
#define EXTI_LINE0 1u
#define EXTI_Mode_Interrupt 1u
#define EXTI_Trigger_Rising_Falling 3u
#define GPIOB_PORT_SOURCE 1u
#define GPIO_PIN_SOURCE0 0u
#define EXTI0_1_IRQn 6u
typedef struct { uint32_t EXTI_Line; unsigned EXTI_Mode, EXTI_Trigger, EXTI_LineCmd; } EXTI_InitType;
typedef struct { uint8_t NVIC_IRQChannel, NVIC_IRQChannelPriority; unsigned NVIC_IRQChannelCmd; } NVIC_InitType;
static unsigned exti_pending, exti_cfgs, exti_line, exti_mode, exti_trig, exti_cmd;
static unsigned afio_port, afio_pin, afio_calls;
static unsigned nvic_cfgs, nvic_irq, nvic_prio, nvic_cmd;
static void EXTI_InitStruct(EXTI_InitType *e) { e->EXTI_Line = 0; e->EXTI_Mode = 0; e->EXTI_Trigger = 0; e->EXTI_LineCmd = 0; }
static void EXTI_InitPeripheral(EXTI_InitType *e) {
    exti_line = e->EXTI_Line; exti_mode = e->EXTI_Mode; exti_trig = e->EXTI_Trigger; exti_cmd = e->EXTI_LineCmd; exti_cfgs++;
}
static void GPIO_ConfigEXTILine(uint8_t port, uint8_t pin) { afio_port = port; afio_pin = pin; afio_calls++; }
static unsigned EXTI_GetITStatus(uint32_t line) { return (exti_pending & line) ? 1u : 0u; }
static void EXTI_ClrITPendBit(uint32_t line) { exti_pending &= ~line; }
static void NVIC_Init(NVIC_InitType *n) {
    nvic_irq = n->NVIC_IRQChannel; nvic_prio = n->NVIC_IRQChannelPriority; nvic_cmd = n->NVIC_IRQChannelCmd; nvic_cfgs++;
}
static uint32_t now;
static uint32_t app_now_ms(void) { return now; }
static unsigned logs;
static int mock_log(const char *fmt, ...) { (void)fmt; logs++; return 0; }
#define co_printf mock_log
static uint8_t cached_valid, sample_seq, sample_requests;
static uint16_t cached_mv;
static uint8_t bat_get_cached_mv(uint16_t *mv) { if (!cached_valid) return 0u; if (mv) *mv = cached_mv; return 1u; }
static uint8_t bat_get_sample_seq(void) { return sample_seq; }
static void bat_adc_request_sample(void) { sample_requests++; }
'''

main = r'''
static void reset_at(uint32_t t)
{
    now = t; pb0_low = 0; cached_valid = 0; cached_mv = 0; sample_seq = 0; sample_requests = 0;
    gpio_out = 0; gpio_clocks = gpio_cfgs = cfg_pin = cfg_mode = cfg_pull = 0;
    exti_pending = EXTI_LINE0; exti_cfgs = exti_line = exti_mode = exti_trig = exti_cmd = 0;
    afio_port = afio_pin = afio_calls = 0; nvic_cfgs = nvic_irq = nvic_prio = nvic_cmd = 0; logs = 0;
    bat_charge_init();
}
static void poll_after(uint32_t dt) { now += dt; bat_charge_poll(); }
static void publish(uint16_t mv, uint8_t valid)
{
    cached_mv = mv; cached_valid = valid; sample_seq++;
    bat_charge_poll();
}
static unsigned red_on(void) { return (gpio_out & GPIO_PIN_3) != 0u; }
static unsigned blue_on(void) { return (gpio_out & GPIO_PIN_7) != 0u; }
static void assert_off(void) { assert(gpio_out == 0u); }
static void assert_red(void) { assert(red_on() && !blue_on()); }
static void assert_blue(void) { assert(!red_on() && blue_on()); }
static void make_charging(void)
{
    pb0_low = 1; bat_charge_poll(); poll_after(40);
    assert(bat_charge_state() == BAT_CHARGE_CHARGING); assert_red();
}
static void make_checking(void)
{
    make_charging();
    pb0_low = 0; poll_after(0); poll_after(40);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING); assert_off();
}
int main(void)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    /* Init: PB0 input pull-up, EXTI0 both edges from PB0, NVIC priority 2. */
    reset_at(1000);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && !bat_charge_active() && !bat_charge_full_timer_active());
    assert(gpio_cfgs == 1 && cfg_pin == GPIO_PIN_0 && cfg_mode == GPIO_MODE_INPUT && cfg_pull == GPIO_PULL_UP);
    assert(gpio_clocks >= 1 && afio_calls == 1 && afio_port == GPIOB_PORT_SOURCE && afio_pin == GPIO_PIN_SOURCE0);
    assert(exti_cfgs == 1 && exti_line == EXTI_LINE0 && exti_mode == EXTI_Mode_Interrupt);
    assert(exti_trig == EXTI_Trigger_Rising_Falling && exti_cmd == ENABLE);
    assert(nvic_cfgs == 1 && nvic_irq == EXTI0_1_IRQn && nvic_prio == 2 && nvic_cmd == ENABLE);
    assert(exti_pending == 0 && gpio_out == 0 && logs == 0);
    assert(!bat_charge_debounce_pending());
    /* ISR only acknowledges line 0, leaving line 1 untouched. */
    exti_pending = EXTI_LINE0 | 2u; EXTI0_1_IRQHandler(); assert(exti_pending == 2u);
    exti_pending = EXTI_LINE0; EXTI0_1_IRQHandler(); assert(exti_pending == 0u);

    /* Floating PB0 reads high after pull-up: idle, no request, no LED. */
    reset_at(2000);
    { unsigned i; for (i = 0; i < 20; i++) poll_after(20); }
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0 && sample_requests == 0);

    /* A low shorter than 40ms, or interrupted, does not start charging. */
    pb0_low = 1; poll_after(0); assert(bat_charge_debounce_pending());
    poll_after(20); assert(bat_charge_state() == BAT_CHARGE_IDLE);
    pb0_low = 0; poll_after(1); assert(!bat_charge_debounce_pending());
    pb0_low = 1; poll_after(20); poll_after(1); assert(bat_charge_debounce_pending());
    poll_after(18);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0);
    pb0_low = 0; poll_after(0); poll_after(40); poll_after(100);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0 && sample_requests == 0);

    /* Stable low 40ms -> charging, red steady; normal LED writers cannot override. */
    reset_at(3000);
    pb0_low = 1; poll_after(0); assert(bat_charge_debounce_pending());
    poll_after(39);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0 && bat_charge_debounce_pending());
    poll_after(1);
    assert(!bat_charge_debounce_pending());
    assert(bat_charge_state() == BAT_CHARGE_CHARGING && bat_charge_active() && !bat_charge_full_timer_active());
    assert_red();
    app_led_blue_set(1); assert_red();
    app_led_red_set(0); assert_red();
    app_led_red_toggle(); app_led_blue_toggle(); assert_red();
    app_led_red_set(0u); app_led_blue_set(0u); assert_red();
    app_led_override_set(APP_LED_OVERRIDE_BLUE); assert_blue(); /* direct ownership switch */
    app_led_override_set(APP_LED_OVERRIDE_RED); assert_red();

    /* Rise 40ms -> CHECKING: lamps off, one fresh sample requested, stale cache ignored. */
    reset_at(5000);
    make_charging();
    pb0_low = 0; poll_after(0); poll_after(39);
    assert(bat_charge_state() == BAT_CHARGE_CHARGING && red_on());
    poll_after(1);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING && bat_charge_active() && !bat_charge_full_timer_active());
    assert_off(); assert(sample_requests == 1);
    cached_valid = 1; cached_mv = 4200; /* old valid cache, same sequence */
    poll_after(1000); poll_after(1000);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING); assert_off();
    cached_mv = 4149; publish(4149, 1);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && !bat_charge_active() && !bat_charge_full_timer_active());
    assert_off();

    /* Invalid fresh sample cannot prove full; 4149mV is not full; 4150mV is full. */
    reset_at(10000);
    make_checking(); assert(sample_requests == 1);
    publish(0, 0);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING && gpio_out == 0);
    publish(4149, 1);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0);
    make_checking();
    assert(sample_requests == 2 && bat_charge_state() == BAT_CHARGE_CHECKING);
    publish(4150, 1);
    uint32_t full_t = now;
    assert(bat_charge_state() == BAT_CHARGE_FULL && bat_charge_active() && bat_charge_full_timer_active());
    assert_blue();
    poll_after(119999);
    assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    app_led_red_set(1); app_led_blue_set(0); assert_blue(); /* still owned */
    poll_after(1);
    assert(now - full_t == 120000u);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && !bat_charge_active() && !bat_charge_full_timer_active());
    assert_off();
    poll_after(100); assert_off(); /* stale normal requests were cleared, no resurrection */
    app_led_override_clear(); assert_off();

    /* CHRG low during the two-minute display immediately returns to red and cancels the timer. */
    reset_at(20000);
    make_checking(); publish(4200, 1); assert(bat_charge_state() == BAT_CHARGE_FULL);
    poll_after(30000); assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    pb0_low = 1; poll_after(0); poll_after(39);
    assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    poll_after(1);
    assert(bat_charge_state() == BAT_CHARGE_CHARGING && !bat_charge_full_timer_active());
    assert_red();
    poll_after(200000); /* old full timer must not fire or change red */
    assert(bat_charge_state() == BAT_CHARGE_CHARGING && red_on());
    pb0_low = 0; poll_after(0); poll_after(40);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING && gpio_out == 0);
    publish(4160, 1);
    uint32_t re_full_t = now;
    assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    poll_after(119999); assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    poll_after(1); assert(now - re_full_t == 120000u && bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0);

    /* CHRG low while CHECKING also cancels the verification and returns to red. */
    reset_at(30000);
    make_checking();
    pb0_low = 1; poll_after(0); poll_after(39);
    assert(bat_charge_state() == BAT_CHARGE_CHECKING && gpio_out == 0);
    poll_after(1);
    assert(bat_charge_state() == BAT_CHARGE_CHARGING && red_on());

    /* Unsigned timeout comparison is correct across the 32-bit ms wrap. */
    reset_at(0xffffff00u);
    make_checking(); publish(4150, 1);
    uint32_t wrap_full_t = now;
    assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    poll_after(119999); assert(bat_charge_state() == BAT_CHARGE_FULL && blue_on());
    poll_after(1);
    assert(now - wrap_full_t == 120000u && now < wrap_full_t);
    assert(bat_charge_state() == BAT_CHARGE_IDLE && gpio_out == 0);

    /* Actual LED arbiter: normal requests, forced ownership, and clean clear. */
    reset_at(40000);
    app_led_red_set(1); assert_red();
    app_led_red_set(0); app_led_blue_set(1); assert_blue();
    app_led_blue_toggle(); assert_off();
    app_led_blue_set(1); app_led_override_set(APP_LED_OVERRIDE_RED); assert_red();
    app_led_blue_set(0); app_led_red_set(1); assert_red();
    app_led_override_set(APP_LED_OVERRIDE_BLUE); assert_blue();
    app_led_override_clear(); assert_off();
    app_led_blue_set(1); /* req was cleared; this is a new normal request */
    assert_blue();
    app_led_override_set(3u); /* invalid owner falls back to normal requests */
    assert_blue();
    app_led_blue_set(0); assert_off();

    puts("charge: PB0 pull-up/EXTI init, 40ms debounce, red charging lock, fresh-sample full verify 4149/4150, 120s blue timeout, re-charge cancel/restart, wrap and LED arbitration PASS");
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="vcr_charge_") as d:
    p = Path(d)
    c = p / "charge.c"
    exe = p / "charge.exe"
    c.write_text(mock + defs + "\n" + led + "\n" + charge + "\n" + main, encoding="utf-8")
    subprocess.run(["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-misleading-indentation", "-Wno-unused-parameter",
                    str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

    # Macro=0 temporarily disables the whole indicator: no GPIO/EXTI/LED code is
    # even referenced (minimal mock has none), and all status readers stay idle/0.
    disabled_mock = r'''#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <windows.h>
#define BAT_CHARGE_INDICATOR_ENABLE 0U
typedef enum { BAT_CHARGE_IDLE=0, BAT_CHARGE_CHARGING=1,
               BAT_CHARGE_CHECKING=2, BAT_CHARGE_FULL=3 } bat_charge_state_t;
'''
    disabled_main = r'''
int main(void)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    bat_charge_gpio_init();
    bat_charge_init();
    bat_charge_poll();
    bat_charge_poll();
    assert(bat_charge_state() == BAT_CHARGE_IDLE);
    assert(bat_charge_active() == 0U);
    assert(bat_charge_full_timer_active() == 0U);
    assert(bat_charge_debounce_pending() == 0U);
    puts("charge disabled: macro=0 no PB0/EXTI/LED/poll side effects, status idle and active=0 PASS");
    return 0;
}
'''
    dc = p / "charge_disabled.c"
    dexe = p / "charge_disabled.exe"
    dc.write_text(disabled_mock + "\n" + charge + "\n" + disabled_main, encoding="utf-8")
    subprocess.run(["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-misleading-indentation", "-Wno-unused-parameter",
                    str(dc), "-o", str(dexe)], check=True)
    subprocess.run([str(dexe)], check=True)

    # Standby charge wake timer is private to task_ble.c; compile its actual helpers.
    ble = (r / "bleuart/src/task_ble.c").read_text(encoding="utf-8")
    standby = ble[ble.index("static uint32_t s_standby_chg_tid;")
                  :ble.index("/**\n * @brief  BLE ")]
    standby_mock = r'''#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <stdio.h>
#include <windows.h>
#define BR_TIMER_INVALID_HANDLER 0xffu
static uint8_t full, pending, fail_add;
static uint8_t bat_charge_full_timer_active(void) { return full; }
static uint8_t bat_charge_debounce_pending(void) { return pending; }
typedef void (*timer_cb_t)(uint8_t, void *);
static uint32_t added_ms[8], added_tid[8], next_tid = 1;
static uint8_t added_ev[8];
static timer_cb_t added_cb[8];
static unsigned adds, dels;
uint32_t sdk_timer_add(uint32_t ms, uint8_t ev, timer_cb_t cb, void *arg)
{
    (void)arg; added_ms[adds] = ms; added_ev[adds] = ev; added_cb[adds] = cb;
    if (fail_add) { adds++; return BR_TIMER_INVALID_HANDLER; }
    added_tid[adds] = next_tid++; adds++; return added_tid[adds - 1];
}
int sdk_timer_del(uint32_t id) { (void)id; dels++; return 0; }
'''
    standby_main = r'''
int main(void)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    task_ble_standby_chg_sync(); /* nothing active -> no timer */
    assert(adds == 0 && !s_standby_chg_armed && s_standby_chg_period == 0);

    pending = 1; task_ble_standby_chg_sync();
    assert(adds == 1 && added_ms[0] == 50 && s_standby_chg_armed && s_standby_chg_period == 50);
    task_ble_standby_chg_sync(); assert(adds == 1); /* same period keeps existing timer */

    full = 1; pending = 1; task_ble_standby_chg_sync(); assert(adds == 1); /* debounce wins */
    pending = 0; task_ble_standby_chg_sync();
    assert(adds == 2 && dels == 1 && added_ms[1] == 1000 && s_standby_chg_period == 1000);
    task_ble_standby_chg_sync(); assert(adds == 2);

    added_cb[0](added_ev[0], NULL); assert(s_standby_chg_armed); /* stale generation ignored */
    added_cb[1](added_ev[1], NULL); assert(!s_standby_chg_armed); /* own callback fired */
    task_ble_standby_chg_sync();
    assert(adds == 3 && added_ms[2] == 1000 && s_standby_chg_armed);

    full = 0; task_ble_standby_chg_sync();
    assert(!s_standby_chg_armed && s_standby_chg_period == 0 && adds == 3);
    task_ble_standby_chg_sync(); assert(adds == 3);

    pending = 1; full = 1; fail_add = 1; task_ble_standby_chg_sync();
    assert(adds == 4 && added_ms[3] == 50 && !s_standby_chg_armed);
    fail_add = 0; task_ble_standby_chg_sync();
    assert(adds == 5 && added_ms[4] == 50 && s_standby_chg_armed);
    pending = 0; full = 0; task_ble_standby_chg_sync();
    assert(!s_standby_chg_armed && adds == 5);
    puts("charge standby timer: 50ms debounce, 1s full window, generation callback, period switch and add-failure retry PASS");
    return 0;
}
'''
    sc = p / "standby_timer.c"
    sexe = p / "standby_timer.exe"
    sc.write_text(standby_mock + standby + standby_main, encoding="utf-8")
    subprocess.run(["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-misleading-indentation", "-Wno-unused-parameter",
                    str(sc), "-o", str(sexe)], check=True)
    subprocess.run([str(sexe)], check=True)
