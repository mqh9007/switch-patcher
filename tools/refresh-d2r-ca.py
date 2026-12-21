#!/usr/bin/env python3
"""Replace the CA payload in the three checked-in Diablo II IPS32 patches.

This runs in the fork's CI before the repository's patch checks and NRO build.
Only the known certificate slots may change; their offsets and lengths are fixed.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCHES = ROOT / "romfs/patches/exefs_patches/openpak_d2r_trust"
SLOTS = {
    "4DE22400C997ED2373F0643E9FE9B079DB0E8D72.ips": (0x1B00133, 4741),
    "DB0507F36B84200AC05F75D76ED5026F903E6C90.ips": (0x1D6549A, 13093),
    "721F42EA94FE5F6F1AF00BA3836032A88FB576DC.ips": (0x1D6C7CE, 13093),
}


def main():
    ca = (ROOT / "romfs/ca.pem").read_bytes().replace(b"\r\n", b"\n")
    if not ca.startswith(b"-----BEGIN CERTIFICATE-----\n") or not ca.rstrip().endswith(
        b"-----END CERTIFICATE-----"
    ):
        raise ValueError("invalid CA PEM")
    for filename, (offset, size) in SLOTS.items():
        path = PATCHES / filename
        current = path.read_bytes()
        header = b"IPS32" + offset.to_bytes(4, "big") + size.to_bytes(2, "big")
        if len(ca) > size or len(current) != len(header) + size + 4:
            raise ValueError(f"unexpected IPS32 slot length: {filename}")
        if not current.startswith(header) or not current.endswith(b"EEOF"):
            raise ValueError(f"unexpected IPS32 layout: {filename}")
        path.write_bytes(header + ca + b"\n" * (size - len(ca)) + b"EEOF")
        print(f"Refreshed CA in {filename}")


if __name__ == "__main__":
    main()
