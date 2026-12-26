#!/system/xbin/busybox sh
# Output routing only. Bluetooth PAN and WiliWili networking have been removed.
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300/network
STATE=/data/rockbox-zx300/network
ROOT=/tmp/zx300-pan-r22
umask 077
$B mkdir -p "$STATE" "$ROOT"
$B ln -sf "$BASE/ca.pem" "$ROOT/ca.pem"

case "${1:-}" in
 audio)
    case "${2:-}" in
      bluetooth)
        $B touch "$STATE/sony-audio"
        "$B" sh "$BASE/wifictl.sh" wifi-off || exit 3
        n=0
        while test -z "$($B pidof mtkbt)"; do
            n=$((n+1))
            test "$n" -le 30 || { echo sony_audio_unavailable >&2; exit 3; }
            $B usleep 100000
        done
        echo sony-bluetooth;;
      wired|balanced)
        $B rm -f "$STATE/sony-audio" "$STATE/pan-audio"
        if test "$2" = balanced; then
            $B touch "$STATE/balanced-audio"
        else
            $B rm -f "$STATE/balanced-audio"
        fi
        echo "$2";;
      *) exit 2;;
    esac;;
 *) echo unknown_network_verb >&2; exit 2;;
esac
