"""Merge bootloader + APP1 Intel HEX files into one factory-programming HEX and BIN.

The two images stay at their own flash addresses:
  boot.hex  -> 0x01000000..0x01003FFF  (16 KB bootloader partition)
  ble.hex   -> 0x01004000..0x0103AFFF  (220 KB APP1 partition)

BIN is a linear image from 0x01000000 to the last data byte, gaps filled with 0xFF.

Usage:
  python make_factory_hex.py
  python make_factory_hex.py --boot boot.hex --app ble.hex --out factory.hex --bin factory.bin
"""
from pathlib import Path
import argparse
import hashlib

BOOT_START = 0x01000000
BOOT_END = 0x01004000
APP_START = 0x01004000
APP_END = 0x0103B000

DEFAULT_BOOT = '引导程序-bootloader-新/prj/Objects/boot.hex'
DEFAULT_APP = 'bleuart/prj/Objects/ble.hex'
DEFAULT_OUT = 'artifacts/factory/VCR1_factory_220K.hex'


def read_ihex(path):
    """Return {address: byte} from an Intel HEX file, validating checksums."""
    memory = {}
    upper = 0
    eof_seen = False
    for lineno, raw in enumerate(Path(path).read_text(encoding='ascii').splitlines(), 1):
        line = raw.strip()
        if not line:
            continue
        if not line.startswith(':'):
            raise ValueError(f'{path}:{lineno}: not an Intel HEX record')
        try:
            record = bytes.fromhex(line[1:])
        except ValueError as exc:
            raise ValueError(f'{path}:{lineno}: invalid hex digits') from exc
        if len(record) < 5 or len(record) != record[0] + 5:
            raise ValueError(f'{path}:{lineno}: bad record length')
        if sum(record) & 0xFF:
            raise ValueError(f'{path}:{lineno}: checksum mismatch')
        count, offset, rtype = record[0], (record[1] << 8) | record[2], record[3]
        data = record[4:4 + count]
        if rtype == 0x00:
            for i, value in enumerate(data):
                address = upper + offset + i
                if address in memory:
                    raise ValueError(f'{path}:{lineno}: duplicate address 0x{address:08X}')
                memory[address] = value
        elif rtype == 0x01:
            eof_seen = True
            break
        elif rtype == 0x02:
            if count != 2:
                raise ValueError(f'{path}:{lineno}: bad extended segment record')
            upper = int.from_bytes(data, 'big') << 4
        elif rtype == 0x04:
            if count != 2:
                raise ValueError(f'{path}:{lineno}: bad extended linear record')
            upper = int.from_bytes(data, 'big') << 16
        elif rtype in (0x03, 0x05):
            pass
        else:
            raise ValueError(f'{path}:{lineno}: unsupported record type 0x{rtype:02X}')
    if not eof_seen:
        raise ValueError(f'{path}: missing EOF record')
    if not memory:
        raise ValueError(f'{path}: no data records')
    return memory


def ranges_of(memory):
    addresses = sorted(memory)
    ranges = []
    start = prev = addresses[0]
    for address in addresses[1:]:
        if address != prev + 1:
            ranges.append((start, prev))
            start = address
        prev = address
    ranges.append((start, prev))
    return ranges


def record(rtype, offset, data=b''):
    body = bytes((len(data), (offset >> 8) & 0xFF, offset & 0xFF, rtype)) + data
    return ':' + (body + bytes([(-sum(body)) & 0xFF])).hex().upper()


def write_ihex(memory, path):
    lines = []
    upper = None
    addresses = sorted(memory)
    index = 0
    while index < len(addresses):
        address = addresses[index]
        chunk = bytearray()
        current_upper = address >> 16
        if current_upper != upper:
            lines.append(record(0x04, 0, current_upper.to_bytes(2, 'big')))
            upper = current_upper
        while (index < len(addresses) and len(chunk) < 16
               and addresses[index] == address + len(chunk)
               and (addresses[index] >> 16) == current_upper):
            chunk.append(memory[addresses[index]])
            index += 1
        lines.append(record(0x00, address & 0xFFFF, bytes(chunk)))
    lines.append(record(0x01, 0))
    Path(path).write_text('\n'.join(lines) + '\n', encoding='ascii')


def write_bin(memory, path):
    """Write linear BIN from BOOT_START through the last data byte, gaps as 0xFF."""
    if not memory:
        raise ValueError('no data for BIN output')
    if min(memory) < BOOT_START:
        raise ValueError(f'address below BIN start 0x{BOOT_START:08X}')
    image = bytearray([0xFF]) * (max(memory) - BOOT_START + 1)
    for address, value in memory.items():
        image[address - BOOT_START] = value
    out = Path(path)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(image)
    if out.read_bytes() != image:
        raise AssertionError('BIN readback mismatch')
    return out


def find_project_root(start):
    for candidate in (start, *start.parents):
        if (candidate / 'bleuart').is_dir() and (candidate / '引导程序-bootloader-新').is_dir():
            return candidate
    raise FileNotFoundError('Project root containing bleuart and bootloader folder not found')


def main():
    root = find_project_root(Path(__file__).resolve().parent)
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--boot', default=str(root / DEFAULT_BOOT))
    parser.add_argument('--app', default=str(root / DEFAULT_APP))
    parser.add_argument('--out', default=str(root / DEFAULT_OUT))
    parser.add_argument('--bin', dest='bin_out', default=None,
                        help='BIN output path (default: same basename as --out with .bin extension)')
    args = parser.parse_args()
    bin_out = Path(args.bin_out) if args.bin_out else Path(args.out).with_suffix('.bin')

    boot = read_ihex(args.boot)
    app = read_ihex(args.app)

    if min(boot) < BOOT_START or max(boot) >= BOOT_END:
        raise ValueError(f'bootloader image out of [0x{BOOT_START:08X}, 0x{BOOT_END:08X})')
    if min(app) < APP_START or max(app) >= APP_END:
        raise ValueError(f'APP1 image out of [0x{APP_START:08X}, 0x{APP_END:08X})')
    if set(boot) & set(app):
        raise ValueError('bootloader and APP1 images overlap')

    merged = dict(boot)
    merged.update(app)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    write_ihex(merged, out)

    if bin_out.resolve() in ({Path(args.boot).resolve(), Path(args.app).resolve(), out.resolve()}):
        raise ValueError('BIN output path must differ from input files and HEX output')
    check = read_ihex(out)
    if check != merged:
        raise AssertionError('merged HEX readback mismatch')
    write_bin(merged, bin_out)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    bin_digest = hashlib.sha256(bin_out.read_bytes()).hexdigest()
    print(f'bootloader: 0x{min(boot):08X}..0x{max(boot):08X}  ({len(boot)} bytes)')
    print(f'APP1:       0x{min(app):08X}..0x{max(app):08X}  ({len(app)} bytes)')
    print(f'merged:     {len(merged)} data bytes, {len(ranges_of(merged))} segments')
    print(f'output HEX: {out}  sha256={digest}')
    print(f'output BIN: {bin_out}  0x{BOOT_START:08X}..0x{max(merged):08X}  '
          f'{bin_out.stat().st_size} bytes  sha256={bin_digest}')


if __name__ == '__main__':
    main()
