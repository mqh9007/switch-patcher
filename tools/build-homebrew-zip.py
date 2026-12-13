#!/usr/bin/env python3
"""Package a local test build for hbmenu without replacing any boot files."""
import argparse
from pathlib import Path
import struct
import zipfile


def check_nro(data):
    if data[16:20] != b'NRO0':
        raise ValueError('Expected a Switch NRO')
    base = int.from_bytes(data[24:28], 'little')
    if base < 0x80 or base + 56 > len(data) or data[base:base+4] != b'ASET':
        raise ValueError('Missing NRO assets')
    start = 56
    for i, name in enumerate(('icon', 'NACP', 'RomFS')):
        offset, size = struct.unpack_from('<QQ', data, base + 8 + 16*i)
        if not size or offset < start or base + offset + size > len(data):
            raise ValueError(f'Invalid {name} in NRO')
        start = offset + size
    romfs = data[base+offset:base+offset+size]
    for asset in (b'ca.der', b'ca.pem', b'mark.rgba', b'openpak-fetchd.nsp'):
        if asset not in romfs:
            raise ValueError(f'Missing RomFS asset {asset.decode()}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nro', type=Path, default=Path('switch-patcher.nro'))
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    data = args.nro.read_bytes()
    check_nro(data)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    entry = zipfile.ZipInfo('switch/OpenPak-Switch-Patcher/OpenPak-Switch-Patcher.nro')
    with zipfile.ZipFile(args.out, 'w') as archive:
        archive.writestr(entry, data, zipfile.ZIP_DEFLATED)
