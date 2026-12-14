# OpenPak + HOC

Switch Patcher v0.3.43 includes an optional Horizon-OC mode. **Physical testing is
pending.** Use a dedicated emuMMC test card, a working recovery card and complete
backups of NAND, PRODINFO, emuMMC and SD contents. Defaults can change clocks
without a profile. [Horizon-OC warns about storage corruption](https://github.com/ppkantorski/Horizon-OC/tree/2.6.1.3).

## Choosing a mode

- **OpenPak** installs the standard OpenPak setup.
- **OpenPak + HOC** runs the same setup with the combined Loader and sys-clk-hoc.
  Boot emuMMC, select the row with **A**, then press **Y** to accept the first-use
  warning or **B** to cancel. Acceptance is saved after a successful install.
- **Nintendo** removes OpenPak network and boot changes.

Both other modes remove patcher-managed HOC components. Accept the reboot and
use your normal hekate launch entry. The first-install **More configs** entries
do not select the HOC Loader. Remove HOC before updating Atmosphère or switching
cards. External KIPs and sysmodules can affect other boot entries on the same SD.

## Files and recovery

The patcher verifies the corrected Atmosphère 1.12.3 package and its bundled
assets before activating HOC. It places the uncompressed Loader at
`/atmosphere/kips/hoc.kip` for fusee and the sys-clk-hoc reader. Hekate
[loads overrides after pkg3 or fss0](https://github.com/CTCaer/hekate/blob/v6.5.6/README.md).
The patcher adds `kip1=switch/openpak/system/hoc/boot/*` after each eligible emuMMC package
line for an identical private copy. This keeps other KIPs out of that wildcard.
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

If the console fails to boot, power off and use a PC to back up the card. Move
the managed clock module and flag, both Loader copies and any other conflicting
clock modules off the card. The private wildcard can stay empty. Boot the
standard OpenPak entry and reselect **OpenPak** to clear the managed state.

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

## Console acceptance

On both Erista and Mariko, record the firmware and Atmosphère build. Check the
standard setup first, cancel the HOC prompt, then enable and reboot into the
regular emuMMC entry. Verify the patcher and an OpenPak eShop title launch,
clock reporting, suspend and resume, cold boot, reapplication and both exit
paths. Stop at any instability. Check that backups and profiles survive.
