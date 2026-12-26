#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
out="${NATIVE_CLOUD_OUT:-$root/build/sony-cloud-r31}"
cc=/opt/zx300-toolchain/bin/zx300-gcc
mkdir -p "$out"
sh "$root/tools/native-cloud/build_launcher.sh" "$cc" "$out" \
    "$root/build/pan-r22/cjson-1.7.19" "$root/sources/astrapod/apps-ipod/ui"
python3 "$root/tools/build_sony_cloud_script.py" --output "$out/sony-cloud-body.js"
"$cc" -std=c11 -Os -Wall -Wextra -Werror "$root/tools/native-cloud/sony_db_scan.c" -ldl -lpthread -o "$out/sony-db-scan"
/opt/zx300-toolchain/bin/zx300-strip "$out/sony-db-scan"
