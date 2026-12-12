// SPDX-License-Identifier: AGPL-3.0-only
// Written by tools/build-fetchd.sh; do not edit by hand. system.c refuses to install a
// romfs:/system/openpak-fetchd.nsp whose sha256 is not this one, and tools/test-system.py fails
// when the two disagree, so a binary swapped without the script cannot ship.
// SOURCE_SHA256 is over openpak-fetchd's Makefile, main.json and source/*.{c,h}.
#define OPENPAK_FETCHD_SHA256 "81ee0152c35af68b1d92fb248914669855a26ca0cbf75d1665ab1c2ee8e00dfb"
#define OPENPAK_FETCHD_SOURCE_SHA256 "bf2579353ca0a549fed4a32558a605c94f84f8b01f3848c092119eff8ae3b8b5"
