# Horizon-OC Loader for console testing

**Experimental.** This is a separate build for testing on a dedicated emuMMC SD
card. Console boot, eShop launch, clock control and stability are unverified.
Keep a working recovery card and complete backups of NAND, PRODINFO, emuMMC and
SD contents. [Horizon-OC warns about storage corruption](https://github.com/ppkantorski/Horizon-OC/tree/2.6.1.3#%EF%B8%8F-disclaimer).
HOC defaults can change clocks even with no user profile.

## How it fits

Atmosphère selects the first Loader with program ID `0100000000000001`.
The external `/atmosphere/kips/hoc.kip` takes precedence over the Loader in
`package3`. The [sys-clk-hoc release](https://github.com/ppkantorski/Horizon-OC/releases/tag/2.6.1.3)
contains only the clock sysmodule. It reads a configuration table from that
exact external path.

The build uses corrected Atmosphère 1.12.3 (`5a18bc2f0`) with the same
`ldr_meta.cpp` change as the [standard package](install-trust.md). It overlays
the pinned fork's process creation code, OC sources and Loader capabilities.
This includes the PCV memory allocation and HOC's additional I/O mapping.
The regular OpenPak package still supplies fusee. Its package builder rejects
changed KIP capabilities by design. Leave that check intact.

## Build and check

Use Linux with devkitA64 r30 (GCC 16.1), devkitPro tools including hactool,
a host C++17 compiler, Python 3, OpenSSL development headers, Git, curl,
GNU make, tar, sha256sum and flock. Use a fresh absolute build directory on
a filesystem with several GiB free. The script stages libnx locally and checks
all three source archives against pinned hashes. The upstream Atmosphère build
may print Git metadata errors for source archives. We supply the revision to make.

```sh
export TMPDIR=/absolute/path/to/build-scratch
work="$TMPDIR/hoc-test"
tools/build-hoc-loader.sh "$work"
(cd "$work/result" && sha256sum -c SHA256SUMS)
python3 tools/test-system.py --hoc-loader "$work/result/hoc.kip" \
    --package3 /path/to/official/atmosphere/package3
```

The build checks the uncompressed KIP layout and runs the pinned sys-clk-hoc
reader against the result. The host test checks detection and removal in a
temporary SD tree. These checks cannot establish runtime compatibility.
The output is a GPLv2 Loader. Retain the source archives, build instructions,
OpenPak patch and upstream licences with any test distribution.

## Console acceptance and rollback

1. On the isolated test card, verify the standard OpenPak boot entry, Switch
   Patcher and an installed OpenPak eShop title first. Record console revision,
   firmware, Atmosphère build and the candidate checksum.
2. With power off, stage only the verified candidate at `/atmosphere/kips/hoc.kip`.
   Keep all other Loader overrides and clock modules off the card. Test the
   same boot and title launches again. The standard patcher warns for every
   external Loader, including the candidate. A warning cannot identify its contents.
3. Test the pinned release's regular sysmodule separately with no other sys-clk
   variant present. Verify the table is read, check clock reporting, launch
   and exit a game, suspend, resume and cold boot. Stop on any instability.
   Repeat on Erista and Mariko before claiming support. Do not use tools
   that replace or rewrite the candidate during these checks.
4. Power off, remove the test sysmodule and move the candidate out of
   `/atmosphere/kips`. Confirm the original OpenPak entry and titles still
   work without the override warning. Restore the original card if needed.

External KIPs affect every boot path that reads that directory. Switching
networks leaves them installed. Remove the test files before booting other
entries or updating Atmosphère. No HOC files are shipped by the release workflow.
