#!/bin/sh
# Start Remix from its own init service. Wampy is not used.
# The stock 480x200 icx_bootanimation has no normal-boot stop action on this
# image. Stop it at the earliest Remix boot point instead of leaving the wave
# over the UI while waiting for the Walkman app/bridge.
/system/xbin/busybox mkdir -p /tmp/zx300-qml-ipc 2>/dev/null || true
/system/xbin/busybox chmod 777 /tmp/zx300-qml-ipc 2>/dev/null || true
/system/xbin/busybox rm -f /tmp/zx300-qml-ipc/ui-ready 2>/dev/null || true
/bin/setprop ctl.stop bootanimation 2>/dev/null || true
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
    /system/vendor/rockbox-zx300/launcher
    if test -f /data/rockbox-zx300/autostart &&
       test -f /system/vendor/rockbox-zx300/autostart.sh; then
        /system/xbin/busybox sh /system/vendor/rockbox-zx300/autostart.sh \
            </dev/null >/dev/null 2>&1 &
    fi
fi
exit 0
