#!/system/xbin/busybox sh
# Dedicated WebDAV WiFi watcher. Never opens the NetEase player session.
set -u
B=/system/xbin/busybox
N=/system/vendor/rockbox-zx300/network
F=/contents/.ZX300_DAV_WIFI
T=/tmp/zx-dav2
P=/tmp/zx-dav2-wifi.pid
L="$T/wifi.log"
$B mkdir -p "$T" 2>/dev/null
if test -s "$P"; then
    old=$($B cat "$P" 2>/dev/null || true)
    if test -n "$old" && $B kill -0 "$old" 2>/dev/null; then exit 0; fi
fi
echo $$ > "$P"
owned=0
cleanup(){
    set +e
    if test "$owned" = 1; then echo zx300_webdav_wifi > /sys/power/wake_unlock 2>/dev/null; fi
    $B rm -f "$P"
}
trap cleanup EXIT INT TERM
while :; do
    if test -e "$F"; then
        if test "$owned" = 0; then
            owned=1
            echo zx300_webdav_wifi > /sys/power/wake_lock 2>/dev/null
            echo "$($B date) wifi request" >> "$L"
        fi
        if ! $B ifconfig wlan0 2>/dev/null | $B grep -q "inet addr:"; then
            if ! $B pidof wifictl.sh >/dev/null 2>&1; then
                ( "$N/wifictl.sh" wifi-resume >> "$L" 2>&1 || "$N/wifictl.sh" wifi-connect >> "$L" 2>&1 ) &
            fi
        fi
    elif test "$owned" = 1; then
        owned=0
        old=$($B pidof wifictl.sh 2>/dev/null || true)
        if test -n "$old"; then $B kill $old 2>/dev/null || true; fi
        "$N/wifictl.sh" wifi-disconnect >> "$L" 2>&1
        echo zx300_webdav_wifi > /sys/power/wake_unlock 2>/dev/null
        echo "$($B date) wifi released" >> "$L"
    fi
    sleep 2
done
