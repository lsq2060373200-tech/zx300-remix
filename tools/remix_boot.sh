#!/bin/sh
# Start Remix from its own init service. Wampy is not used.
# Do not stop bootanimation here. The Walkman app stops it itself through
# libeaselcore once FullLoading reaches OpenInputContextPlugin.
/system/xbin/busybox mkdir -p /tmp/zx300-qml-ipc 2>/dev/null || true
/system/xbin/busybox chmod 777 /tmp/zx300-qml-ipc 2>/dev/null || true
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
    # Fast Boot (wlkmnstudio-style media-store gate): the patched scanner
    # skips the boot crawl unless /data/wlkmn_rescan exists. Arm the watcher
    # only after the boot mount wait above, and only set the marker after
    # /contents has been seen mounted and then removed for USB transfer.
    if /system/xbin/busybox mkdir /tmp/wlkmn_scanwatch.lock 2>/dev/null; then
        (
            echo $$ > /tmp/wlkmn_scanwatch.pid
            _seen=0
            while true; do
                if /system/xbin/busybox grep -q ' /contents ' /proc/mounts; then
                    _seen=1
                elif test "$_seen" = 1; then
                    echo 1 > /data/wlkmn_rescan
                fi
                /system/xbin/busybox sleep 1
            done
        ) </dev/null >/dev/null 2>&1 &
    fi
    /system/vendor/rockbox-zx300/launcher
    if test -f /data/rockbox-zx300/autostart &&
       test -f /system/vendor/rockbox-zx300/autostart.sh; then
        /system/xbin/busybox sh /system/vendor/rockbox-zx300/autostart.sh \
            </dev/null >/dev/null 2>&1 &
    fi
fi
exit 0
