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
        || kip::cust_get_kip_version(&table) != 262
        // Compare all fields read at startup with the pinned customize.cpp.
        || kip::cust_get_erista_cpu_uv(&table) != 0
        || kip::cust_get_mariko_cpu_uv_low(&table) != 0
        || kip::cust_get_mariko_cpu_uv_high(&table) != 0
        || kip::cust_get_table_conf(&table) != 3
        || kip::cust_get_mariko_cpu_low_vmin(&table) != 620
        || kip::cust_get_mariko_cpu_high_vmin(&table) != 750
        || kip::cust_get_mariko_gpu_uv(&table) != 2
        // Catch CustomizeTable ABI drift (e.g. 25 vs 24 Mariko GPU entries).
        || kip::cust_get_mariko_emc_vddq(&table) != 600000
        || kip::cust_get_mariko_soc_volt(&table, 0) != 0
        || kip::cust_get_tRTW_fine_tune(&table) != 0
        || kip::cust_get_tWTR_fine_tune(&table) != 0;
}
''', text=True, check=True)
        subprocess.run([exe, candidate], check=True)


def check_hook_payload(elf):
    # HOS 23.x pcv leaves only 0x3c (60) bytes between .text end and .rodata.
    # Erista's InstallHooks copies hoc_hookpayload into that cave directly.
    out = subprocess.check_output(['readelf', '-W', '-S', str(elf)], text=True)
    for line in out.splitlines():
        parts = line.split()
        if 'hoc_hookpayload' in parts:
            idx = parts.index('hoc_hookpayload')
            size = int(parts[idx + 4], 16)
            if size == 0 or size > 0x3c:
                raise ValueError(f'hoc_hookpayload size {size:#x} exceeds HOS 23.x pcv cave (0x3c)')
            return
    raise ValueError('hoc_hookpayload section not found in ELF')


if __name__ == '__main__':
    candidate, header = map(Path, sys.argv[1:3])
    validate(candidate.read_bytes())
    check_reader(candidate, header)
    if len(sys.argv) > 3:
        check_hook_payload(Path(sys.argv[3]))
    print('PASS: external Loader layout and sys-clk-hoc CUST reader')
