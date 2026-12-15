# -*- coding: utf-8 -*-
"""起音直流去除（app_audio_pcm.c 的 PcmRemoveDc）主机回归。

从 app_audio_pcm.c 里按 BEGIN/END 标记抠出这段实现、单独编译，验证：
  1) 实测形状的直流阶跃（+8235 counts、τ≈25 ms）被压到噪声底附近，快档会自己切慢档；
  2) 1 kHz 语音电平信号基本不被衰减（高通截止≈160 Hz，且只在起音头用快档）；
  3) 大直流 + 满幅输入不会溢出回绕（必须限幅）。
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "bleuart" / "src" / "app_audio_pcm.c"
BEGIN = "/* ===== PCM 起音直流去除 BEGIN ====="
END = "/* ===== PCM 起音直流去除 END ===== */"

HARNESS = r'''
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <assert.h>

/* ---- extracted from app_audio_pcm.c ---- */
__BLOCK__

static double frame_rms(const int16_t *x, int n)
{
	double acc = 0.0;
	int i;
	for (i = 0; i < n; ++i) acc += (double)x[i] * (double)x[i];
	return sqrt(acc / n);
}

static double frame_mean(const int16_t *x, int n)
{
	double acc = 0.0;
	int i;
	for (i = 0; i < n; ++i) acc += x[i];
	return acc / n;
}

int main(void)
{
	static int16_t buf[128];
	double r;

	/* --- case 1: measured-shaped start-up DC step (8235 counts, tau 25 ms) + light noise --- */
	s_pcm_dc_q8 = 0;
	s_pcm_dc_fast = 1;
	double rms_db[16];
	uint32_t lcg = 12345u;
	int f, i, n;
	for (f = 0; f < 16; ++f) {
		for (i = 0; i < 128; ++i) {
			n = f * 128 + i;
			lcg = lcg * 1103515245u + 12345u;
			double noise = ((double)((int)((lcg >> 16) & 0xFF)) - 127.5) * 0.7;
			double v = 8235.0 * exp(-((double)n / 16000.0) / 0.025) + noise;
			buf[i] = (int16_t)v;
		}
		PcmRemoveDc(buf, 128);
		r = frame_rms(buf, 128);
		rms_db[f] = 20.0 * log10(r > 0 ? r / 32768.0 : 1e-9);
	}
	printf("case1 after PcmRemoveDc: frame0 %.1f  frame1 %.1f  frame2 %.1f  frame4 %.1f dBFS\n",
	       rms_db[0], rms_db[1], rms_db[2], rms_db[4]);
	assert(rms_db[0] < -20.0);          /* was about -12 dBFS */
	assert(rms_db[1] < -40.0);
	assert(rms_db[2] < -42.0);          /* was about -17 dBFS */
	assert(rms_db[4] < -45.0);
	assert(s_pcm_dc_fast == 0);         /* fast stage must fall back to slow on its own (by ~110 ms) */

	/* --- case 2: steady 4000-count offset + 1 kHz tone (speech-level) --- */
	s_pcm_dc_q8 = 0;
	s_pcm_dc_fast = 1;
	for (f = 0; f < 125; ++f) {                 /* 1 s */
		for (i = 0; i < 128; ++i) {
			n = f * 128 + i;
			double v = 4000.0 + 3000.0 * sin(2.0 * 3.14159265358979323846 * 1000.0 * n / 16000.0);
			buf[i] = (int16_t)v;
		}
		PcmRemoveDc(buf, 128);
	}
	r = frame_rms(buf, 128);
	double tone_db = 20.0 * log10(r / (3000.0 / sqrt(2.0)));   /* gain vs ideal tone rms */
	printf("case2 tone gain %.2f dB, residual mean %.1f counts\n", tone_db, frame_mean(buf, 128));
	assert(tone_db > -1.5 && tone_db < 1.5);     /* tone must survive */
	assert(fabs(frame_mean(buf, 128)) < 50.0);   /* DC gone */
	assert(s_pcm_dc_fast == 0);

	/* --- case 3: negative full scale while dc estimate is positive -> must clamp, not wrap --- */
	s_pcm_dc_q8 = 20000 << 8;
	s_pcm_dc_fast = 0;
	for (i = 0; i < 128; ++i) buf[i] = (int16_t)-32768;
	PcmRemoveDc(buf, 128);
	for (i = 0; i < 128; ++i) assert(buf[i] == -32768);
	s_pcm_dc_q8 = -20000 << 8;
	for (i = 0; i < 128; ++i) buf[i] = (int16_t)32767;
	PcmRemoveDc(buf, 128);
	for (i = 0; i < 128; ++i) assert(buf[i] >= 0);      /* clamped, never wrapped to negative */

	puts("audio dc: start-up step rejected fast->slow, 1kHz tone kept, full-scale clamped PASS");
	return 0;
}
'''


def main() -> int:
    src = SRC.read_text(encoding="utf-8")
    a = src.index(BEGIN)
    b = src.index(END) + len(END)
    block = src[a:b]
    code = HARNESS.replace("__BLOCK__", block)
    with tempfile.TemporaryDirectory(prefix="vcr_audio_dc_") as d:
        p = Path(d) / "dc.c"
        p.write_text(code, encoding="utf-8")
        exe = Path(d) / "dc.exe"
        subprocess.run(["gcc", "-std=c99", "-O2", str(p), "-o", str(exe), "-lm"], check=True)
        subprocess.run([str(exe)], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
