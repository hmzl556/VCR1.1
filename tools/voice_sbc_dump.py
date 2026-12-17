# -*- coding: utf-8 -*-
"""语音质量分析：把 DTSS 语音通知帧解析出来并解码成 WAV。

固件发出的语音数据包格式（见 bleuart/src/blecomm.c 的 bleSendVoiceSbcFrame）：
    [SN 4B 大端][TS 4B 大端][SBC 帧 68B] × N     = 每次通知 8 + N×68 字节
    2026-12-17 起「一包多帧」：N = 3（尾部不足一包时 N = 1~2）；
    老日志的单帧/包（N = 1，76 字节）一样能解。包头 SN/TS 是包内**第 1 帧**的，
    其后各帧 SN 顺序 +1、TS 每帧 +8 ms（丢帧也照样 +8，所以时间轴连续）
    SBC：16 kHz / 单声道 / 8 子带 / 16 block / loudness / bitpool 30 → 每帧 68 B = 128 采样 = 8 ms
    帧头 3 字节固定是 9C 31 1E（9C=同步字，31=16k/16 block/单声道/loudness/8 子带，1E=bitpool 30）
    另外还会有一条 "START"（5 字节）和 "AUDIOEND"（8 字节）的 ASCII 通知

用法：
    1) 手机 nRF Connect 连上遥控器，打开 DTSS 语音数据特征（chr0）的 notify，
       按语音键说话 3~5 秒（可以连按多次），把 Logs 页导出成文本。
    2) python tools/voice_sbc_dump.py capture.txt -o artifacts\voice\voice_<MMDD>_<HHMM>
       -o 的名字统一用「日期_时间」：取 nRF Connect 日志文件名里的导出时间，
         例如 "Log 2026-12-17 20_15_10.txt" → voice_1217_2015（产物即
         voice_1217_2015_s1.sbc / _s2.sbc …）。
       （产物统一放工程里的 artifacts\voice\，已加入 .gitignore；不要写到工程外面）
       一次导出里可能有多次按键：seq 归零就算新的一段，本工具按段分开统计、分开出 WAV，
       每段都带 _sN 后缀（只有一段也是 <名字>_s1.*）。
       每段输出：
         - *.sbc          只含真正收到的帧（丢了的槽位不补，时长偏短）
         - *_timeline.sbc 按 seq 槽位铺开、丢掉的时间槽重复上一帧
         - *.wav          由 *_timeline.sbc 解出来的 PCM（时间轴与 timestamp 一致，
                          所以不会被听成"快放"；丢帧处重复上一帧会有咔哒声）
      并打印统计：帧数 / 时间轴时长、seq 断口（丢帧）与缺口直方图、timestamp 是否按
      8 ms 递增、以及电平（每帧 RMS 的中位数 / p90 / 最大值，单位 dBFS）。
      缺口直方图能分辨两种丢帧：`1: 152` 这种"只缺 1 帧"是主循环抖动被 8 ms 限流
      吃掉的；出现 5、20 这种大缺口则多半是堆/链路卡住。
      电平判据：对着麦克风正常说话，中位数大概 -25 ~ -15 dBFS；若中位数低于 -45 dBFS
      且能量集中在 300 Hz 以下，多半是没说话 / 低频撞击 / MIC 没拾到音。
    需要 PATH 里有 ffmpeg（带 sbc 解码器）；没有就只输出 .sbc。
"""
from __future__ import annotations

import argparse
import array
import math
import re
import shutil
import subprocess
import sys
import wave
from pathlib import Path

HEADER_LEN = 8              # SN 4B + TS 4B
SBC_LEN = 68
MAX_FRAMES_PER_PACKET = 8    # 固件目前一包 3 帧（VOICE_SBC_FRAMES_PER_PACKET），解析放宽一点
SBC_SYNC = 0x9C              # SBC 帧首字节
TS_STEP_MS = 8
SAMPLES_PER_FRAME = 128      # 16 kHz × 8 ms
WAV_RATE = 16000


