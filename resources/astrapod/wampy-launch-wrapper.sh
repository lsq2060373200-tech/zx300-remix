#!/bin/sh
# Preserve Wampy; keep manual launch/return and optionally start AstraPod.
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
    /system/vendor/rockbox-zx300/launcher
    if test -f /data/rockbox-zx300/autostart &&
       test -f /system/vendor/rockbox-zx300/autostart.sh; then
        /system/xbin/busybox sh /system/vendor/rockbox-zx300/autostart.sh \
            </dev/null >/dev/null 2>&1 &
    fi
fi
exec /system/vendor/unknown321/bin/wampy.zx300-original "$@"
