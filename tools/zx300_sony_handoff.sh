#!/bin/sh
# Version-gated transient dispatch via the Remix QML probe.
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
IPC=/tmp/zx300-qml-ipc
case "${1:-}" in ''|*[!0-9]*) exit 2;; esac
test "$1" -le 35 || exit 2
$B mkdir /tmp/zx300-sony-dispatch.lock 2>/dev/null || exit 2
cleanup() {
    $B rm -f /tmp/js "$IPC/trigger" "$IPC/result" "$IPC/result.part"
    $B rmdir /tmp/zx300-sony-dispatch.lock
}
# Do not overwrite a diagnostic file owned by another session.
if test -e /tmp/js; then $B rmdir /tmp/zx300-sony-dispatch.lock; exit 2; fi
trap cleanup EXIT
trap 'exit 1' 1 2 15
pid=$($B pidof HgrmMediaPlayerApp)
case "$pid" in ''|*[!0-9]*) exit 2;; esac
test -z "$($B pidof rockbox.sony)" || exit 2
$B grep -q libremix_qml_probe.so /proc/$pid/maps || exit 2
tag=$($B date +%s)-$$
umask 077
# Fixed source generated from our QML; route is a checked numeric identifier.
printf '(function(){var route=%s;var tag="%s";\n' "$1" "$tag" > /tmp/js
cat "$BASE/sony-classic-body.js" >> /tmp/js
printf '\n})()\n' >> /tmp/js
$B chmod 644 /tmp/js
$B mkdir -p "$IPC"
$B chmod 777 "$IPC"
$B rm -f "$IPC/trigger" "$IPC/result" "$IPC/result.part"
: > "$IPC/trigger"
$B chmod 644 "$IPC/trigger"
n=0
until test -s "$IPC/result" && $B grep -q "ZX300_SONY_STARTED_$tag" "$IPC/result"; do
    n=$((n+1)); test "$n" -le 400 || exit 3
    $B usleep 50000
done
