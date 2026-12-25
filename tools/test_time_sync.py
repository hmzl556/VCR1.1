"""Compile the real cat1_time_sync.c against a controllable 32-bit ms clock.

app_now_ms() is the unified 32-bit millisecond clock (gmem.c extends the BLE
28-bit half-slot clock which wraps every 0x05000000 ms ~23h18m). This test
covers the wall-clock anchor paths and the 2^32 ms rollover; the raw 23.3h
rollover itself is covered by tools/test_timebase.py.
"""
from pathlib import Path
import subprocess, tempfile

r = Path(__file__).resolve().parents[1]
src = r / "bleuart/cat1/cat1/cat1_time_sync.c"
inc = r / "bleuart/cat1/cat1"

mock_gmem = r"""#ifndef MOCK_GMEM_H
#define MOCK_GMEM_H
#include <stdint.h>
uint32_t app_now_ms(void);
#endif
"""
mock_printf = r"""#ifndef MOCK_CO_PRINTF_H
#define MOCK_CO_PRINTF_H
#define co_printf(...) ((void)0)
#endif
"""

harness = r"""#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cat1_time_sync.h"

static uint32_t now_ms;
uint32_t app_now_ms(void) { return now_ms; }

static void expect(const uint8_t got[6], const uint8_t want[6])
{
    assert(memcmp(got, want, 6u) == 0);
}

int main(void)
{
    uint8_t t[6];
    const uint8_t cclk_utc[6]   = { 0x26, 0x12, 0x24, 0x08, 0x06, 0x46 }; /* 2026-12-24 08:06:46 */
    const uint8_t cclk_local[6] = { 0x26, 0x12, 0x24, 0x16, 0x06, 0x46 }; /* +8h -> 16:06:46 */
    const uint8_t after12s[6]   = { 0x26, 0x12, 0x24, 0x16, 0x06, 0x58 };
    const uint8_t after13s[6]   = { 0x26, 0x12, 0x24, 0x16, 0x06, 0x59 };
    const uint8_t fb_local[6]   = { 0x26, 0x12, 0x24, 0x16, 0x06, 0x46 };
    const uint8_t fb_after2s[6] = { 0x26, 0x12, 0x24, 0x16, 0x06, 0x48 };

    /* No anchor -> callers fall back to the fixed 2000-01-01 placeholder. */
    cat1_time_sync_reset();
    assert(cat1_time_get_bcd6(t) == -1);
    assert(cat1_time_get_bcd6_offset(t, 8) == -1);

    /* Normal CCLK anchor and +8h report offset. */
    now_ms = 12345u;
    assert(cat1_time_sync_from_cclk_rsp("+CCLK: \"2026/12/24,08:06:46+00\"\r\n") == 0);
    assert(cat1_time_get_bcd6(t) == 0);
    expect(t, cclk_utc);
    assert(cat1_time_get_bcd6_offset(t, 8) == 0);
    expect(t, cclk_local);

    /* Anchor just before the 32-bit ms wrap, read just after it. */
    now_ms = 0xFFFFF000u;
    assert(cat1_time_sync_from_cclk_rsp("+CCLK: \"2026/12/24,08:06:46+00\"\r\n") == 0);
    now_ms = 0x2000u; /* true elapsed = 0x1000 + 0x2000 = 12288 ms */
    assert(cat1_time_get_bcd6_offset(t, 8) == 0);
    expect(t, after12s);
    assert(t[0] == 0x26u);

    /* Anchor advance keeps sub-second remainder: +0.6s stays, +1.2s carries. */
    now_ms += 600u;
    assert(cat1_time_get_bcd6_offset(t, 8) == 0);
    expect(t, after12s);
    now_ms += 600u;
    assert(cat1_time_get_bcd6_offset(t, 8) == 0);
    expect(t, after13s);

    /* Tag11 fallback anchor uses the same elapsed clock. */
    cat1_time_sync_reset();
    now_ms = 1000u;
    assert(cat1_time_sync_from_bcd6_fallback(fb_local, 8) == 0);
    now_ms = 3000u;
    assert(cat1_time_get_bcd6_offset(t, 8) == 0);
    expect(t, fb_after2s);
    /* A CCLK anchor is never overwritten by the Tag11 fallback. */
    assert(cat1_time_sync_from_cclk_rsp("+CCLK: \"2026/12/24,08:06:46+00\"\r\n") == 0);
    assert(cat1_time_sync_from_bcd6_fallback(fb_local, 8) == 1);

    puts("time_sync: placeholder, CCLK anchor/+8h, 2^32 ms wrap, sub-second anchor advance, Tag11 fallback PASS");
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="vcr_time_sync_") as d:
    p = Path(d)
    (p / "gmem.h").write_text(mock_gmem, encoding="utf-8")
    (p / "co_printf.h").write_text(mock_printf, encoding="utf-8")
    (p / "harness.c").write_text(harness, encoding="utf-8")
    exe = p / "time_sync.exe"
    subprocess.run(
        ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
         "-I", str(p), "-I", str(inc), str(p / "harness.c"), str(src), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
