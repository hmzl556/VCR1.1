"""Run on real VCR SBC captures: python test_decoder.py capture.sbc [...]"""
import queue
import subprocess
import sys
import tempfile
import threading
import wave
from pathlib import Path


EXE = Path(__file__).resolve().parent.parent / 'out' / 'VCRSbcDecode.exe'


def test_capture(path):
    data = path.read_bytes()
    assert data and len(data) % 68 == 0
    with tempfile.TemporaryDirectory() as tmp:
        wav = Path(tmp) / 'capture.wav'
        subprocess.run([str(EXE), '--wav', str(path), str(wav)], check=True)
        with wave.open(str(wav), 'rb') as w:
            assert (w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()) == (1, 2, 16000, len(data) // 68 * 128)
            pcm = w.readframes(w.getnframes())
        result = subprocess.run([str(EXE), '--pcm'], input=data, capture_output=True, check=True)
        assert result.stdout == pcm
        # The first PCM frame must arrive without closing the input pipe.
        proc = subprocess.Popen([str(EXE), '--pcm'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        received = queue.Queue()
        reader = threading.Thread(target=lambda: received.put(proc.stdout.read(256)), daemon=True)
        try:
            proc.stdin.write(data[:68])
            proc.stdin.flush()
            reader.start()
            assert received.get(timeout=3) == pcm[:256]
            proc.stdin.close()
            assert proc.wait(timeout=3) == 0
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            reader.join(timeout=3)
        bad_crc = bytearray(data[:68]); bad_crc[3] ^= 1
        for bad in (data[:-1], bytes(bad_crc)):
            r = subprocess.run([str(EXE), '--pcm'], input=bad, capture_output=True)
            assert r.returncode != 0
    print(f'{path.name}: {len(data)//68} frames, {len(pcm)//2} samples, WAV/stream identical, live frame and invalid-input checks passed')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit('Supply one or more raw VCR SBC capture files')
    for name in sys.argv[1:]:
        test_capture(Path(name).resolve())
