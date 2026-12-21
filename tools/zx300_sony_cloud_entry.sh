#!/bin/sh
# Version-gated transient dispatch. The original plugin file is never changed.
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
# Private endpoint supplied by the launcher; never accept arbitrary JavaScript.
read port token < /tmp/zx300-cloud-endpoint
case "$port" in ''|*[!0-9]*) exit 2;; esac
case "$token" in ''|*[!0-9a-f]*) exit 2;; esac
test "${#token}" -eq 64 && test "$port" -ge 1024 && test "$port" -le 65535 || exit 2
"$BASE/wiliwili-controller"
n=0;while test ! -s /tmp/zx300-wiliwili/endpoint;do n=$((n+1));test "$n" -lt 20 || exit 2;$B usleep 100000;done
read wport wtoken < /tmp/zx300-wiliwili/endpoint
case "$wport" in ''|*[!0-9]*) exit 2;; esac
case "$wtoken" in ''|*[!0-9a-f]*) exit 2;; esac
test "${#wtoken}" -eq 64 && test "$wport" -ge 1024 && test "$wport" -le 65535 || exit 2
$B mkdir /tmp/zx300-sony-dispatch.lock 2>/dev/null || exit 2
pid=
patched=0
cleanup() {
    if test "$patched" -eq 1; then "$BASE/sony-qt-probe-patch" "$pid" restore || true; fi
    $B rm -f /tmp/js
    $B rmdir /tmp/zx300-sony-dispatch.lock
}
# Do not overwrite a diagnostic file owned by another session.
if test -e /tmp/js; then $B rmdir /tmp/zx300-sony-dispatch.lock; exit 2; fi
trap cleanup EXIT
trap 'exit 1' 1 2 15
expected=d7aab403c763b7e90e137c4eef31087853bbe00464c0308b4aa8a8fe03cc83e6
actual=$($B sha256sum /system/vendor/sony/plugins/platforms/libqeglfs.so)
test "${actual%% *}" = "$expected" || exit 2
pid=$($B pidof HgrmMediaPlayerApp)
case "$pid" in ''|*[!0-9]*) exit 2;; esac
test -z "$($B pidof rockbox.sony)" || exit 2
# Do not patch the probe while Wampy is still finding the Sony window at startup.
# The launcher retries every 10 seconds; syscall clock ticks on this kernel = 100.
$B awk -v up="$($B cut -d. -f1 /proc/uptime)" '{exit !(up-$22/100 >= 35)}' /proc/$pid/stat || exit 2
tag=$($B date +%s)-$$
umask 077
# Fixed source generated from our QML; route is a checked numeric identifier.
# Local build: do not create a home entry for the uninstalled wiliwili app.
printf '(function(){var launchUrl="http://127.0.0.1:%s/%s/open";var tag="%s";var wiliUrl="";\n' "$port" "$token" "$tag" > /tmp/js
cat "$BASE/sony-cloud-body.js" >> /tmp/js
printf '\n})()\n' >> /tmp/js
$B chmod 644 /tmp/js
"$BASE/sony-qt-probe-patch" "$pid" apply
patched=1
# Independent watchdog also restores the code if this shell is killed.
( $B sleep 6; "$BASE/sony-qt-probe-patch" "$pid" restore >/dev/null 2>&1 || true ) &
watchdog=$!
"$BASE/sony-probe-send" || true
# A delayed IPC acknowledgement can time out despite successful Qt evaluation.
# Wait for this exact dispatch, while the independent restore watchdog is armed.
n=0
until logcat -d -v brief | $B grep -q "ZX300_CLOUD_READY_$tag"; do
    n=$((n+1)); test "$n" -le 30 || exit 3
    $B usleep 50000
done
"$BASE/sony-qt-probe-patch" "$pid" restore
patched=0
kill "$watchdog" 2>/dev/null || true
