# OpenPak + HOC

Switch Patcher includes an optional Horizon-OC mode supporting both **emuMMC** and
**sysMMC (sysNAND)** (verified on firmware 23.0.1, 23.5.0 and 23.6.0 with Atmosphère
1.12.3). Keep a working recovery card and complete backups of NAND, PRODINFO, emuMMC and
SD contents. Defaults can change clocks without a profile. [Horizon-OC warns about storage corruption](https://github.com/ppkantorski/Horizon-OC/tree/2.6.1.3).

## Choosing a mode

- **OpenPak** installs the standard OpenPak setup.
- **OpenPak + HOC** runs the same setup with the combined Loader and `hoc-clk` 2.6.2 (read-only KIP, exposing `hoc:clk` for `horizon-oc-overlay.ovl`).
  Boot your CFW entry (emuMMC or sysMMC), select the row with **A**, then press **Y** to
  accept the first-use warning or **B** to cancel. Acceptance is saved after a successful install.
- **Nintendo** removes OpenPak network and boot changes.

Both other modes remove patcher-managed HOC components. Accept the reboot and
use your normal hekate launch entry. The first-install **More configs** entries
do not select the HOC Loader. Remove HOC before updating Atmosphère or switching
cards. External KIPs and sysmodules can affect other boot entries on the same SD.

## Files and recovery

The patcher verifies the corrected Atmosphère 1.12.3 package and its bundled
assets before activating HOC. It places the uncompressed Loader at
`/atmosphere/kips/hoc.kip` for fusee and the `hoc-clk` reader. Hekate
[loads overrides after pkg3 or fss0](https://github.com/CTCaer/hekate/blob/v6.5.6/README.md).
The patcher adds `kip1=switch/openpak/system/hoc/boot/*` after each eligible CFW package
line for the active MMC (emuMMC or sysMMC, never `stock=1`) for an identical private copy. This keeps other KIPs out of that wildcard.
The standard package and its capability checks stay unchanged.

The clock module uses `/atmosphere/contents/00FF0000636C6BFF/exefs.nsp` and
`flags/boot2.flag`. Existing files at those paths and an existing `hoc.kip`
are parked as `*.original` in `/switch/openpak/system/hoc/`. They stay inactive
when you leave HOC. Profiles are untouched. Keep that folder and do not install
other clock modules or rewrite either Loader while HOC is active.

The patcher stages verified bytes and enables boot2 last. Failed setup rolls
back the HOC files. Reopening the patcher recovers an interrupted file switch.
If it reports a conflict, back up changed files and move them outside the boot
paths before retrying. Do not overwrite the originals. To restore your previous
tools, first leave HOC mode, power off and restore your own backups separately.

## Tuning import

**Tuning import is experimental in v0.3.44.** Version
0.3.43 keeps clock profiles and parks the old Loader, but starts with the
bundled tuning. If your old Loader prevents boot, keep the working SD intact.
On a spare emuMMC card, place a copy at `/switch/openpak/hoc-import.kip`
outside the boot paths. Start with standard OpenPak on official Atmosphère
1.12.3 and confirm it boots before trying HOC.

When enabling HOC, the patcher checks the offline copy first, then
`/atmosphere/kips/hoc.kip`, then the parked `hoc.kip.original`. If HOC is
already active, switch to standard OpenPak and reboot first. Review the
source and the counts of settings that differ from the bundled defaults.
Press **Y** to import, **X** to use bundled settings or **B** to cancel.

Supported sources include the original Horizon-OC 2.5.0, 2.5.1, 2.6.0-rel,
2.6.1 and 2.6.2 release binaries with changes confined to the supported
RAM timings, latencies, voltages, CPU/GPU undervolts, clocks and modes.
Custom builds, edits to SoC voltage tables or fine-tuning fields, and values
outside the import limits can prevent import. The patcher keeps the original
file. A successful preview cannot predict boot or stability on your hardware.

The OpenPak 2.6.2 and earlier OpenPak 2.6.1.3 combined Loaders are also recognized. Only little-endian
CUST words 3 through 105 transfer, including 27 Erista and 24 Mariko GPU
voltage entries. All other bytes come from the pinned bundled Loader. The
import journal adds a SHA-256 digest of the result to the original one-byte
file mask. Both installed copies must match that digest and the bundled
immutable bytes. Disable imported tuning before downgrading the patcher.

To exercise upstream fixtures, set `HOC_RELEASE_DIR` to a directory containing
the five unpacked release Loaders named by tag (for example `2.6.0-rel.kip`)
and run `make test` with the official package3 available.

If the console fails to boot, power off and use a PC to back up the card. Move
the managed clock module and flag, both Loader copies and any other conflicting
clock modules off the card. The private wildcard can stay empty. Boot the
standard OpenPak entry and reselect **OpenPak** to clear the managed state.

## Build and check

Use Linux with devkitA64 r30 (GCC 16.1), devkitPro tools including hactool,
a host C++17 compiler, Python 3, OpenSSL development headers, Git, curl,
GNU make, tar, sha256sum and flock. Use a fresh absolute build directory on
a filesystem with several GiB free. The script stages libnx locally and checks
all four source archives (Atmosphère 1.12.3, Horizon-OC 2.6.2 `2.6.0` branch,
sys-clk-hoc 2.6.1.3 and libnx) against pinned hashes. The upstream Atmosphère build
may print Git metadata errors for source archives. We supply the revision to make.

```sh
export TMPDIR=/absolute/path/to/build-scratch
work="$TMPDIR/hoc-test"
tools/build-hoc-loader.sh "$work"
(cd "$work/result" && sha256sum -c SHA256SUMS)
python3 tools/test-system.py --hoc-loader "$work/result/hoc.kip" \
    --package3 /path/to/official/atmosphere/package3
```

The build checks the uncompressed KIP layout, verifies that `hoc_hookpayload`
fits the HOS 23.x `pcv` `.text` cave (`<= 0x3c` bytes), and runs the pinned
sys-clk-hoc reader against the result. The host test checks detection and removal in a
temporary SD tree. These checks cannot establish runtime compatibility.
The output is a GPLv2 Loader. Retain the source archives, build instructions,
OpenPak patch and upstream licences with any test distribution.

## Console acceptance

On both Erista and Mariko, record the firmware and Atmosphère build. Check the
standard setup first, cancel the HOC prompt, then enable and reboot into the
regular emuMMC entry. Verify the patcher and an OpenPak eShop title launch,
clock reporting, suspend and resume, cold boot, reapplication and both exit
paths. Stop at any instability. Check that backups and profiles survive.
