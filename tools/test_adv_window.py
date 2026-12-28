"""Host regression for APP connect-only windowed advertising in ble_adv.c."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix="vcr_adv_window_") as tmp:
    p = Path(tmp)
    (p / "gap.h").write_text(r'''#ifndef MOCK_GAP_H
#define MOCK_GAP_H
#include <stdint.h>
#include <stdbool.h>
typedef void *peer_t;
typedef uint8_t bd_addr_t[6];
typedef struct { uint8_t *data; uint16_t len; } adv_data_t;
typedef struct {
    uint8_t adv_hdl;
    uint16_t adv_ev_prop;
    uint32_t prim_adv_intv_min, prim_adv_intv_max;
    uint8_t prim_adv_ch_map, own_addr_type;
    bd_addr_t own_random_addr;
    uint8_t peer_addr_type;
    bd_addr_t peer_addr;
    uint8_t adv_filter_policy, adv_tx_pwr, prim_adv_phy, scnd_adv_max_skip, scnd_adv_phy, adv_sid;
    bool scan_req_notif_en;
    uint8_t adv_data_frag_pref, adv_data_frag_num;
    adv_data_t *adv_data_frag;
    uint8_t scn_data_frag_pref, scn_data_frag_num;
    adv_data_t *scn_data_frag;
} adv_param_t;
typedef struct { uint8_t hdl; uint16_t duration; uint8_t max_events; } adv_en_param_t;
#define ADV_EV_PROP_BITS_LEGACY 0x01u
#define ADV_EV_PROP_BITS_SCANNABLE 0x02u
#define ADV_EV_PROP_BITS_CONNECTABLE 0x04u
#define ADV_CH_MAP_37 1u
#define ADV_CH_MAP_38 2u
#define ADV_CH_MAP_39 4u
#define ADDR_TYPE_PUBLIC 0u
#define ADDR_TYPE_RANDOM 1u
#define ADV_POLICY_PROC_SCAN_CONN_ALL 0u
#define ADV_PHY_1M 1u
#define ADV_FRAG_PREF_CNTL_MAY_FRAG 0u
uint8_t peer_bonded_count(void);
void le_adv_add(const adv_param_t *p, void *cb, void *ctx);
void le_adv_remove(uint8_t hdl, void *cb, void *ctx);
void le_adv_enable(uint8_t nm, const adv_en_param_t *p, void *cb, void *ctx);
void le_adv_disable(uint8_t nm, const uint8_t *hdl, void *cb, void *ctx);
#endif
''', encoding="ascii")
    (p / "gatt.h").write_text("#define UUID_LEN_128 16\n", encoding="ascii")
    (p / "ble_gap.h").write_text(r'''#ifndef MOCK_BLE_GAP_H
#define MOCK_BLE_GAP_H
#include "gap.h"
extern volatile bool g_pairing_active;
bool ble_gap_app_connect_active(void);
peer_t ble_gap_get_peer(void);
#endif
''', encoding="ascii")
    (p / "br_timer.h").write_text(r'''#ifndef MOCK_BR_TIMER_H
#define MOCK_BR_TIMER_H
#include <stdint.h>
#define BR_TIMER_INVALID_HANDLER 0xFFu
typedef void (*timer_callback_t)(uint8_t event, void *arg);
uint32_t sdk_timer_add(uint32_t ms, uint8_t event, timer_callback_t cb, void *arg);
uint32_t sdk_timer_del(uint32_t hdl);
#endif
''', encoding="ascii")
    (p / "co_printf.h").write_text("#define co_printf mock_printf\nint mock_printf(const char *fmt, ...);\n", encoding="ascii")
    (p / "cs_core.h").write_text("uint8_t *SystemGetMacAddr(void);\nvoid cs_schedule(void);\n", encoding="ascii")
    (p / "qflash.h").write_text("#define FlashOperationSuccess 0\nint Qflash_Read(uint32_t addr, uint8_t *buf, uint32_t len);\n", encoding="ascii")
    (p / "flash_layout.h").write_text("#define BLE_BONDING_STORE_ADDR 0x01069000u\n", encoding="ascii")
    (p / "br1601x.h").write_text("void delay_n_10us(unsigned n);\n", encoding="ascii")
    (p / "ble_adv.h").write_text(r'''#ifndef MOCK_BLE_ADV_H
#define MOCK_BLE_ADV_H
int ble_adv_init(void);
int ble_adv_start(void);
int ble_adv_stop(void);
void local_bd_init_from_chip(void);
void ble_adv_start_by_bonding(void);
void ble_adv_start_pairing(void);
void ble_adv_start_reconnect(void);
void ble_adv_start_wakeup(void);
void ble_adv_app_wait_reject(void);
#endif
''', encoding="ascii")

    (p / "test_main.c").write_text(r'''
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "gap.h"
#include "ble_gap.h"
#include "br_timer.h"
#include "ble_adv.h"

uint8_t local_bd[6];
volatile bool g_pairing_active;
static peer_t mock_peer;
static bool mock_app_active;
static uint8_t mock_bonds;
static uint8_t mock_mac[6] = {1,2,3,4,5,6};

bool ble_gap_app_connect_active(void) { return mock_app_active; }
peer_t ble_gap_get_peer(void) { return mock_peer; }
uint8_t peer_bonded_count(void) { return mock_bonds; }
uint8_t *SystemGetMacAddr(void) { return mock_mac; }
void cs_schedule(void) {}
void delay_n_10us(unsigned n) { (void)n; }
int Qflash_Read(uint32_t addr, uint8_t *buf, uint32_t len) { (void)addr; memset(buf, 0, len); return 0; }
int mock_printf(const char *fmt, ...) { (void)fmt; return 0; }

static unsigned en_cnt, dis_cnt, rem_cnt, add_cnt;
void le_adv_add(const adv_param_t *p, void *cb, void *ctx) { (void)p; (void)cb; (void)ctx; ++add_cnt; }
void le_adv_remove(uint8_t hdl, void *cb, void *ctx) { (void)hdl; (void)cb; (void)ctx; ++rem_cnt; }
void le_adv_enable(uint8_t nm, const adv_en_param_t *p, void *cb, void *ctx) { (void)nm; (void)p; (void)cb; (void)ctx; ++en_cnt; }
void le_adv_disable(uint8_t nm, const uint8_t *hdl, void *cb, void *ctx) { (void)nm; (void)hdl; (void)cb; (void)ctx; ++dis_cnt; }

typedef struct { bool used; uint32_t ms; uint8_t ev; timer_callback_t cb; } timer_t;
static timer_t timers[4];
static bool timer_add_fail;
uint32_t sdk_timer_add(uint32_t ms, uint8_t event, timer_callback_t cb, void *arg)
{
    unsigned i;
    (void)arg;
    if (timer_add_fail) return BR_TIMER_INVALID_HANDLER;
    for (i = 0; i < 4; ++i) {
        if (!timers[i].used) {
            timers[i].used = true; timers[i].ms = ms; timers[i].ev = event; timers[i].cb = cb;
            return i;
        }
    }
    return BR_TIMER_INVALID_HANDLER;
}
uint32_t sdk_timer_del(uint32_t hdl)
{
    assert(hdl < 4 && timers[hdl].used);
    timers[hdl].used = false;
    return 0;
}
static unsigned active_timers(void)
{
    unsigned i, n = 0;
    for (i = 0; i < 4; ++i) if (timers[i].used) ++n;
    return n;
}
static unsigned find_timer(uint32_t ms)
{
    unsigned i;
    for (i = 0; i < 4; ++i) if (timers[i].used && timers[i].ms == ms) return i;
    return 99;
}
static void fire_timer(unsigned i)
{
    uint8_t ev;
    timer_callback_t cb;
    assert(i < 4 && timers[i].used);
    ev = timers[i].ev;
    cb = timers[i].cb;
    timers[i].used = false;
    cb(ev, NULL);
}

#include "ble_adv.c"

static bool adv_has(const uint8_t *buf, uint8_t len, const uint8_t *pat, uint8_t pat_len)
{
    uint8_t i;
    if (len < pat_len) return false;
    for (i = 0; i <= (uint8_t)(len - pat_len); ++i)
        if (memcmp(buf + i, pat, pat_len) == 0) return true;
    return false;
}
static const uint8_t k_hid_uuid[] = {0x12, 0x18};
static const uint8_t k_upg_uuid[] = {
    0x31, 0x19, 0x1D, 0x1C, 0x1B, 0x1A, 0x19, 0x18,
    0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x10
};

int main(void)
{
    unsigned t, e, d, r, a, dis0, old;
    uint8_t ev;

    assert(ble_adv_init() == 0);
    assert(add_cnt == 1 && rem_cnt == 0);

    /* No STB bond: APP wait keeps original continuous 20 ms advertising, no window timer. */
    mock_app_active = true; mock_peer = NULL; mock_bonds = 0;
    e = en_cnt; d = dis_cnt; r = rem_cnt; a = add_cnt;
    ble_adv_start_pairing();
    assert(en_cnt == e + 1 && rem_cnt == r + 1 && add_cnt == a + 1 && active_timers() == 0);
    /* APP payload must not advertise HID (iOS would auto-connect as keyboard); scan rsp carries UPG UUID. */
    assert(!adv_has(adv_par_pairing.adv_data_frag->data, adv_par_pairing.adv_data_frag->len, k_hid_uuid, 2));
    assert(adv_par_pairing.scn_data_frag->len == sizeof(scan_rsp_app_adv_dat));
    assert(adv_has(adv_par_pairing.scn_data_frag->data, adv_par_pairing.scn_data_frag->len, k_upg_uuid, 16));
    /* Random static address so iOS old public-address HID record cannot auto-connect. */
    assert(adv_par_pairing.own_addr_type == ADDR_TYPE_RANDOM);
    assert((adv_par_pairing.own_random_addr[5] & 0xC0u) == 0xC0u);
    e = en_cnt; r = rem_cnt;
    ble_adv_start_pairing();
    assert(en_cnt == e && rem_cnt == r && active_timers() == 0);

    /* Stop before APP bonded case. */
    ble_adv_stop();
    assert(active_timers() == 0);

    /* Bonded STB exists: APP wait uses 150 ms on / 1000 ms off window advertising. */
    mock_bonds = 1;
    e = en_cnt; d = dis_cnt; r = rem_cnt; a = add_cnt;
    ble_adv_start_pairing();
    assert(en_cnt == e + 1 && rem_cnt == r + 1 && add_cnt == a + 1);
    t = find_timer(APP_ADV_ON_MS);
    assert(t < 4 && active_timers() == 1);
    ev = timers[t].ev & ADV_MODE_MASK;
    assert(ev == ADV_MODE_APP_ON);

    /* ON timer expires: disable radio, schedule the 1000 ms silent gap. */
    dis0 = dis_cnt;
    fire_timer(t);
    assert(dis_cnt == dis0 + 1 && active_timers() == 1);
    t = find_timer(APP_ADV_OFF_MS);
    assert(t < 4 && (timers[t].ev & ADV_MODE_MASK) == ADV_MODE_APP_OFF);

    /* Disconnect-pending path may call start_pairing during silent gap: must not re-enable early. */
    e = en_cnt; r = rem_cnt; a = add_cnt;
    g_pairing_active = true;
    ble_adv_start_pairing();
    ble_adv_start_by_bonding();
    assert(en_cnt == e && rem_cnt == r && add_cnt == a && active_timers() == 1);

    /* OFF timer expires: re-enable already-loaded pairing advertisement and schedule next ON. */
    ev = timers[t].ev;
    fire_timer(t);
    assert(en_cnt == e + 1 && active_timers() == 1);
    t = find_timer(APP_ADV_ON_MS);
    assert(t < 4 && (timers[t].ev & ADV_MODE_MASK) == ADV_MODE_APP_ON);
    assert(timers[t].ev != ev);

    /* Bonded STB reconnect rejected during ON: cancel ON timer, disable, schedule OFF gap. */
    e = en_cnt; d = dis_cnt; r = rem_cnt;
    ble_adv_app_wait_reject();
    assert(dis_cnt == d + 1 && active_timers() == 1 && rem_cnt == r);
    t = find_timer(APP_ADV_OFF_MS);
    assert(t < 4 && en_cnt == e && (timers[t].ev & ADV_MODE_APP_OFF));
    /* Stale callback from previous ON generation must be ignored. */
    { timer_t stale = timers[t]; old = t; stale.ev ^= 0x10u; stale.cb(stale.ev, NULL); }
    assert(active_timers() == 1 && timers[old].used);

    /* Phone connects: ble_adv_stop cancels window and stale callback cannot restart advertising. */
    ble_adv_stop();
    assert(active_timers() == 0);
    e = en_cnt;
    { timer_t stale = timers[old]; stale.cb(stale.ev, NULL); }
    assert(en_cnt == e);

    /* Exit APP mode: normal pairing and reconnection advertising still work/deduplicate. */
    mock_app_active = false; mock_peer = NULL;
    e = en_cnt; r = rem_cnt; a = add_cnt;
    ble_adv_start_pairing();
    assert(en_cnt == e + 1 && rem_cnt == r + 1 && add_cnt == a + 1 && active_timers() == 0);
    /* Normal pairing restores HID UUID and Appearance+Name scan response. */
    assert(adv_has(adv_par_pairing.adv_data_frag->data, adv_par_pairing.adv_data_frag->len, k_hid_uuid, 2));
    assert(adv_par_pairing.scn_data_frag->len == sizeof(scan_rsp_adv_dat));
    assert(adv_par_pairing.own_addr_type == ADDR_TYPE_PUBLIC);
    ble_adv_start_pairing();
    assert(en_cnt == e + 1 && rem_cnt == r + 1 && active_timers() == 0);
    ble_adv_start_reconnect();
    assert(en_cnt == e + 2 && rem_cnt == r + 2 && add_cnt == a + 2 && active_timers() == 0);
    ble_adv_stop();

    /* Timer allocation failure: stay on continuous discoverable advertising, never strand APP wait. */
    mock_app_active = true; mock_peer = NULL; mock_bonds = 1;
    timer_add_fail = true;
    e = en_cnt; d = dis_cnt;
    ble_adv_start_pairing();
    assert(en_cnt == e + 1 && active_timers() == 0);
    /* Simulate a reject without timer: must still re-enable continuous advertising. */
    ble_adv_app_wait_reject();
    assert(dis_cnt == d + 1 && en_cnt == e + 2 && active_timers() == 0);
    timer_add_fail = false;
    ble_adv_stop();

    puts("APP windowed advertising: bonded STB 150ms/1000ms window, silent-gap no early restart, reject backoff, stale timer rejection, phone stop/exit restore, no-bond continuous fallback and timer-failure continuous fallback PASS");
    return 0;
}
''', encoding="ascii")
    exe = p / "test_adv_window.exe"
    subprocess.run(["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-missing-field-initializers",
                    "-I" + str(p), "-I" + str(ROOT / "bleuart" / "src"),
                    str(p / "test_main.c"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
