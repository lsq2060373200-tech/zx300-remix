#!/bin/sh
# Start Remix from its own init service. Wampy is not used.
# Do not stop bootanimation here. The Walkman app stops it itself through
# libeaselcore once FullLoading reaches OpenInputContextPlugin.
/system/xbin/busybox mkdir -p /tmp/zx300-qml-ipc 2>/dev/null || true
/system/xbin/busybox chmod 777 /tmp/zx300-qml-ipc 2>/dev/null || true
/system/xbin/busybox mkdir -p /tmp/zx300-pan-r22 2>/dev/null || true
/system/xbin/busybox ln -sf /system/vendor/rockbox-zx300/network/ca.pem /tmp/zx300-pan-r22/ca.pem 2>/dev/null || true
if test -x /system/vendor/rockbox-zx300/network/state; then
    /system/vendor/rockbox-zx300/network/state init >/data/rockbox-zx300/state-init.log 2>&1 || true
fi
# Expose the SD card through WebDAV's /contents chroot.
(
    i=0
    while test "$i" -lt 90; do
        if /system/xbin/busybox grep -q ' /contents_ext ' /proc/mounts &&
           ! /system/xbin/busybox grep -q ' /contents/SDCARD ' /proc/mounts; then
            /system/xbin/busybox mkdir -p /contents/SDCARD 2>/dev/null &&
            /system/xbin/busybox mount -o bind /contents_ext /contents/SDCARD 2>/dev/null || true
        fi
        /system/xbin/busybox grep -q ' /contents/SDCARD ' /proc/mounts && break
        i=$((i+1)); /system/xbin/busybox sleep 1
    done
) >/data/rockbox-zx300/sd-bind.log 2>&1 &
if test -f /data/wifi-zx300/start-wifi.sh; then
    # A transient WMT failure must not disable Wi-Fi until a manual marker removal.
    /system/xbin/busybox rm -f /data/wifi-zx300/attempted 2>/dev/null || true
    /system/xbin/busybox sh /data/wifi-zx300/start-wifi.sh </dev/null >/data/wifi-zx300/boot.log 2>&1 &
fi
if test -f /data/rockbox-zx300/enabled && test ! -e /contents/ZX300_REMIX_DISABLE; then
    # Walkman One may export internal storage; only reconfigure USB when
    # /contents is actually unmounted.
    if ! /system/xbin/busybox grep -q " /contents vfat " /proc/mounts; then
        /bin/setprop sys.sony.config adb 2>/dev/null || true
        i=0
        while test "$i" -lt 20; do
            /system/xbin/busybox grep -q " /contents vfat " /proc/mounts && break
            /system/xbin/busybox sleep 1
            i=$((i+1))
        done
    fi
    # Reclaim NetEase cover, lyric, per-track metadata and orphan image
    # temp files on boot.  local_cover_install writes <id>.jpg.tmp.<pid>
    # before renaming to <id>.jpg; a killed writer leaves the temp behind.
    # Keep wave-listening.json (listening stats) and non-numeric/account JSON.
    # /contents is vfat mounted noatime, so a last-read TTL cannot be tracked
    # without extra writes on every cover access; a boot purge is exact.
    /system/xbin/busybox find /contents/.astrapod-zx300/cloud \
        -type f \( -name '*.jpg' -o -name '*.lrc' -o -name '[0-9]*.json' \
        -o -name '*.tmp.*' -o -name '*.tmp' \) \
        -delete 2>/dev/null || true
    /system/vendor/rockbox-zx300/launcher
    if test -f /data/rockbox-zx300/autostart &&
       test -f /system/vendor/rockbox-zx300/autostart.sh; then
        /system/xbin/busybox sh /system/vendor/rockbox-zx300/autostart.sh \
            </dev/null >/dev/null 2>&1 &
    fi
fi
exit 0
