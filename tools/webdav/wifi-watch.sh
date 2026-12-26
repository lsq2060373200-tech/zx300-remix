#!/system/xbin/busybox sh
# SPDX-License-Identifier: MIT
# Dedicated WebDAV WiFi watcher. Never opens the NetEase player session.
set -u
B=/system/xbin/busybox
N=/system/vendor/rockbox-zx300/network
F=/tmp/zxdav-root/.ZX300_DAV_WIFI
SCAN_REQ=/tmp/zxdav-root/.ZX300_DAV_WIFI_SCAN_REQ
SCAN_OUT=/tmp/zxdav-root/.ZX300_DAV_WIFI_SCAN_OUT
CONN_REQ=/tmp/zxdav-root/.ZX300_DAV_WIFI_CONNECT_REQ
CONN_OUT=/tmp/zxdav-root/.ZX300_DAV_WIFI_CONNECT_OUT
H=/tmp/zx-dav2/zxwifi-save
W=/data/wifi-zx300/wpa.conf
P=/data/rockbox-zx300/network/phone
I=/data/rockbox-zx300/network/phone-info
T=/tmp/zx-dav2
PID=/tmp/zx-dav2-wifi.pid
L="$T/wifi.log"
$B mkdir -p "$T" 2>/dev/null
if test -f /data/zx-dav2/zxwifi-save; then
    $B cp /data/zx-dav2/zxwifi-save "$H" 2>/dev/null
    $B chmod 700 "$H" 2>/dev/null
fi
if test -s "$PID"; then
    old=$($B cat "$PID" 2>/dev/null || true)
    if test -n "$old" && $B kill -0 "$old" 2>/dev/null; then exit 0; fi
fi
echo $$ > "$PID"
owned=0
fail=0
cleanup(){
    set +e
    if test "$owned" = 1; then echo zx300_webdav_wifi > /sys/power/wake_unlock 2>/dev/null; fi
    if test "$($B cat "$PID" 2>/dev/null || true)" = "$$"; then $B rm -f "$PID"; fi
}
trap cleanup EXIT
trap 'exit 0' INT TERM
stopctl(){
    old=$($B pidof wifictl.sh 2>/dev/null || true)
    if test -n "$old"; then $B kill $old 2>/dev/null || true; sleep 1; fi
}
ensure_conf(){
    if test ! -f "$W"; then
        printf 'ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\n' > "$W.tmp" 2>/dev/null
        $B mv -f "$W.tmp" "$W" 2>/dev/null
        $B chmod 600 "$W" 2>/dev/null
    fi
}
write_out(){
    printf '%s\n' "$2" > "$1.tmp" 2>/dev/null
    $B mv -f "$1.tmp" "$1" 2>/dev/null
    $B chmod 644 "$1" 2>/dev/null
}
do_scan(){
    stopctl
    ensure_conf
    rm -f "$SCAN_OUT" "$SCAN_REQ"
    if "$N/wifictl.sh" wifi-scan > "$SCAN_OUT.tmp" 2>/dev/null; then
        $B mv -f "$SCAN_OUT.tmp" "$SCAN_OUT"
        $B chmod 644 "$SCAN_OUT" 2>/dev/null
        echo "$($B date) scan ok" >> "$L"
    else
        write_out "$SCAN_OUT" "ERROR"
        echo "$($B date) scan failed" >> "$L"
    fi
}
restore_old(){
    if test "${had_w:-0}" = 1; then $B mv -f "$W.prev" "$W" 2>/dev/null; else $B rm -f "$W" 2>/dev/null; fi
    if test "${had_p:-0}" = 1; then $B mv -f "$P.prev" "$P" 2>/dev/null; else $B rm -f "$P" 2>/dev/null; fi
    if test "${had_i:-0}" = 1; then $B mv -f "$I.prev" "$I" 2>/dev/null; else $B rm -f "$I" 2>/dev/null; fi
}
do_connect(){
    stopctl
    rm -f "$CONN_OUT" "$W.prev" "$P.prev" "$I.prev"
    had_w=0; had_p=0; had_i=0
    if test -f "$W"; then $B cp "$W" "$W.prev" && had_w=1; fi
    if test -f "$P"; then $B cp "$P" "$P.prev" && had_p=1; fi
    if test -f "$I"; then $B cp "$I" "$I.prev" && had_i=1; fi
    if test -x "$H" && "$H" "$CONN_REQ" >> "$L" 2>&1; then
        $B rm -f "$CONN_REQ"
        if "$N/wifictl.sh" wifi-connect >> "$L" 2>&1; then
            $B rm -f "$W.prev" "$P.prev" "$I.prev"
            fail=0
            write_out "$CONN_OUT" "OK"
            echo "$($B date) connect ok" >> "$L"
        else
            restore_old
            fail=1
            write_out "$CONN_OUT" "FAIL"
            echo "$($B date) connect failed; previous config restored" >> "$L"
        fi
    else
        $B rm -f "$CONN_REQ"
        restore_old
        fail=1
        write_out "$CONN_OUT" "FAIL"
        echo "$($B date) connect rejected" >> "$L"
    fi
}
while :; do
    if test -e "$F"; then
        if test "$owned" = 0; then
            owned=1
            echo zx300_webdav_wifi > /sys/power/wake_lock 2>/dev/null
            echo "$($B date) wifi request" >> "$L"
        fi
        # ZX300 WiFi power-save stops answering host ARP until the device sends
        # traffic, which breaks WebDAV from the PC.  Keep the radio responsive
        # while the file-sharing page has requested WiFi.
        if test -x /tmp/wifi/iw; then
            /tmp/wifi/iw dev wlan0 set power_save off >/dev/null 2>&1
        fi
    fi
    if test -e "$CONN_REQ"; then
        do_connect
    elif test -e "$SCAN_REQ"; then
        do_scan
    elif test -e "$F"; then
        if test "$fail" = 0 && $B grep -q 'network=' "$W" 2>/dev/null && ! $B ifconfig wlan0 2>/dev/null | $B grep -q "inet addr:"; then
            if ! $B pidof wifictl.sh >/dev/null 2>&1; then
                "$N/wifictl.sh" wifi-connect >> "$L" 2>&1 &
            fi
        fi
    elif test "$owned" = 1; then
        stopctl
        if test -x /tmp/wifi/iw; then
            /tmp/wifi/iw dev wlan0 set power_save on >/dev/null 2>&1
        fi
        "$N/wifictl.sh" wifi-disconnect >> "$L" 2>&1
        owned=0; fail=0
        echo zx300_webdav_wifi > /sys/power/wake_unlock 2>/dev/null
        echo "$($B date) wifi released" >> "$L"
    fi
    sleep 2
done
