#!/bin/sh
# Only executable pages and disposable state are copied into RAM.
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
STATE=/data/rockbox-zx300
ROOT=/tmp/zx300-ui
LOCK=/tmp/zx300-launch-session
LIBRARY=/contents/.astrapod-zx300
# The local full AstraPod payload is larger than the stock 32M /tmp.
$B mount -o remount,size=96M /tmp 2>/dev/null || true
# Walkman One may export internal storage; only reconfigure USB when it is
# actually unmounted.
if ! $B grep -q " /contents vfat " /proc/mounts; then
    /bin/setprop sys.sony.config adb 2>/dev/null || true
    i=0
    while test "$i" -lt 20; do
        $B grep -q " /contents vfat " /proc/mounts && break
        $B sleep 1
        i=$((i+1))
    done
fi
$B mkdir "$LOCK" 2>/dev/null || exit 1
trap '$B rmdir "$LOCK" 2>/dev/null || true' EXIT
test ! -e "$ROOT" || exit 1
test ! -e /contents/ROCKBOX_DISABLE || exit 1
$B grep -q " /contents vfat " /proc/mounts || exit 1
# Do not take over an active Sony PCM stream.
for status in /proc/asound/card0/pcm*p/sub0/status; do
    test "$(cat "$status")" = closed || exit 1
done
$B mkdir -p "$STATE" "$ROOT"
$B chmod 700 "$STATE"
$B tar xzf "$BASE/payload.tar.gz" -C "$ROOT"
# Indexes, artwork caches and listening history must survive the RAM session.
$B mkdir -p "$LIBRARY/library" "$LIBRARY/logs"
for directory in library logs; do
    test ! -e "$ROOT/root/.rockbox/$directory"
    $B ln -s "$LIBRARY/$directory" "$ROOT/root/.rockbox/$directory"
done
$B ln -s /system/usr "$ROOT/root/usr"
# This link exposes music to the file browser without copying it into RAM.
test ! -d /contents/MUSIC || $B ln -s /contents/MUSIC "$ROOT/root/Music"
for file in config.cfg .resume.cfg zx300-output.txt; do
    test ! -f "$STATE/$file" || $B cp "$STATE/$file" "$ROOT/root/.rockbox/$file"
done
# A Sony desktop launch enters only the cloud app and returns to Sony on Back.
case "${1:-}" in --cloud) export ZX300_CLOUD_ONLY=1;; '') ;; *) exit 2;; esac
SUP=
trap 'test -z "$SUP" || kill -15 "$SUP" 2>/dev/null || true' 1 2 15
"$BASE/supervisor" --interactive > "$STATE/last-supervisor.log" 2>&1 &
SUP=$!
echo "$SUP" > /tmp/zx300-launch-supervisor.pid
# Restore the user's last networking preference after starting AstraPod.
if test -f "$BASE/network/networkctl.sh"; then
    "$B" sh "$BASE/network/networkctl.sh" resume > "$STATE/network-resume.log" 2>&1 || true
fi
result=0
wait "$SUP" || result=$?
# If interrupted while waiting, wait again for restoration to complete.
if kill -0 "$SUP" 2>/dev/null; then wait "$SUP" || result=$?; fi
$B rm -f /tmp/zx300-launch-supervisor.pid
for file in config.cfg .resume.cfg zx300-output.txt; do
    # AstraPod may leave its newer settings in the atomic-write file.
    src="$ROOT/root/.rockbox/$file"
    test ! -f "$src.new" || src="$src.new"
    if test -f "$src"; then
        $B cp "$src" "$STATE/$file.new"
        $B mv "$STATE/$file.new" "$STATE/$file"
    fi
done
test ! -f "$ROOT/rockbox.log" || $B cp "$ROOT/rockbox.log" "$STATE/last-rockbox.log"
if test "$result" -eq 75; then
    echo 'Child could not be reaped; retaining RAM files for recovery' >&2
    exit 75
fi
# The worker owns only this stream filename namespace, never user music.
for stream in "$LIBRARY"/cloud/stream-[0-9]*-[0-9]*.mp3; do
    test -f "$stream" || continue
    $B rm -f "$stream" "$stream.state" "$stream.state.next"
done
sony_route=
test ! -f "$ROOT/sony-request" || sony_route=$(cat "$ROOT/sony-request")
$B rm -rf "$ROOT"
if test -n "$sony_route"; then
    "$BASE/sony-handoff.sh" "$sony_route" > "$STATE/last-sony-handoff.log" 2>&1 || \
        echo 'Sony handoff failed; original interface remains available' >> "$STATE/last-sony-handoff.log"
fi
exit "$result"
