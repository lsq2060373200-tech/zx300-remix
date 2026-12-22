#!/system/bin/sh
# One-shot Wi-Fi bring-up for ZX300A, using the Cinder NW-A50 Wi-Fi modules.
# Started in the background by remix-boot.sh (or a legacy Wampy boot wrapper);
# logs to /data/wifi-zx300/boot.log. Requires the Cinder module/userland files
# described in docs/CURRENT_INSTALL.md.
B=/system/xbin/busybox
D=/data/wifi-zx300
R=/tmp/cinder-wifi
T=/tmp/wifi
L=$D/boot.log
exec >>"$L" 2>&1
echo "=== $(date) start-wifi ==="

# Only try once per boot. A failed attempt should not thrash WMT/Bluetooth.
[ -e /tmp/wifi-started ] && exit 0
touch /tmp/wifi-started

sleep 15
export PATH=/system/xbin:/system/bin:$PATH

# Wait for the MediaTek WMT base that Bluetooth already uses.
i=0
while [ ! -e /sys/module/mtk_stp_wmt_soc ] && [ $i -lt 60 ]; do
    sleep 1
    i=$((i + 1))
done

GUARD="$D/attempted"
if [ -e "$GUARD" ]; then
    echo "previous attempt marker present; refusing to retry"
    exit 0
fi
touch "$GUARD"

# Load the four modules. Existing modules make insmod fail harmlessly.
/system/bin/insmod "$D/compat.ko"
/system/bin/insmod "$D/cfg80211.ko"
/system/bin/insmod "$D/mtk_wmt_wifi_soc.ko"
/system/bin/insmod "$D/wlan_mt.ko"

i=0
while [ ! -e /dev/wmtWifi ] && [ $i -lt 30 ]; do
    sleep 1
    i=$((i + 1))
done
if [ ! -e /dev/wmtWifi ]; then
    echo "no /dev/wmtWifi"
    exit 1
fi

echo 1 > /dev/wmtWifi
echo "wmt power on rc=$?"

i=0
while [ ! -e /sys/class/net/wlan0 ] && [ $i -lt 20 ]; do
    sleep 1
    i=$((i + 1))
done
if [ ! -e /sys/class/net/wlan0 ]; then
    echo "no wlan0"
    exit 1
fi

$B ifconfig wlan0 up
mkdir -p "$R"
chmod 700 "$R"
# /data is not executable on this firmware; stage the userland in /tmp.
mkdir -p "$T"
$B cp "$D/wpa_supplicant" "$T/wpa_supplicant"
$B cp "$D/wpa_cli" "$T/wpa_cli"
$B cp "$D/iw" "$T/iw"
$B cp "$D/dhcp.sh" "$T/dhcp.sh"
$B cp "$D/wpa.conf" "$T/wpa.conf"
chmod 755 "$T/wpa_supplicant" "$T/wpa_cli" "$T/iw" "$T/dhcp.sh"
chmod 600 "$T/wpa.conf"

if [ ! -S "$R/ctrl/wlan0" ]; then
    "$T/wpa_supplicant" -B -D nl80211 -i wlan0 -c "$T/wpa.conf"
fi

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
    echo "wpa association failed"
    exit 1
fi
echo "associated"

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
    echo "dhcp failed"
    exit 1
fi

# Let Android's resolver properties see the DHCP DNS too.
dns=$($B cat "$R/dns" 2>/dev/null)
set -- $dns
if [ -n "$1" ] && [ -x /system/bin/setprop ]; then
    /system/bin/setprop net.dns1 "$1"
fi

# The cloud player uses this runtime file to decide whether it is online.
mkdir -p /tmp/zx300-pan-r22
echo connected > /tmp/zx300-pan-r22/status

"$T/iw" dev wlan0 set power_save on >/dev/null 2>&1
rm "$GUARD" 2>/dev/null || true
echo "wifi up: $(date) $( $B ifconfig wlan0 | $B sed -n 's/.*inet addr:\([0-9.]*\).*/\1/p' )"
