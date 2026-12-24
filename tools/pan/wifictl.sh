#!/system/bin/sh
# WiFi control verbs used by the native cloud service.
# The native service calls: wifictl.sh <verb> <arg>
set -u
B=/system/xbin/busybox
D=/data/wifi-zx300
T=/tmp/wifi
R=/tmp/cinder-wifi
S=/tmp/zx300-pan-r22
export PATH=/system/xbin:/system/bin:$PATH

$B mkdir -p "$T" "$R" "$S"
chmod 700 "$R"
for f in wpa_supplicant wpa_cli iw dhcp.sh; do
    if [ ! -x "$T/$f" ]; then $B cp "$D/$f" "$T/$f"; chmod 755 "$T/$f"; fi
done

status() {
    printf '%s\n' "$1" > "$S/status.new"
    $B mv "$S/status.new" "$S/status"
}
stop_dhcp() {
    if [ -f "$R/udhcpc.pid" ]; then
        pid=$($B cat "$R/udhcpc.pid" 2>/dev/null)
        [ -n "$pid" ] && kill "$pid" 2>/dev/null
    fi
}
ensure_wpa() {
    if [ ! -S "$R/ctrl/wlan0" ]; then
        [ -f "$D/wpa.conf" ] || { echo "no wpa.conf"; status failed; return 1; }
        "$T/wpa_supplicant" -B -D nl80211 -i wlan0 -c "$D/wpa.conf" >/dev/null 2>&1
        sleep 1
    fi
}

case "${1:-}" in
wifi-scan)
    ensure_wpa || exit 1
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 scan >/dev/null 2>&1
    sleep 2
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 scan_results
    ;;
wifi-connect)
    if [ ! -f "$D/wpa.conf" ]; then echo "no wpa.conf"; status failed; exit 1; fi
    status connecting
    stop_dhcp
    $B killall wpa_supplicant >/dev/null 2>&1
    sleep 1
    $B ifconfig wlan0 up
    "$T/wpa_supplicant" -B -D nl80211 -i wlan0 -c "$D/wpa.conf" >/dev/null 2>&1
    ok=0
    i=0
    while [ $i -lt 60 ]; do
        out=$("$T/wpa_cli" -p "$R/ctrl" -i wlan0 status 2>/dev/null)
        case "$out" in
            *wpa_state=COMPLETED*) ok=1; break;;
        esac
        sleep 1
        i=$((i + 1))
    done
    if [ $ok -ne 1 ]; then
        echo "association_failed"
        status failed
        exit 1
    fi
    status dhcp
    WIFI_RUN="$R" "$B" udhcpc -i wlan0 -b -p "$R/udhcpc.pid" -t 8 -s "$T/dhcp.sh" >/dev/null 2>&1
    ok=0
    i=0
    while [ $i -lt 20 ]; do
        out=$($B ifconfig wlan0 2>/dev/null)
        case "$out" in
            *"inet addr:"*) ok=1; break;;
        esac
        sleep 1
        i=$((i + 1))
    done
    if [ $ok -ne 1 ]; then
        echo "dhcp_failed"
        status failed
        exit 1
    fi
    dns=$($B cat "$R/dns" 2>/dev/null)
    set -- $dns
    if [ -n "${1:-}" ] && [ -x /system/bin/setprop ]; then
        /system/bin/setprop net.dns1 "$1"
    fi
    "$T/iw" dev wlan0 set power_save on >/dev/null 2>&1
    status connected
    echo "connected"
    ;;
wifi-resume)
    if [ ! -f "$D/wpa.conf" ]; then echo "no wpa.conf"; status failed; exit 1; fi
    status connecting
    $B ifconfig wlan0 up
    if [ -S "$R/ctrl/wlan0" ]; then
        "$T/wpa_cli" -p "$R/ctrl" -i wlan0 enable_network 0 >/dev/null 2>&1
        "$T/wpa_cli" -p "$R/ctrl" -i wlan0 reconnect >/dev/null 2>&1
    else
        "$T/wpa_supplicant" -B -D nl80211 -i wlan0 -c "$D/wpa.conf" >/dev/null 2>&1
        sleep 1
    fi
    ok=0
    i=0
    while [ $i -lt 30 ]; do
        out=$("$T/wpa_cli" -p "$R/ctrl" -i wlan0 status 2>/dev/null)
        case "$out" in
            *wpa_state=COMPLETED*) ok=1; break;;
        esac
        sleep 1
        i=$((i + 1))
    done
    if [ $ok -ne 1 ]; then
        echo "resume_association_failed"
        status failed
        exit 1
    fi
    stop_dhcp
    status dhcp
    $B ifconfig wlan0 0.0.0.0 >/dev/null 2>&1
    WIFI_RUN="$R" "$B" udhcpc -i wlan0 -b -p "$R/udhcpc.pid" -t 8 -s "$T/dhcp.sh" >/dev/null 2>&1
    ok=0
    i=0
    while [ $i -lt 20 ]; do
        out=$($B ifconfig wlan0 2>/dev/null)
        case "$out" in
            *"inet addr:"*) ok=1; break;;
        esac
        sleep 1
        i=$((i + 1))
    done
    if [ $ok -ne 1 ]; then
        echo "resume_dhcp_failed"
        status failed
        exit 1
    fi
    dns=$($B cat "$R/dns" 2>/dev/null)
    set -- $dns
    if [ -n "${1:-}" ] && [ -x /system/bin/setprop ]; then
        /system/bin/setprop net.dns1 "$1"
    fi
    "$T/iw" dev wlan0 set power_save on >/dev/null 2>&1
    status connected
    echo "connected"
    ;;
wifi-disconnect)
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 disable_network 0 >/dev/null 2>&1
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 disconnect >/dev/null 2>&1
    stop_dhcp
    $B ifconfig wlan0 0.0.0.0 >/dev/null 2>&1
    status disconnected
    echo disconnected
    ;;
wifi-forget)
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 disable_network 0 >/dev/null 2>&1
    "$T/wpa_cli" -p "$R/ctrl" -i wlan0 disconnect >/dev/null 2>&1
    stop_dhcp
    $B rm /data/rockbox-zx300/network/phone 2>/dev/null
    $B rm /data/rockbox-zx300/network/phone-info 2>/dev/null
    printf 'ctrl_interface=/tmp/cinder-wifi/ctrl\nupdate_config=1\n' > "$D/wpa.conf.new"
    $B mv "$D/wpa.conf.new" "$D/wpa.conf"
    chmod 600 "$D/wpa.conf"
    $B killall wpa_supplicant >/dev/null 2>&1
    sleep 1
    $B ifconfig wlan0 up
    "$T/wpa_supplicant" -B -D nl80211 -i wlan0 -c "$D/wpa.conf" >/dev/null 2>&1
    status disconnected
    echo forgotten
    ;;
*)
    echo "unknown wifi verb"
    exit 2
    ;;
esac
