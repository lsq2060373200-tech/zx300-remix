#!/system/xbin/busybox sh
set -eu
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300/network
STATE=/data/rockbox-zx300/network
ROOT=/tmp/zx300-pan-r22
umask 077
if test -L "$STATE" || test -L "${STATE%/*}" || test -L "$ROOT"; then echo phone_forget_failed >&2; exit 3; fi
if test "${1:-}" = forget-phone; then
    # Forget is local and does not require writable music storage or a CA.
    $B mkdir -p "$ROOT"
else
    $B mkdir -p "$STATE" "$ROOT" /contents/.astrapod-zx300/cloud
    $B chmod 700 "$STATE" "$ROOT"
    $B ln -sf "$BASE/ca.pem" "$ROOT/ca.pem"
fi
clear_request() {
    if test "$($B cat "$ROOT/sony-off-request" 2>/dev/null || true)" = "$$"; then
        $B rm -f "$ROOT/sony-off-request"
    fi
}
if test "${1:-}" != forget-phone; then trap clear_request EXIT; fi
trap 'exit 143' HUP INT TERM
passive=0
saved_peer() {
    test -f "$1" && test ! -L "$1" && test -s "$1" || return 1
    # Require one complete address and compare peers without regard to case.
    $B awk -F: '
        NR != 1 || NF != 6 {exit 1}
        {
            for (i=1; i<=6; i++) if ($i !~ /^[0-9A-Fa-f][0-9A-Fa-f]$/) exit 1
            peer=toupper($0)
            if (peer=="00:00:00:00:00:00" || peer=="FF:FF:FF:FF:FF:FF") exit 1
            print peer
        }' "$1"
}
phone_error() { echo "$1" >&2; exit 3; }
check_forget_target() {
    for flag in /tmp/zx300-wiliwili/active /tmp/zx300-launch-session /tmp/zx300-sony-dispatch.lock; do
        if test -e "$flag" || test -L "$flag"; then phone_error phone_busy; fi
    done
    for file in "$STATE/phone" "$STATE/phone-info" "$STATE/autoconnect" "$ROOT/active" "$ROOT/status"; do
        test ! -L "$file" && { test ! -e "$file" || test -f "$file"; } || phone_error phone_forget_failed
    done
    test ! -L "$ROOT/lock" || phone_error phone_forget_failed
    current=$(saved_peer "$STATE/phone") || phone_error phone_changed
    test "$current" = "$expected" || phone_error phone_changed
}
radio_prepare() {
    # Fail before handing off Sony RF when the driver cannot obtain a chip
    # ID. Older clients otherwise sit in the inquiry watchdog for 22 s.
    if test -n "${ANDROID_PROPERTY_WORKSPACE:-}" && command -v getprop >/dev/null 2>&1 &&
       test -z "$(getprop persist.mtk.wcn.combo.chipid 2>/dev/null)"; then
        echo radio_properties_unavailable >&2
        return 5
    fi
    owner_rc=0
    owners=$($B fuser /dev/stpbt 2>/dev/null) || owner_rc=$?
    # Passive recovery must never request an RF handoff from Sony, including
    # when an idle native headset has no active PCM socket.
    if test "$passive" = 1; then
        if test -n "$owners" || test "$owner_rc" != 1; then echo radio_reserved >&2; return 5; fi
        return 0
    fi
    test -n "$owners" || return 0
    for owner in $owners; do
        test "$($B cat /proc/$owner/comm 2>/dev/null)" = mtkbt || { echo radio_busy >&2; return 3; }
    done
    # Our authored Sony UI turns RF off through the original switch. Keep
    # mtkbt and its clients alive; killing it leaves stale framework sockets.
    printf '%s\n' "$$" > "$ROOT/sony-off-request"
    n=0
    while test -n "$($B fuser /dev/stpbt 2>/dev/null || true)"; do
        n=$((n+1))
        if test "$n" -gt 100; then clear_request;echo sony_audio_in_use >&2;return 5;fi
        $B usleep 100000
    done
    clear_request
}
# The same radio cannot be owned by PAN and Sony A2DP. Explicit audio mode
# survives app changes/reboots; an app's resume must never steal it back.
# A distinct verb fails closed if a new launcher encounters an older controller
# that ignores extra arguments to resume and would instead request RF handoff.
if test "${1:-}" = restore; then set -- resume passive; fi
close_control_fd() {
    case "$control_fd" in
        9) exec 9>&-;;
        7) exec 7>&-;;
    esac
}
run_service() {
    # Called only in a child. Keep the lock in the parent through startup,
    # but not in the radio manager, its watchdog or any of their children.
    close_control_fd
    exec "$@"
}
case "${1:-}" in
 select|forget-phone|scan|connect|resume)
    # Sony 2.02 inherits ANDROID_PROPERTY_WORKSPACE=8,32768. Replacing that
    # descriptor makes libbtdrv unable to read the combo chip ID. Do not
    # overwrite any inherited descriptor, even on other boot environments.
    test ! -L "$ROOT/phone-control.lock" && { test ! -e "$ROOT/phone-control.lock" || test -f "$ROOT/phone-control.lock"; } || phone_error phone_forget_failed
    property_workspace=${ANDROID_PROPERTY_WORKSPACE:-}
    if test "${property_workspace%%,*}" != 9 && test ! -L "/proc/$$/fd/9"; then
        control_fd=9
        exec 9>>"$ROOT/phone-control.lock"
    elif test "${property_workspace%%,*}" != 7 && test ! -L "/proc/$$/fd/7"; then
        control_fd=7
        exec 7>>"$ROOT/phone-control.lock"
    else
        phone_error phone_busy
    fi
    $B flock -n "$control_fd" || phone_error phone_busy;;
