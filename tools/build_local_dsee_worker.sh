#!/bin/sh
# Build the local-DSEE r20-worker against the device's libSoundServiceFw.
# Required:
#   ZX300_SONY_LIB_DIR  link directory containing libSoundServiceFw.so,
#                       libc++.so and libcxxrt.so (copy/symlink from the device)
# Optional:
#   ZX300_LIBCXX_INCLUDE  libc++ include directory
#   ZX300_CXX             C++ cross compiler (default: zx300-g++)
#   LOCAL_DSEE_OUT        output directory
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
out="${LOCAL_DSEE_OUT:-$root/build/local-dsee}"
cxx="${ZX300_CXX:-/opt/zx300-toolchain/bin/zx300-g++}"
libdir="${ZX300_SONY_LIB_DIR:?set ZX300_SONY_LIB_DIR to a directory containing the device Sony libraries}"
inc="${ZX300_LIBCXX_INCLUDE:-}"
mkdir -p "$out"
set -- -std=c++17 -O2
if [ -n "$inc" ]; then set -- "$@" -I"$inc"; fi
"$cxx" "$@" "$root/tools/native-cloud/r20-worker.cpp" \
    -L"$libdir" -lSoundServiceFw -lpstcore -lDmpConfig -lDmpFeature -lEffectCtrlDmp -lConfigurationService -lPlayerServiceClient -lc++ -lcxxrt \
    -Wl,--disable-new-dtags \
    -Wl,-rpath,/system/vendor/sony/lib:/system/lib:/lib:/system/vendor/unknown321/lib \
    -o "$out/r20-worker"
