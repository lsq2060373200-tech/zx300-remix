#!/bin/sh
# Linux only. Rebuild native programs and the bridge protocol helper.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
out=${FIRST_NATIVE_OUT:-$root/build/first-install/native}
deps=${ZX300_DEPS:-/work/build/pan-r22}
cc=/opt/zx300-toolchain/bin/zx300-gcc
cxx=/opt/zx300-toolchain/bin/zx300-g++
alsa=/opt/zx300-toolchain/alsa/usr
mkdir -p "$out"
CFLAGS="-std=c11 -O2 -Wall -Wextra -Wno-misleading-indentation"
sh "$root/tools/native-cloud/build_launcher.sh" "$cc" "$out" \
    "$deps/cjson-1.7.19" "$root/sources/astrapod/apps-ipod/ui"
: "${SONY_SYSROOT:?set SONY_SYSROOT to the target C++ sysroot}"
: "${SONY_LIBS:?set SONY_LIBS to the target Sony/C++ library directory}"
"$cxx" -std=c++17 -O2 -I"$root/tools/native-cloud" -I"$root/tools/player-bridge" \
    -I"$alsa/include" "$root/tools/player-bridge/bridge_player.cpp" \
    -L"$alsa/lib" -L"$SONY_SYSROOT" -L"$SONY_LIBS" \
    -lasound -lc++ -lcxxrt -lpthread -ldl \
    -Wl,-rpath,/system/vendor/sony/lib:/system/lib -o "$out/cloud-player"
/opt/zx300-toolchain/bin/zx300-strip "$out/cloud-player"
"$cc" $CFLAGS "$root/tools/zx300_ui_supervisor.c" -lm -lrt -o "$out/supervisor"
"$cc" $CFLAGS "$root/tools/network_state.c" -o "$out/state"
"$cc" $CFLAGS -DZX300_DISPLAY_LIBRARY='"/system/vendor/sony/lib/libzx300_display_r7.so"' "$root/tools/zx300_native_ui.c" -o "$out/ZX300NativeUI"
"$cc" $CFLAGS -fPIC -shared "$root/tools/zx300_native_pacing.c" -ldl -lpthread -o "$out/libzx300_pacing.so"
"$cc" $CFLAGS -fPIC -shared -DEGL_NO_X11 -I"$out/egl-headers" -I"$root/tools/display/egl-headers" "$root/tools/display/sony-display.c" -ldl -lpthread -o "$out/libzx300_display_r7.so"
echo 'Native programs and bridge helper built.'

# Validate downloads with the same Rust archive the launcher uses for serving.
set --
if [ "${ZX300_RUST_LITE:-1}" = 1 ]; then
    set -- -DZX300_RUST_LITE -static-libgcc -Wl,--gc-sections \
        "$out/rust-lite/eh_abort.o" "$out/rust-lite/libpolicy.a"
fi
"$cc" -std=c11 -Os -Wall -Wextra -Werror -I"$deps/https-arm/include" -I"$deps/cjson-1.7.19" \
    "$root/tools/pan/cloud_music.c" "$deps/cjson-1.7.19/cJSON.c" "$@" \
    -L"$deps/https-arm/lib" -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -pthread -lm -o "$out/cloud-music"
