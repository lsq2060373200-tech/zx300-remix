#!/bin/sh
# Remix QML injection via the Remix-owned preloaded probe (no Wampy qeglfs).
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
# Private endpoint supplied by the launcher; never accept arbitrary JavaScript.
read port token < /tmp/zx300-cloud-endpoint
case "$port" in ''|*[!0-9]*) exit 2;; esac
case "$token" in ''|*[!0-9a-f]*) exit 2;; esac
test "${#token}" -eq 64 && test "$port" -ge 1024 && test "$port" -le 65535 || exit 2
$B mkdir /tmp/zx300-sony-dispatch.lock 2>/dev/null || exit 2
cleanup() {
    $B rm -f /tmp/js /tmp/zx300-qml-ipc/trigger /tmp/zx300-qml-ipc/result /tmp/zx300-qml-ipc/result.part
    $B rmdir /tmp/zx300-sony-dispatch.lock
}
if test -e /tmp/js; then $B rmdir /tmp/zx300-sony-dispatch.lock; exit 2; fi
trap cleanup EXIT
trap 'exit 1' 1 2 15
pid=$($B pidof HgrmMediaPlayerApp)
case "$pid" in ''|*[!0-9]*) exit 2;; esac
test -z "$($B pidof rockbox.sony)" || exit 2
$B grep -q libremix_qml_probe.so /proc/$pid/maps || exit 2
# The stock app finishes FullLoading, releases the boot animation, and then
# shows Home. Inject only after the InitialScreen->MusicPlayerTop transition so
# the boot/initial screen cannot be disturbed by the injection. Keep the old
# 35s fallback if logcat is unavailable or the transition marker is missing.
min_age=35
if /system/bin/logcat -d 2>/dev/null | $B grep -q 'InitialScreen.*MusicPlayerTop'; then
    min_age=5
fi
$B awk -v up="$($B cut -d. -f1 /proc/uptime)" -v min="$min_age" '{exit !(up-$22/100 >= min)}' /proc/$pid/stat || exit 2
tag=$($B date +%s)-$$
umask 077
printf '(function(){var launchUrl="http://127.0.0.1:%s/%s/open";var tag="%s"\n' "$port" "$token" "$tag" > /tmp/js
cat "$BASE/sony-cloud-body.js" >> /tmp/js
printf '\n})()\n' >> /tmp/js
$B chmod 644 /tmp/js
$B mkdir -p /tmp/zx300-qml-ipc
$B chmod 777 /tmp/zx300-qml-ipc
$B rm -f /tmp/zx300-qml-ipc/trigger /tmp/zx300-qml-ipc/result /tmp/zx300-qml-ipc/result.part
: > /tmp/zx300-qml-ipc/trigger
$B chmod 644 /tmp/zx300-qml-ipc/trigger
n=0
until test -s /tmp/zx300-qml-ipc/result && $B grep -q "ZX300_CLOUD_READY_$tag" /tmp/zx300-qml-ipc/result; do
    n=$((n+1)); test "$n" -le 400 || exit 3
    $B usleep 50000
done
