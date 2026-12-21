#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
out="${NATIVE_CLOUD_OUT:-$root/build/sony-cloud-r31}"
cc=/opt/zx300-toolchain/bin/zx300-gcc
no_wili=${ZX300_NO_WILIWILI:-0}
export ZX300_NO_WILIWILI="$no_wili"
cflag=""
uiarg=""
if [ "$no_wili" = 1 ]; then cflag="-DZX300_NO_WILIWILI"; uiarg="--no-wili"; fi
mkdir -p "$out"
sh "$root/tools/native-cloud/build_launcher.sh" "$cc" "$out" \
    "$root/build/pan-r22/cjson-1.7.19" "$root/sources/astrapod/apps-ipod/ui"
# R25.7 no_std PCM transport. The target must be installed with rustup.
target=armv7-unknown-linux-gnueabihf
pcm="$out/libpcm_rust.a"
command -v rustc >/dev/null || { echo "R257_NEEDS_RUST: install rustc and target $target" >&2; exit 1; }
rustc --print target-libdir --target "$target" >/dev/null
rustc --target "$target" -C panic=abort -C opt-level=3 -C codegen-units=1 \
    -C force-unwind-tables=no --edition=2021 --crate-type staticlib \
    "$root/tools/native-cloud/pcm.rs" -o "$pcm"
"$cc" -std=c11 -O2 -Wall -Wextra -Wno-misleading-indentation $cflag -I/opt/zx300-toolchain/alsa/usr/include "$root/tools/native-cloud/player.c" "$pcm" -L/opt/zx300-toolchain/alsa/usr/lib -lasound -ldl -lm -lpthread -lrt -o "$out/cloud-player"
python3 "$root/tools/build_sony_cloud_script.py" $uiarg --output "$out/sony-cloud-body.js"
"$cc" -std=c11 -Os -Wall -Wextra -Werror "$root/tools/native-cloud/sony_db_scan.c" -ldl -lpthread -o "$out/sony-db-scan"
/opt/zx300-toolchain/bin/zx300-strip "$out/sony-db-scan"
