#!/system/xbin/busybox sh
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300/network
STATE=/data/rockbox-zx300/network
ROOT=/tmp/zx300-pan-r22
. "$BASE/stream_power.sh"
umask 077
test ! -f "$STATE/sony-audio" || { echo sony_audio_active >&2; exit 5; }
$B mkdir "$ROOT/lock" || exit 2
session="$ROOT/session-$$-$($B date +%s)"
$B mkdir "$session"
printf '%s\n' "$1" > "$session/mode"
printf '%s\n' "$session" > "$ROOT/active"
status() { printf '%s\n' "$1" > "$ROOT/status.new"; $B mv "$ROOT/status.new" "$ROOT/status"; }
cleanup() { "$B" sh "$BASE/restore.sh" "$session"; }
trap cleanup EXIT
trap 'exit 143' HUP INT TERM
test ! -f "$STATE/sony-audio" || exit 5
status preparing
test "$($B md5sum /system/bin/mtkbt | $B cut -d ' ' -f1)" = dace380f89f0457688be1cf2ac50fb57 || exit 2
case "$($B md5sum /system/lib/libbtdrv.so | $B cut -d ' ' -f1)" in
    8fdb86502ab8515eb02852d6cb4f1a87|26d40a33c7b4514712f1fe2de988e536) ;;
    *) exit 2;;
esac
# Sony remains alive with RF disabled. Never kill/suspend its daemon or
# framework clients: their IPC connections cannot survive daemon replacement.
test -z "$($B fuser /dev/stpbt 2>/dev/null || true)" || { echo sony_audio_in_use >&2;exit 5; }
echo "$$ $($B awk '{print $22}' /proc/$$/stat)" > "$session/manager"
$B setsid "$B" sh "$BASE/watchdog.sh" "$session" </dev/null >"$session/watchdog.log" 2>&1 &
if test "${ZX300_PAN_NATIVE_UI:-0}" = 1; then
    printf zx300_pan_native > /sys/power/wake_lock
    $B touch "$session/wake-owned"
fi
$B touch "$session/radio-owned"
export ZX300_PAN_KEYS="$STATE/keys.tlv"
if test "$1" = scan; then
    status scanning
    "$BASE/client" --scan > "$ROOT/scan.log" 2>&1 &
    child=$!;echo "$child $($B awk '{print $22}' /proc/$child/stat)" > "$session/child"
    wait "$child" || { echo bluetooth_scan_failed >&2; exit 4; }
    $B sed -n 's/^device=//p' "$ROOT/scan.log"
    exit 0
fi
phone=$($B cat "$STATE/phone")
printf '%s\n' "$phone" | $B grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$' || exit 2
client="$BASE/client"
unset ZX300_A2DP_PEER
if test -f "$STATE/pan-audio"; then
    client="$BASE/client-audio"
    test -x "$client" || { echo pan_audio_unavailable >&2;exit 5; }
    ZX300_A2DP_PEER=$($B cat "$STATE/headphone")
    printf '%s\n' "$ZX300_A2DP_PEER" | $B grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$' || exit 2
    test "$ZX300_A2DP_PEER" != "$phone" || exit 2
    export ZX300_A2DP_PEER
fi
stop_attempt() {
    stream_cpu_release "$session" || echo stream_floor_restore_pending >&2
    for kind in dhcp child; do
        if test -r "$session/$kind"; then
            read p stamp < "$session/$kind"
            current=$($B awk '{print $22}' /proc/$p/stat 2>/dev/null || true)
            if test -n "$stamp" && test "$current" = "$stamp"; then
                $B kill -9 "$p" 2>/dev/null || true
                wait "$p" 2>/dev/null || true
            fi
            $B rm -f "$session/$kind"
        fi
    done
}
connect_attempt() {
    $B rm -f "$ROOT/interface" "$ROOT/lease.txt" "$ROOT/audio-status" "$ROOT/audio.sock"
    status connecting
    "$client" --connect "$phone" 0 > "$ROOT/client.log" 2>&1 &
    child=$!;echo "$child $($B awk '{print $22}' /proc/$child/stat)" > "$session/child"
    n=0
    while test ! -s "$ROOT/interface"; do
        test ! -f "$session/stop" || return 0
        if ! $B kill -0 "$child" 2>/dev/null; then
            # Do not keep prompting a phone after pairing failed/rejected.
            result=0;wait "$child" || result=$?
            test "$result" != 10 || return 7
            return 4
        fi
        n=$((n+1));test "$n" -le 95 || return 4
        $B sleep 1
    done
    iface=$($B cat "$ROOT/interface")
    case "$iface" in bnep[0-9]*) ;; *) return 4;; esac
    status dhcp
    $B udhcpc -f -n -t 5 -T 2 -i "$iface" -s "$BASE/dhcp-hook.sh" > "$ROOT/dhcp.log" 2>&1 &
    dhcp=$!;echo "$dhcp $($B awk '{print $22}' /proc/$dhcp/stat)" > "$session/dhcp"
    n=0
    while test ! -s "$ROOT/lease.txt"; do
        test ! -f "$session/stop" || return 0
        $B kill -0 "$dhcp" 2>/dev/null || return 5
        n=$((n+1));test "$n" -le 20 || return 5
        $B sleep 1
    done
    test "$($B readlink /etc/resolv.conf)" = /tmp/resolv.conf || return 6
    dns=$($B awk -F= '/^dns=/ {print $2}' "$ROOT/lease.txt")
    : > "$session/resolv.installed"
    for ip in $dns; do
        printf '%s\n' "$ip" | $B awk -F. 'NF!=4 {exit 1} {for(i=1;i<=4;i++) if($i!~/^[0-9]+$/ || $i>255) exit 1}' || continue
        printf 'nameserver %s\n' "$ip" >> "$session/resolv.installed"
    done
    test -s "$session/resolv.installed" || return 6
    if test ! -f "$session/resolv.owned"; then
        test ! -e /tmp/resolv.conf || $B cp -p /tmp/resolv.conf "$session/resolv.before"
        $B touch "$session/resolv.owned"
    fi
    $B cp "$session/resolv.installed" /tmp/resolv.conf || return 6
    status connected
    retry_delay=2
    heartbeat=0
    gateway=$($B awk -F= '/^router=/ {print $2}' "$ROOT/lease.txt" | $B awk '{print $1}')
    while test ! -f "$session/stop"; do
        stream_cpu_update "$session" || echo stream_floor_unavailable >&2
        $B kill -0 "$child" 2>/dev/null || return 4
        $B kill -0 "$dhcp" 2>/dev/null || return 5
        heartbeat=$((heartbeat+1))
        if test "$heartbeat" -ge 30; then
            heartbeat=0
            case "$gateway" in *[!0-9.]*|'') ;; *) $B ping -c 1 -W 2 "$gateway" >/dev/null 2>&1 || true;; esac
        fi
        $B sleep 1
    done
}
retry_delay=2
while test ! -f "$session/stop"; do
    result=0;connect_attempt || result=$?
    stop_attempt
    if test "$result" = 7; then
        echo pairing_failed_confirm_on_phone >&2
        exit 7
    fi
    test ! -f "$session/stop" || break
    status reconnecting
    n=0
    while test "$n" -lt "$retry_delay" && test ! -f "$session/stop"; do
        $B sleep 1;n=$((n+1))
    done
    retry_delay=$((retry_delay*2));test "$retry_delay" -le 30 || retry_delay=30
done
