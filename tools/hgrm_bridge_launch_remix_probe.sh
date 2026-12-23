#!/system/bin/sh
# Fail-safe Home launcher with a per-boot bridge health check.
# - previous healthy bridge boot -> load bridge again
# - previous attempt did not become healthy -> permanent fallback for this enablement
G=/data/player-bridge-guard
E="$G/enabled"
A="$G/attempted"
F="$G/failed"
H="$G/healthy"
L="$G/launch.log"
# Battery percentage overlay in the stock status bar reads battery sysfs.
export QML_XHR_ALLOW_FILE_READ=1
if [ -d "$G" ] && [ -f "$E" ] && [ ! -f "$F" ]; then
    if [ -f "$A" ] && [ ! -f "$H" ]; then
        : > "$F"
        echo "fallback: previous bridge boot did not become healthy" >> "$L"
    else
        /system/xbin/busybox rm -f "$H" 2>/dev/null
        : > "$A"
        echo "attempt: loading libzx300_player_bridge.so + libremix_qml_probe.so" >> "$L"
        export LD_PRELOAD=/system/vendor/rockbox-zx300/libzx300_player_bridge.so:/system/vendor/rockbox-zx300/libremix_qml_probe.so
    fi
fi
exec /system/vendor/sony/bin/HgrmMediaPlayerApp "$@"
