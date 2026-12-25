"""Compile the real app_now_ms() timebase from gmem.c with a mocked 28-bit sdk clock.

sdk_timer_get_current_ms() wraps at 0x05000000 ms (~23h18m). app_now_ms() must
extend it into a monotonic 32-bit millisecond clock that only wraps at 2^32 ms.
"""
from pathlib import Path
import subprocess, tempfile

r = Path(__file__).resolve().parents[1]
gmem = (r / "bleuart/src/gmem.c").read_text(encoding="utf-8")
begin = gmem.index("/* BEGIN: extended app_now_ms timebase")
end = gmem.index("/* END: extended app_now_ms timebase */") + len("/* END: extended app_now_ms timebase */")
block = gmem[begin:end]

mock = r"""#include <stdint.h>
#include <assert.h>
#include <stdio.h>

#define SDK_RAW_WRAP 0x05000000u

static uint32_t raw_ms;
static uint32_t mock_primask;
static unsigned raw_reads;

static uint32_t __get_PRIMASK(void) { return mock_primask; }
static void __disable_irq(void) { mock_primask = 1u; }
static void __set_PRIMASK(uint32_t v) { mock_primask = v; }
static uint32_t sdk_timer_get_current_ms(void)
{
    assert(mock_primask == 1u);
    raw_reads++;
    return raw_ms;
}
"""

main = r"""
int main(void)
{
    uint64_t elapsed;
    const uint32_t step = 0x04000000u;
    unsigned i;

    /* First call returns the raw value, like the old pass-through did. */
    raw_ms = 0x00123400u;
    assert(app_now_ms() == 0x00123400u);
    assert(mock_primask == 0u && raw_reads == 1u);

    /* Repeating without the clock moving returns the same value. */
    assert(app_now_ms() == 0x00123400u);

    /* Software critical section preserved for both nested (1) and normal (0). */
    mock_primask = 1u;
    assert(app_now_ms() == 0x00123400u);
    assert(mock_primask == 1u);
    mock_primask = 0u;
    assert(app_now_ms() == 0x00123400u);
    assert(mock_primask == 0u);

    /* 1 ms across the raw 0x05000000 wrap must add exactly 1 ms, not ~48.7 days. */
    s_app_now_raw = SDK_RAW_WRAP - 1u;
    s_app_now_ms = 12345u;
    raw_ms = 0u;
    assert(app_now_ms() == 12346u);

    /* Customer case: raw wraps at 0x05000000, wall time must stay continuous. */
    s_app_now_raw = 0x04FFFF00u;
    s_app_now_ms = 0x04FFFF00u;
    raw_ms = 0x00000100u; /* 0x100 ms before + 0x100 ms after the raw wrap */
    assert(app_now_ms() == 0x05000100u);

    /* Drive many raw wraps past the 32-bit wrap: still continuous mod 2^32. */
    elapsed = 0x00001000u;
    raw_ms = (uint32_t)elapsed;
    s_app_now_raw = 0u;
    s_app_now_ms = 0u;
    assert(app_now_ms() == 0x00001000u);
    for (i = 1u; i <= 80u; i++) {
        uint32_t want;
        elapsed += step;
        raw_ms = (uint32_t)(elapsed % SDK_RAW_WRAP);
        want = (uint32_t)(elapsed & 0xFFFFFFFFu);
        assert(app_now_ms() == want);
    }

    puts("timebase: raw 28-bit 23.3h wrap extension, 1ms boundary, 32-bit wrap, same-value read, PRIMASK preserved PASS");
    return 0;
}
"""

with tempfile.TemporaryDirectory(prefix="vcr_timebase_") as d:
    p = Path(d)
    (p / "timebase.c").write_text(mock + "\n" + block + "\n" + main, encoding="utf-8")
    exe = p / "timebase.exe"
    subprocess.run(
        ["gcc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
         str(p / "timebase.c"), "-o", str(exe)],
        check=True,
    )
    subprocess.run([str(exe)], check=True)
