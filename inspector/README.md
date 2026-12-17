# OpenPak SD Inspector (Beta)

Find **OpenPak SD Inspector (Beta)** under Tools in the OpenPak eShop. If you
cannot reach the shop, copy the [beta NRO](https://github.com/openpak/switch-patcher/releases/download/sd-inspector-0.1.0-beta/OpenPak-SD-Inspector.nro)
into the SD card's `switch` directory and launch it in hbmenu. This is separate
from Switch Patcher. The eShop launcher installs its own app files on first use.

Use **Up/Down** to read each result, **A** to scan again and **+** to exit.
**Fix** indicates a setup problem. **Review** can mean an intentional
customization. Back up files off the card and identify their owner before
changing them. Never delete backups. Follow the [recovery guide](https://docs.openpak.org/players/setup/switch-inspector/).

The scan is offline and read-only. It checks firmware, both package files, Hekate
entries and saved state, the certificate overlay, the first matching Loader KIP,
hosts blocks and profile filenames, and PRODINFO blanking configuration (sysMMC and emuMMC). It does
not verify the active boot entry, every DNS rule, network reachability or NAT.
The beta has been tested with simulated cards. Hardware validation is pending.

## Build and test

Run from the repository root with devkitA64 and libnx installed.

```sh
make -C inspector test
make -C inspector
```

The host tests use Python 3, a C compiler and OpenSSL. Set TMPDIR to a suitable
scratch directory. The NRO bundles only the public CA for offline comparison.
Recheck both package digests whenever the patcher changes its boot package.

For local release packaging, set PYTHONPATH to the hbstore-tools checkout and
HBSTORE_DATA to a build directory. Run `python3 inspector/package.py` after the
NRO build. It validates the NSP and prepares metadata without uploading.
The package name `openpak-sd-inspector` maps to title ID `01feb0e073dd5000`.
