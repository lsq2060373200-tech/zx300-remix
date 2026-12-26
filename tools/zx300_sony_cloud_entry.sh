#!/bin/sh
# Remix QML injection via the Remix-owned preloaded probe (no Wampy qeglfs).
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
# Re-bind a late-inserted SD card into the WebDAV chroot.
if $B grep -q ' /contents_ext ' /proc/mounts &&
   ! $B grep -q ' /contents/SDCARD ' /proc/mounts; then
    $B mkdir -p /contents/SDCARD 2>/dev/null
    $B mount -o bind /contents_ext /contents/SDCARD >/dev/null 2>&1 || true
fi
# Keep the WebDAV local control port available while LAN sharing stays OFF.
if test ! -e /contents/ZX300_DAV_DISABLE && test -f /data/zx-dav2/zxdav && test -s /data/zx-dav2/key && ! $B pidof zxdav >/dev/null 2>&1; then
    ( set -e
      t=/tmp/zx-dav2
      test ! -L "$t"
      umask 077
      $B mkdir -p "$t"
      $B chmod 700 "$t"
      $B cp /data/zx-dav2/zxdav "$t/zxdav.new"
      $B chmod 700 "$t/zxdav.new"
      $B mv -f "$t/zxdav.new" "$t/zxdav"
      $B setsid "$t/zxdav" < /data/zx-dav2/key > "$t/log" 2>&1 &
    ) >/dev/null 2>&1 || true
fi
# Dedicated WebDAV WiFi watcher (connects only while the file page requests it).
# Replace any instance left by an earlier injection so the latest script is used.
w=$($B ps 2>/dev/null | $B grep 'sh /data/zx-dav2/wifi-watch.sh' | $B grep -v grep | $B awk '{print $1}')
for p in $w; do $B kill "$p" 2>/dev/null || true; done
$B rm -f /tmp/zx-dav2-wifi.pid
if test ! -e /contents/ZX300_DAV_DISABLE && test -f /data/zx-dav2/wifi-watch.sh; then
    $B setsid $B sh /data/zx-dav2/wifi-watch.sh >/tmp/zx-dav2-wifi-boot.log 2>&1 &
fi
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
$B awk -v up="$($B cut -d. -f1 /proc/uptime)" '{exit !(up-$22/100 >= 35)}' /proc/$pid/stat || exit 2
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