def extract_hex_runs(line: str):
    """从一行文本里挖出所有字节序列（兼容 nRF Connect 的 00-0A-1B 与连续 hex 两种写法）。"""
    runs = []
    # 形如 00-0A-1B / 00 0A 1B / 00:0A:1B（至少 4 字节，够识别 START/AUDIOEND）
    # 前后必须是非字母数字边界，否则会把前面单词（如 "received:" 里的 ed）当成字节吸进来
    pat = re.compile(r'(?<![0-9A-Za-z])(?:[0-9A-Fa-f]{2}[-: ]+){3,}[0-9A-Fa-f]{2}(?![0-9A-Za-z])')
    for m in pat.finditer(line):
        toks = m.group(0).replace('-', ' ').replace(':', ' ').split()
        runs.append(bytes(int(t, 16) for t in toks))
    # 形如 000a1b2c... 的连续 hex（已被上面覆盖时跳过）
    if not runs:
        for m in re.finditer(r'(?<![0-9A-Za-z])(?:[0-9A-Fa-f]{2}){4,}(?![0-9A-Za-z])', line):
            runs.append(bytes.fromhex(m.group(0)))
    return runs


def iter_frames(text: str):
    """按行抽帧；一条通知 = 8 字节头 + N 帧 SBC（N=1~3，老日志 N=1），展开成 N 个帧条目。

    nRF Connect 导出里每条通知写两遍：`I ... Notification received from ...` 和一条
    `A ...` 回显。所以文件里只要有 `Notification received` 行，就只认这些行，避免重复计数；
    否则退回"任意含 hex 的行"（方便解析串口日志）。
    一包多帧时包头 SN/TS 是第 1 帧的，其余帧 SN 顺序 +1、TS 每帧 +8 ms（见 blecomm.c）。
    """
    lines = text.splitlines()
    only_notifications = any('Notification received' in l for l in lines)
    frames = []
    others = 0
    for line in lines:
        if only_notifications and 'Notification received' not in line:
            continue
        for run in extract_hex_runs(line):
            if run in (b'START', b'AUDIOEND'):
                others += 1
                continue
            body = len(run) - HEADER_LEN
            if body <= 0 or body % SBC_LEN:
                continue
            n = body // SBC_LEN
            if n > MAX_FRAMES_PER_PACKET:
                continue
            if any(run[HEADER_LEN + k * SBC_LEN] != SBC_SYNC for k in range(n)):
                continue
            seq = int.from_bytes(run[0:4], 'big')
            ts = int.from_bytes(run[4:8], 'big')
            for k in range(n):
                off = HEADER_LEN + k * SBC_LEN
                frames.append((seq + k, ts + k * TS_STEP_MS, run[off:off + SBC_LEN]))
    return frames, others


def split_sessions(frames):
    """按 seq 归零切成多段（每次按下语音键固件都会 bleResetVoiceSbcSeq → seq 从 0 重来）。"""
    sessions = []
    cur = []
    for f in frames:
        if cur and f[0] < cur[-1][0]:
            sessions.append(cur)
            cur = []
        cur.append(f)
    if cur:
        sessions.append(cur)
    return sessions


def analyse(frames):
    frames.sort(key=lambda f: (f[0], f[1]))
    seqs = [f[0] for f in frames]
    tss = [f[1] for f in frames]
    first_seq, last_seq = seqs[0], seqs[-1]
    expected = last_seq - first_seq + 1
    missing = expected - len(set(seqs))
    dup = len(seqs) - len(set(seqs))
    gaps = []
    hist = {}
    prev_seq = None
    prev_ts = None
    step_bad = 0
    for seq, ts, _ in frames:
        if prev_seq is not None:
            if seq != prev_seq + 1:
                n = seq - prev_seq - 1
                gaps.append((prev_seq, seq, n))
                hist[n] = hist.get(n, 0) + 1
            if ts - prev_ts != TS_STEP_MS * (seq - prev_seq):
                step_bad += 1
        prev_seq, prev_ts = seq, ts
    return {
        'frames': len(frames),
        'first_seq': first_seq,
        'last_seq': last_seq,
        'missing': missing,
        'dup': dup,
        'gaps': gaps,
        'gap_hist': hist,
        'step_bad': step_bad,
        'duration_ms': len(frames) * TS_STEP_MS,
        'timeline_ms': (last_seq - first_seq + 1) * TS_STEP_MS,
    }


def build_timeline(frames):
    """按 seq 槽位铺开：丢掉的时间槽重复上一帧，保证 WAV 时间轴与 timestamp 一致。"""
    by_seq = {}
    for seq, ts, sbc in frames:
        by_seq.setdefault(seq, sbc)
    first, last = frames[0][0], frames[-1][0]
    slots = []
    prev = by_seq[first]
    filled = 0
    for seq in range(first, last + 1):
        if seq in by_seq:
            prev = by_seq[seq]
        else:
            filled += 1
        slots.append(prev)
    return slots, filled


