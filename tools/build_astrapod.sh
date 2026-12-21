#!/bin/sh
# Linux build container; no installation or device access.
set -eu
project=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
stage=${ZX300_TOOLCHAIN_DIR:-/opt/zx300-toolchain}
source=${ZX300_SOURCE_DIR:-$project/sources/astrapod}
output=${ZX300_BUILD_DIR:-$project/build/astrapod-arm}
test -x "$stage/bin/zx300-gcc"
test -f "$source/apps-ipod/hosted/zx300.c"
cp "$project/resources/astrapod/zx300_output_route.h" "$source/firmware/export/zx300_output_route.h"
mkdir -p "$output"
cd "$output"
RB_ZX300_TEMP_TEST=1 RB_HAGOROMO_PREFIX="$stage/bin/zx300-" \
RB_HAGOROMO_ALSA="$stage/alsa/usr" \
    "$source/tools/configure" --target=sonynwzx300 --type=n --appsdir=apps-ipod
# Generated on the host with the upstream generator and HarmonyOS Sans.
cp "$project/resources/astrapod/about_art.h" "$output/about_art.h"
make -j2 V=1 VERSION=0.4.1-zx300-c3b1be7-r10
make zip V=1 VERSION=0.4.1-zx300-c3b1be7-r10
