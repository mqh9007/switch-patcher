#!/usr/bin/env bash
# Build a standalone experimental override. Never modify package3, romfs or an SD.
set -euo pipefail
[[ $# == 1 && $1 = /* && ! -e $1 && ! -L $1 ]] || {
    echo 'Usage: build-hoc-loader.sh /absolute/path/to/new-build-directory' >&2
    exit 2
}
tools=$(cd "$(dirname "$0")" && pwd)
mkdir "$1"
cd "$1"
export TMPDIR=$PWD
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export DEVKITA64=$DEVKITPRO/devkitA64 PATH=$DEVKITPRO/tools/bin:$PATH
"$DEVKITA64/bin/aarch64-none-elf-gcc" -dumpfullversion | grep -q '^16\.1\.'
exec 9>/tmp/openpak-build.lock
flock 9

fetch_source() {
    local repo=$1 rev=$2 digest=$3 dest=$4
    curl -fsSL --retry 3 "https://codeload.github.com/$repo/tar.gz/$rev" -o "$dest.tgz"
    echo "$digest  $dest.tgz" | sha256sum -c -
    mkdir "$dest"
    tar -xzf "$dest.tgz" --strip-components=1 -C "$dest"
}

ams=5a18bc2f00f87a53d229c65d8060e29eeff40b17
fetch_source Atmosphere-NX/Atmosphere "$ams" 90a5c552f55647b2de4e929211cf0987610e7c6bb1f0ef53460397005ad5bc66 ams
# Use the released Horizon-OC 2.6.2 Loader (2.6.0 branch, ams_ver 1.12.3, KIP_VERSION 262),
# not ppkantorski/Horizon-OC's main-branch fork (unreleased 3.0.0 Loader).
fetch_source Horizon-OC/Horizon-OC a8e50a2728a80027fe1f29d04c76b7b4acbe4219 b4e766badb1f22871c33774441e1d9892f8a1db1932dfb225debe273bf91d54c hoc
fetch_source ppkantorski/Horizon-OC 2.6.1.3 f0baf3dab403c862dd4e2306e8c7c18220e7d6240753576e8a2b3006101bd342 clk
fetch_source switchbrew/libnx 20cbcfd9 4d18ec655597e83770f5e8eb2d6fbe926ed788bc97db5366d5b041c2b25ea2ff nx

# Stage the same libnx as the standard 1.12.3 build without a system install.
make -C nx/nx -j"${JOBS:-4}" install DESTDIR="$PWD/sdk"
ln -s "$DEVKITPRO"/{devkitA64,devkitARM,tools,portlibs} "sdk$DEVKITPRO/"
export DEVKITPRO="$PWD/sdk$DEVKITPRO"

# HOC's loader.json includes its extra I/O mapping. Keep Atmosphere's makefiles
# and OpenPak's ldr_meta.cpp. The standard OpenPak package supplies fusee.
loader=stratosphere/loader
git -C ams apply --include="$loader/source/ldr_meta.cpp" "$tools/atmosphere-store-trust.patch"
grep -q 'is_openpak_store_title' "ams/$loader/source/ldr_meta.cpp"
cp -r "hoc/Source/Atmosphere/$loader/source/oc" "ams/$loader/source/"
cp "hoc/Source/Atmosphere/$loader/source/ldr_process_creation.cpp" "ams/$loader/source/"
cp "hoc/Source/Atmosphere/$loader/loader.json" "ams/$loader/"
make -C "ams/$loader" -j"${JOBS:-4}" ATMOSPHERE_GIT_BRANCH= \
    ATMOSPHERE_GIT_REVISION="-${ams:0:7}-dirty" ATMOSPHERE_GIT_HASH="${ams:0:17}"
mkdir empty-home
HOME="$PWD/empty-home" XDG_CONFIG_HOME="$PWD/empty-home" hactool -t kip1 "ams/$loader/out/nintendo_nx_arm64_armv8a/release/loader.kip" --uncompressed=candidate.bin
python3 "$tools/test-hoc-loader.py" candidate.bin clk/Source/sys-clk-hoc/sysmodule/src/kip.hpp "ams/$loader/out/nintendo_nx_arm64_armv8a/release/loader.elf"
mkdir result
mv candidate.bin result/hoc.kip
(cd result && sha256sum hoc.kip | tee SHA256SUMS)