esac
case "${1:-}" in
 scan|connect|resume)
    if test -f "$STATE/sony-audio"; then echo sony_audio_active >&2; exit 5; fi
    # PAN and WMT share the same radio.  Release station WiFi before taking
    # the Bluetooth controller, including the PAN+A2DP experiment path.
    "$B" sh "$BASE/wifictl.sh" wifi-off || exit 3;;
esac
case "${1:-}" in
 audio)
    case "${2:-}" in
      bluetooth)
        $B touch "$STATE/sony-audio"
        "$B" sh "$BASE/networkctl.sh" disconnect || exit 3
        # Sony A2DP shares the MTK radio; leave WMT powered down while the
        # Bluetooth output is selected. Modules stay loaded for fast return.
        "$B" sh "$BASE/wifictl.sh" wifi-off || exit 3
        test ! -d "$ROOT/lock" || exit 3
        $B rm -f "$STATE/pan-audio"
        # The original daemon must still be alive. Never report a missing
        # Sony service as a successful handoff or start a second owner.
        n=0
        while test -z "$($B pidof mtkbt)"; do
            n=$((n+1)); test "$n" -le 30 || { echo sony_audio_unavailable >&2; exit 3; }; $B usleep 100000
        done
        echo sony-bluetooth;;
      pan-bluetooth)
        test -x "$BASE/client-audio" || { echo pan_audio_unavailable >&2;exit 5; }
        test -s "$STATE/headphone" || { echo select_headphone_first >&2;exit 5; }
        $B grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$' "$STATE/headphone" || exit 2
        "$B" sh "$BASE/networkctl.sh" suspend || exit 3
        $B rm -f "$STATE/sony-audio"; $B touch "$STATE/pan-audio"
        "$B" sh "$BASE/networkctl.sh" connect;;
      wired|balanced)
        resume_wired=0
        if test -f "$STATE/pan-audio"; then "$B" sh "$BASE/networkctl.sh" suspend || exit 3;resume_wired=1;fi
        $B rm -f "$STATE/sony-audio" "$STATE/pan-audio"
        # Persist only our player preference; Sony owns its own jack routing.
        if test "$2" = balanced; then $B touch "$STATE/balanced-audio"; else $B rm -f "$STATE/balanced-audio"; fi
        if test "$resume_wired" = 1; then "$B" sh "$BASE/networkctl.sh" resume || exit 3; fi
        echo "$2";;
      *) exit 2;;
    esac;;
 init) exec "$BASE/state" init;;
 forget-phone)
    # The confirmation belongs to one address. A delayed click must not
    # disconnect a replacement phone or stop an in-progress inquiry.
    test "$#" = 2 && test "${#2}" = 17 || phone_error phone_changed
    expected=$(printf '%s\n' "$2" | $B awk '{print toupper($0)}')
    check_forget_target
    if test -e "$ROOT/active"; then
        test -d "$ROOT/lock" || phone_error phone_busy
        session=$($B cat "$ROOT/active") || phone_error phone_busy
        case "$session" in "$ROOT"/session-*) ;; *) phone_error phone_forget_failed;; esac
        case "${session#"$ROOT"/session-}" in ''|*[!a-zA-Z0-9_-]*) phone_error phone_forget_failed;; esac
        test ! -L "$session" && test -d "$session" && test ! -L "$session/mode" && test -f "$session/mode" || phone_error phone_forget_failed
        test "$($B cat "$session/mode")" = connect || phone_error phone_busy
        test ! -L "$session/stop" && test ! -e "$session/stop" || phone_error phone_busy
        # Same graceful stop as suspend. Never use disconnect here: it drops
        # autoconnect before the service has acknowledged the stop.
        $B touch "$session/stop" || phone_error phone_stop_failed
        n=0
        while test -d "$ROOT/lock"; do
            n=$((n+1)); test "$n" -le 8 || phone_error phone_stop_failed
            $B sleep 1
        done
        test ! -e "$ROOT/active" || phone_error phone_stop_failed
        check_forget_target
    fi
    test ! -e "$ROOT/lock" && test ! -e "$ROOT/active" || phone_error phone_busy
    if test -f "$ROOT/status"; then
        case "$($B cat "$ROOT/status")" in disconnected|failed) ;; *) phone_error phone_busy;; esac
    fi
    # This is a saved hotspot, not a request to unpair Bluetooth devices.
    # In particular keys.tlv is shared by the phone and headphones.
    $B rm -f "$STATE/autoconnect" && $B rm -f "$STATE/phone-info" && $B rm -f "$STATE/phone" || phone_error phone_forget_failed;;
 select-headphone)
    printf '%s\n' "${2:-}" | $B grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$' || exit 2
    phone=$($B cat "$STATE/phone" 2>/dev/null || true)
    test "$phone" != "$2" || exit 2
    current=$($B cat "$STATE/headphone" 2>/dev/null || true)
    headphone_resume=0
    if test -f "$STATE/pan-audio" && test "$current" != "$2";then
        "$B" sh "$BASE/networkctl.sh" suspend || exit 3
        headphone_resume=1
    fi
    printf '%s\n' "$2" > "$STATE/headphone.new"; $B mv "$STATE/headphone.new" "$STATE/headphone"
    # Save the display name with its address, so another selection can never
    # inherit a stale label. This is separate from the private pairing keys.
    name=$($B awk -v peer="$2" 'BEGIN {prefix="device=" toupper(peer) " name="} index(toupper($0),toupper(prefix))==1 {name=substr($0,length(prefix)+1)} END {print name}' "$ROOT/scan.log" 2>/dev/null || true)
    printf '%s\n%s\n' "$2" "$name" > "$STATE/headphone-info.new"
    $B mv "$STATE/headphone-info.new" "$STATE/headphone-info"
    if test "$headphone_resume" = 1;then "$B" sh "$BASE/networkctl.sh" resume || exit 3;fi;;
 select)
    printf '%s\n' "${2:-}" | $B grep -Eq '^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$' || exit 2
    # Switching phones must release the existing owner before connect can start.
    if test -d "$ROOT/lock" && test "$(cat "$STATE/phone" 2>/dev/null)" != "$2"; then
        "$B" sh "$BASE/networkctl.sh" suspend || exit 3
    fi
    printf '%s\n' "$2" > "$STATE/phone.new"; $B mv "$STATE/phone.new" "$STATE/phone"
    # Persist a display label separately from pairing keys, bound to this peer.
    name=$($B awk -v peer="$2" 'BEGIN {prefix="device=" toupper(peer) " name="} index(toupper($0),toupper(prefix))==1 {name=substr($0,length(prefix)+1)} END {print name}' "$ROOT/scan.log" 2>/dev/null || true)
    if test -z "$name"; then
        name=$($B awk -v peer="$2" 'NR==1 {matches=(toupper($0)==toupper(peer))} NR==2 && matches {print; exit}' "$STATE/phone-info" 2>/dev/null || true)
    fi
    printf '%s\n%s\n' "$2" "$name" > "$STATE/phone-info.new"
    $B mv "$STATE/phone-info.new" "$STATE/phone-info";;
 scan)
    # Inquiry needs the same radio as PAN. Gracefully pause our own service,
    # then restore the previously selected phone even if inquiry fails.
    scan_resume=0
    if test -d "$ROOT/lock"; then
        session=$($B cat "$ROOT/active")
        case "$session" in "$ROOT"/session-*) ;; *) exit 2;; esac
        test "$($B cat "$session/mode")" = connect || exit 2
        if test -f "$session/wake-owned"; then export ZX300_PAN_NATIVE_UI=1; fi
        if test -f "$STATE/autoconnect"; then scan_resume=1; fi
        "$B" sh "$BASE/networkctl.sh" suspend || exit 3
    fi
    scan_restore() {
        result=$?
        trap - EXIT HUP INT TERM
        clear_request
        close_control_fd
        if test "$scan_resume" = 1; then
            "$B" sh "$BASE/networkctl.sh" resume >/dev/null 2>&1 || true
        fi
        exit "$result"
    }
    trap scan_restore EXIT
    trap 'exit 143' HUP INT TERM
    radio_prepare || exit 5
    (run_service "$B" sh "$BASE/service.sh" scan);;
 connect|resume)
    if test "$1" = resume; then
        test -f "$STATE/autoconnect" || exit 0
        case "${2:-}" in passive) passive=1;; '') ;; *) exit 2;; esac
    else
        test -s "$STATE/phone" || { echo no_phone >&2; exit 2; }
        $B touch "$STATE/autoconnect"
    fi
    if test -d "$ROOT/lock"; then exit 0; fi
    test -s "$STATE/phone" || { echo no_phone >&2; exit 2; }
    if test "$passive" = 1; then
        phone=$(saved_peer "$STATE/phone") || { echo no_phone >&2; exit 2; }
        test -f "$STATE/keys.tlv" && test ! -L "$STATE/keys.tlv" && test -s "$STATE/keys.tlv" || {
            echo pairing_required >&2; exit 5;
        }
        if test -f "$STATE/pan-audio"; then
            test -f "$BASE/client-audio" && test -x "$BASE/client-audio" || { echo pan_audio_unavailable >&2; exit 5; }
            headphone=$(saved_peer "$STATE/headphone") || { echo select_headphone_first >&2; exit 5; }
            test "$phone" != "$headphone" || { echo select_headphone_first >&2; exit 5; }
        fi
    fi
    # PAN pairing and DHCP do not require wall time. Only a known clock
    # failure after successful seeding may proceed. worker.sh still requires
    # a fresh successful state init before running any online request.
    init_rc=0
    init_result=$("$BASE/state" init 2>&1) || init_rc=$?
    if test "$init_rc" != 0; then
        case "$init_rc:$init_result" in
          4:clock_unavailable|4:clock_set_failed|4:rtc_checkpoint_failed)
            test -f "$ROOT/entropy-ready" && test ! -L "$ROOT/entropy-ready" || {
                echo entropy_needs_seed >&2; exit 3;
            };;
          *) printf '%s\n' "$init_result" >&2; exit 3;;
        esac
    fi
    radio_prepare || exit 5
    trap '' HUP
    # A manual disconnect or mode change during initialization takes priority.
    if test "$1" = resume; then
        test -f "$STATE/autoconnect" || exit 0
        if test -f "$STATE/sony-audio"; then echo sony_audio_active >&2; exit 5; fi
        if test -d "$ROOT/lock"; then exit 0; fi
    fi
    run_service "$B" setsid "$B" sh "$BASE/service.sh" connect >"$ROOT/service.log" 2>&1 </dev/null &
    # Wait for the detached service's startup acknowledgement before the caller
    # exits (old adbd tears down a foreground terminal very quickly).
    n=0
    while test ! -f "$ROOT/active"; do n=$((n+1));test "$n" -le 50 || exit 4;$B usleep 100000;done
    ;;
 disconnect|suspend)
    if test "$1" = disconnect; then $B rm -f "$STATE/autoconnect"; fi
    if test -r "$ROOT/active"; then
        session=$($B cat "$ROOT/active")
        case "$session" in "$ROOT"/session-*) $B touch "$session/stop";; *) exit 2;; esac
        n=0
        while test -d "$ROOT/lock"; do
            n=$((n+1)); test "$n" -le 8 || exit 3; $B sleep 1
        done
    fi
    test ! -d "$ROOT/lock" || exit 3;;
 status)
    test ! -r "$ROOT/status" || $B cat "$ROOT/status"
    test ! -r "$STATE/phone" || $B cat "$STATE/phone";;
 *) exit 2;;
esac
