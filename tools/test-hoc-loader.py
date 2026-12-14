#!/usr/bin/env python3
"""Check an uncompressed OpenPak HOC candidate with the pinned sys-clk-hoc reader."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def validate(data):
    if len(data) < 0x100 or data[:24] != b'KIP1Loader' + bytes(6) + struct.pack('<Q', 0x0100000000000001):
        raise ValueError('expected a Loader KIP')
    if data[0x1f] & 7:
        raise ValueError('compressed KIP')
    end = 0x100
    for offset in (0x20, 0x30, 0x40):
        size, stored = struct.unpack_from('<II', data, offset + 4)
        if not size or size != stored:
            raise ValueError('invalid section')
        end += stored
    if end != len(data):
        raise ValueError('invalid file length')
    if data.count(b'CUST') != 1:
        raise ValueError('missing or ambiguous HOC table')


def check_reader(candidate, header):
    # Compile the actual read-only parser with host types and no Switch services.
    source = header.read_text()
    reader = source[source.index('#pragma pack(push'):]
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work) / 'reader'
        subprocess.run(['c++', '-std=c++17', '-x', 'c++', '-', '-o', exe],
                       input='''
#include <cstdio>
#include <cstring>
#include <cstdint>
using u8 = uint8_t;
using u32 = uint32_t;
using s32 = int32_t;
''' + reader + '''
int main(int argc, char **argv) {
    kip::CustomizeTable table{};
    return argc != 2 || !kip::cust_read_and_cache(argv[1], &table)
        || kip::cust_get_cust_rev(&table) != HOC_CUST_REV_EXPECTED
        || kip::cust_get_kip_version(&table) != 300
        // Compare all fields read at startup with the pinned customize.cpp.
        || kip::cust_get_erista_cpu_uv(&table) != 0
        || kip::cust_get_mariko_cpu_uv_low(&table) != 0
        || kip::cust_get_mariko_cpu_uv_high(&table) != 0
        || kip::cust_get_table_conf(&table) != 3
        || kip::cust_get_mariko_cpu_low_vmin(&table) != 620
        || kip::cust_get_mariko_cpu_high_vmin(&table) != 750
        || kip::cust_get_mariko_gpu_uv(&table) != 2;
}
''', text=True, check=True)
        subprocess.run([exe, candidate], check=True)


if __name__ == '__main__':
    candidate, header = map(Path, sys.argv[1:])
    validate(candidate.read_bytes())
    check_reader(candidate, header)
    print('PASS: external Loader layout and sys-clk-hoc CUST reader')
