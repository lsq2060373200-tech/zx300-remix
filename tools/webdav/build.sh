set -eu
python3 -c 'print("static const unsigned char ui[]={"+",".join(map(str,open("index.html","rb").read()))+"};")' >ui.h
cc=/opt/zx300-toolchain/bin/zx300-gcc
flags="-mcpu=cortex-a7 -mfpu=neon -mfloat-abi=hard -marm"
if [ "${1:-}" = test ]; then cc=gcc;flags="-DLOCAL_TEST";fi
"$cc" $flags -std=gnu11 -Os -D_FILE_OFFSET_BITS=64 -Wno-error=date-time -DUSE_STACK_SIZE=524288 -DNO_SSL -DNO_CGI -I. -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,noexecstack -s main.c civetweb.c -lpthread -ldl -lrt -lm -o zxdav
"$cc" $flags -std=gnu11 -Os -D_FILE_OFFSET_BITS=64 -Wno-error=date-time -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,noexecstack -s wifi-save.c -o zxwifi-save
if [ "${1:-}" = test ];then exit;fi
readelf -h zxdav |grep 'Machine:.*ARM'
readelf -l zxdav |grep /lib/ld-linux-armhf.so.3
readelf -d zxdav |grep NEEDED
python3 - <<'PY'
import re,subprocess
s=subprocess.check_output(['readelf','-V','zxdav']).decode()
if any(tuple(map(int,v.split('.')))>(2,23) for v in re.findall(r'GLIBC_(\d+(?:\.\d+)+)',s)):raise SystemExit('GLIBC too recent')
PY
