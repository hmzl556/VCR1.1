"""RC-HS1 握手算法层单元测试：编译真实 rc_hs.c，跑 8 把密钥全部向量。

用法: python tools/test_rc_hs.py [--cc path/to/gcc]

对 RCHS_KEY_ID = 1..8 各编译一次，验证：
  - XTEA 官方向量（与密钥号无关）
  - idx=0 测试密钥的 5 组协议向量
  - 当前密钥号的 KCV 与 2 组应答（对应需求书 §7.3 表）
  - idx 门禁、hex、nonce 唯一性、校验拒绝
"""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--cc', default='gcc')
args = parser.parse_args()

root = Path(__file__).resolve().parents[1]
src = root / 'bleuart/cat1/cat1/rc_hs.c'
test = root / 'tools/tests/test_rc_hs.c'
inc = root / 'bleuart/cat1/cat1'

for src_file in (src, test):
    if not src_file.is_file():
        sys.exit(f'missing source: {src_file}')

base = ['-std=c99', '-O2', '-Wall', '-Wextra', '-Werror',
        f'-I{inc}', f'-DRCHS_ALLOW_TEST_KEY=1u']

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'test_rc_hs'
    for key_id in range(1, 9):
        cmd = [args.cc, *base, f'-DRCHS_KEY_ID={key_id}u', str(src), str(test), '-o', str(exe)]
        subprocess.run(cmd, check=True)
        out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
        print(out.stdout.strip())

print('RC-HS1 algorithm layer: 8/8 key IDs PASS')