def level_stats(wav_path: Path):
    """每 8 ms 帧的 RMS（dBFS）分布 + 峰值/直流，用来一眼看出电平是否正常。"""
    w = wave.open(str(wav_path), 'rb')
    pcm = array.array('h')
    pcm.frombytes(w.readframes(w.getnframes()))
    w.close()
    if not len(pcm):
        return None
    rms_db = []
    for i in range(0, len(pcm) - SAMPLES_PER_FRAME + 1, SAMPLES_PER_FRAME):
        seg = pcm[i:i + SAMPLES_PER_FRAME]
        acc = 0
        for v in seg:
            acc += v * v
        rms = math.sqrt(acc / SAMPLES_PER_FRAME)
        rms_db.append(20.0 * math.log10(max(rms, 1e-9) / 32768.0))
    rms_db.sort()
    peak = max(abs(v) for v in pcm)
    return {
        'median': rms_db[len(rms_db) // 2],
        'p90': rms_db[int(len(rms_db) * 0.9)],
        'max': rms_db[-1],
        'peak_pct': 100.0 * peak / 32768.0,
        'dc': sum(pcm) / len(pcm),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description='DTSS 语音通知帧 → SBC → WAV，并打印质量统计')
    ap.add_argument('capture', help='nRF Connect 导出的日志文本（或任意含 hex 的文本）')
    ap.add_argument('-o', '--out', default='voice', help='输出前缀（默认 voice → voice.sbc / voice.wav）')
    ap.add_argument('--no-wav', action='store_true', help='只输出 .sbc，不调用 ffmpeg')
    args = ap.parse_args()

    text = Path(args.capture).read_text(encoding='utf-8', errors='ignore')
    frames, others = iter_frames(text)
    if not frames:
        print('没有解析到语音帧（找 8 字节头 + N×68 字节、首帧第 9 字节为 0x9C 的通知）。'
              '检查 nRF Connect 是否把 hex 导出完整（一包 3 帧是 212 字节，太长可能被截断）。')
        return 1

    sessions = split_sessions(frames)
    ffmpeg = None if args.no_wav else shutil.which('ffmpeg')
    if not args.no_wav and ffmpeg is None:
        print('PATH 里没有 ffmpeg，只输出 .sbc（可用 --no-wav 关掉这条提醒）')
    print(f'共 {len(sessions)} 段语音（seq 归零即新一段）')

    for k, sess in enumerate(sessions, 1):
        suffix = f'_s{k}'
        st = analyse(sess)
        out_sbc = Path(args.out + suffix + '.sbc')
        out_sbc.write_bytes(b''.join(f[2] for f in sess))

        print(f"--- 第 {k} 段 " + '-' * 40)
        print(f"帧数        : {st['frames']}   （收到的帧本身 {st['duration_ms']} ms）")
        print(f"时间轴      : seq {st['first_seq']} .. {st['last_seq']}，共 {st['timeline_ms']} ms")
        print(f"丢帧(seq 缺): {st['missing']}   重复 seq: {st['dup']}"
              f"   丢帧率 {100.0 * st['missing'] / max(st['timeline_ms'] // TS_STEP_MS, 1):.1f}%")
        if st['gap_hist']:
            print('缺口直方图  : ' + '，'.join(f'缺{n}帧×{c}' for n, c in sorted(st['gap_hist'].items())))
        print(f"时间戳异常  : {st['step_bad']} 处（正常每帧 +8 ms）")
        print(f"已写 {out_sbc}")

        if ffmpeg is None:
            continue
        slots, filled = build_timeline(sess)
        out_tl_sbc = Path(args.out + suffix + '_timeline.sbc')
        out_tl_sbc.write_bytes(b''.join(slots))
        out_wav = Path(args.out + suffix + '.wav')
        r = subprocess.run([ffmpeg, '-y', '-hide_banner', '-loglevel', 'error',
                            '-f', 'sbc', '-i', str(out_tl_sbc),
                            '-ar', str(WAV_RATE), '-ac', '1', str(out_wav)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            print('ffmpeg 解码失败：', r.stderr.strip()[:300])
            return 1
        print(f'已写 {out_wav}（补帧 {filled} 个时间槽 = 重复上一帧）')
        lv = level_stats(out_wav)
        if lv:
            print('电平        : 每帧 RMS 中位数 %.1f dBFS，p90 %.1f，最大 %.1f；峰值 %.1f%% FS，直流 %.0f'
                  % (lv['median'], lv['p90'], lv['max'], lv['peak_pct'], lv['dc']))

    print(f"另有 ASCII 通知（START/AUDIOEND）: {others}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
