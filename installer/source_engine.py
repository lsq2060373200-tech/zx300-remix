"""Generate the normal-boot 1.3 source delta. This module performs no device I/O.

The coordinator pins both generated scripts, the read-only admission guards and
the private pending record. Only a new transaction can go forward. Recovery
always targets the same transaction and never requires its volatile staging.
"""
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1] / "tools")]
import standalone_transaction as transaction
from source_verify import BASE, PATHS, row_paths

BUSYBOX = "/system/xbin/busybox"
FIELDS = {"path", "before", "before_mode", "before_size", "after", "mode", "size"}

# The service owns this directory while scanning, connected or reconnecting.
# Check orphaned clients independently. Never signal a radio process.
def generate(ident, rows, guards, pending_hash, rollback=False):
    """guards is trusted, host-generated shell, never text from a device."""
    if (not isinstance(ident, str) or not re.fullmatch("[0-9a-f]{16}", ident)
            or not isinstance(pending_hash, str) or not re.fullmatch("[0-9a-f]{64}", pending_hash)
            or type(rollback) is not bool or not isinstance(guards, str)
            or not guards.strip() or "\x00" in guards or "\r" in guards):
        raise ValueError("Invalid source transaction admission")
    paths = row_paths(rows)
    for row, path in zip(rows, paths):
        if (not isinstance(row, dict) or set(row) != FIELDS or row["path"] != path
                or not isinstance(row["before"], str)
                or type(row["before_mode"]) is not int or row["before_mode"] not in (0o644, 0o755)
                or type(row["before_size"]) is not int or not 0 < row["before_size"] <= 128 * 1024**2
                or type(row["size"]) is not int or row["size"] <= 0):
            raise ValueError("Invalid existing file or delta order")
    transaction.validate(rows)
    tx = "/" + BASE + "source-" + ident
    engine_id = hashlib.sha256(json.dumps(rows, sort_keys=True).encode()).hexdigest()
    script = ["""#!/system/xbin/busybox sh
set -eu
umask 077
B=/system/xbin/busybox
""" + f"""TX={tx}
STAGE=/tmp/zx-source-{ident}
PRIVATE=/data/zx300-remix-source-{ident}
IDENTITY={engine_id}
PENDING_SHA={pending_hash}
LAUNCHER=/{PATHS[3]}
LAUNCHER_OLD={rows[3]['before']}
LAUNCHER_NEW={rows[3]['after']}
""" + r"""EN=/data/rockbox-zx300/enabled
SAVED=$PRIVATE/enabled.saved
PIDFILE=/tmp/zx300-launcher.pid
LAUNCH_LOCK=/tmp/zx300-launcher.lock
absent() { test ! -e "$1" && test ! -L "$1"; }
regular() { test -f "$1" && test ! -L "$1"; }
dir() { test -d "$1" && test ! -L "$1"; }
digest() { $B sha256sum "$1" | $B cut -d ' ' -f1; }
marker() { regular "$1" && test "$($B stat -c %a:%u:%h "$1")" = 600:0:1; }
check() { regular "$1" && test "$(digest "$1")" = "$2"; }
item() {
 regular "$1" && test "$($B stat -c %s:%a:%u:%h "$1")" = "$3:$4:0:1" &&
 test "$(digest "$1")" = "$2"
}
system_is() {
 $B awk -v mode="$1" '$2=="/system" {n++; if ($1=="/emmc@android" && $3=="ext4" && index("," $4 ",", "," mode ",")) ok++} END {exit !(n==1 && ok==1)}' /proc/mounts
}
read_only() {
 sync_error=0
 $B sync || sync_error=1
 if ! system_is ro; then $B mount -o remount,ro /system || return 1; fi
 system_is ro && test "$sync_error" = 0
}
writable() {
 if system_is rw; then return 0; fi
 system_is ro
 $B mount -o remount,rw /system
 system_is rw
}
idle() {
 absent /tmp/zx300-ui
 absent /tmp/zx300-sony-dispatch.lock
 lun=$($B cat /sys/class/android_usb/android0/f_mass_storage/lun*/file)
 test -z "$lun"
 for pcm in /proc/asound/card0/pcm*p/sub0/status; do test "$($B cat "$pcm")" = closed; done
}
launcher_absent() {
 absent "$PIDFILE"
 pid_rc=0
 running=$($B pidof launcher) || pid_rc=$?
 test "$pid_rc" = 1
 test -z "$running"
}
launcher_stamp() {
 $B awk -v pid="$pid" '$1==pid && $2=="(launcher)" && $22 ~ /^[0-9]+$/ {print $22}' "$proc/stat"
}
quiesced=0
quiesce_launcher() {
 # An open deleted executable holds /system busy on a read-only remount.
 # Only signal the unique, idle launcher, never a player or an orphaned PID.
 idle
 if test "$quiesced" = 1; then launcher_absent; return; fi
 regular "$LAUNCHER"
 current=$(digest "$LAUNCHER")
 case "$current" in "$LAUNCHER_OLD"|"$LAUNCHER_NEW") :;; *) exit 45;; esac
 lock_open=0
 test ! -L "$LAUNCH_LOCK"
 if ! absent "$LAUNCH_LOCK"; then
  regular "$LAUNCH_LOCK"
  absent /proc/self/fd/4
  case "${ANDROID_PROPERTY_WORKSPACE:-}" in 4,*) exit 42;; esac
  exec 4<"$LAUNCH_LOCK"
  lock_open=1
 fi
 if ! absent "$PIDFILE"; then
  regular "$PIDFILE"
  pid=$($B cat "$PIDFILE")
  case "$pid" in ''|0*|*[!0-9]*) exit 46;; esac
  test "$pid" -gt 1
  test "$($B stat -c %s "$PIDFILE")" = "$((${#pid}+1))"
  test "$($B pidof launcher)" = "$pid"
  proc=/proc/$pid
  stamp=$(launcher_stamp)
  test -n "$stamp"
  test "$($B readlink "$proc/exe")" = "$LAUNCHER"
  test "$(digest "$proc/exe")" = "$current"
  idle
  regular "$PIDFILE"
  test "$($B cat "$PIDFILE")" = "$pid"
  test "$($B pidof launcher)" = "$pid"
  test "$($B readlink "$proc/exe")" = "$LAUNCHER"
  test "$(launcher_stamp)" = "$stamp"
  $B kill -15 "$pid"
  n=0
  while ! absent "$proc"; do
   n=$((n+1))
   test "$n" -le 50
   $B usleep 100000
  done
 fi
 launcher_absent
 if test "$lock_open" = 1; then
  regular "$LAUNCH_LOCK"
  $B flock -n 4
 else
  absent "$LAUNCH_LOCK"
 fi
 launcher_absent
 idle
 quiesced=1
}
private_ok() {
 dir "$PRIVATE"
 check "$PRIVATE/pending" "$PENDING_SHA"
 device_id=$($B stat -c %d "$PRIVATE")
 test -n "$device_id"
 test "$device_id" = "$($B stat -c %d /data/rockbox-zx300)"
}
save_enabled() {
 marker "$EN"
 absent "$SAVED"
 enabled_hash=$(digest "$EN")
 test "$enabled_hash" != ""
 $B mv "$EN" "$SAVED"
 $B sync
 absent "$EN"
 marker "$SAVED"
 check "$SAVED" "$enabled_hash"
}
restore_enabled() {
 system_is ro
 private_ok
 absent "$EN"
 marker "$SAVED"
 check "$SAVED" "$enabled_hash"
 $B mv "$SAVED" "$EN"
 $B sync
 absent "$SAVED"
 marker "$EN"
 check "$EN" "$enabled_hash"
}
"""]
    for side in ("before", "after", "mixed", "backups", "staging", "copy_new"):
        script.append(side + "() {")
        for i, row in enumerate(rows):
            path = row["path"]
            before = f"{row['before']} {row['before_size']} {row['before_mode']:o}"
            after = f"{row['after']} {row['size']} {row['mode']:o}"
            if side == "before":
                line = f"item /{path} {before}"
            elif side == "after":
                line = f"item /{path} {after}"
            elif side == "mixed":
                line = f"item /{path} {before} || item /{path} {after}"
            elif side == "backups":
                line = f'item "$TX/backup/{i}" {before}'
            elif side == "staging":
                line = (f'check "$STAGE/new/{path}" {row["after"]}\n'
                        f' test "$($B stat -c %s "$STAGE/new/{path}")" = {row["size"]}')
            else:
                line = (f'$B cp "$STAGE/new/{path}" "$TX/new/{path}"\n'
                        f' check "$TX/new/{path}" {row["after"]}')
            script.append(" " + line)
        script.append("}")

    def embedded(undo):
        # Run as a new shell: a caller testing the return code must not
        # suppress errexit inside the transaction. Never run code from TX.
        body = transaction.script(rows, transaction=tx, rollback=undo, busybox=BUSYBOX)
        return "$B sh -s <<'ZX_ENGINE_EOF'\n" + body + "ZX_ENGINE_EOF"

    script.extend(["undo_engine() {", embedded(True), "}", r"""
inspect_transaction() {
 phase=none
 if absent "$TX"; then before; return; fi
 dir "$TX"
 if ! absent "$TX/state"; then
  regular "$TX/state"
  phase=$($B cat "$TX/state")
  test "$phase" != none
 fi
 if test "$phase" != none || ! absent "$TX/engine-id"; then
  regular "$TX/engine-id"
  test "$($B cat "$TX/engine-id")" = "$IDENTITY"
 fi
 case "$phase" in
  none|backing-up|rolled-back) before;;
  prepared|writing|rolling-back|committed)
   dir "$TX/backup"
   backups
   if test "$phase" = committed; then after; else mixed; fi;;
  *) exit 41;;
 esac
}
undo() {
 private_ok
 absent "$EN"
 marker "$SAVED"
 check "$SAVED" "$enabled_hash"
 inspect_transaction
 case "$phase" in
  prepared|writing|rolling-back|committed)
   quiesce_launcher
   writable
   result=0
   undo_engine || result=$?
   test "$result" = 10
   test "$($B cat "$TX/state")" = rolled-back;;
 esac
 read_only
 before
 restore_enabled
}
armed=0
cleanup() {
 rc=$?
 trap - EXIT
 trap '' HUP INT TERM
 set +e
 if test "$armed" = 1 && ! absent "$SAVED"; then
  (set -eu; undo)
  if test "$?" != 0; then rc=93; fi
 fi
 read_only || rc=94
 exit "$rc"
}
test "$($B id -u)" = 0
for d in /system /system/vendor /system/vendor/rockbox-zx300 /system/vendor/rockbox-zx300/network /tmp /contents /data /data/rockbox-zx300; do dir "$d"; done
system_is ro
case "@PROP@" in 6,*|7,*|9,*) exit 42;; esac
for fd in 6 7 9; do test ! -L "/proc/self/fd/$fd"; done
regular /contents/.zx300-native-update.lock
test "$($B stat -c %s /contents/.zx300-native-update.lock)" = 0
marker /data/zx300-remix-first.lock
exec 7</contents/.zx300-native-update.lock
$B flock -n 7
exec 6</data/zx300-remix-first.lock
$B flock -n 6
private_ok
idle
(
set -eu
""".replace("@PROP@", "$" + "{ANDROID_PROPERTY_WORKSPACE:-}"), guards, r"""
)
system_is ro
idle
trap cleanup EXIT
trap 'exit 143' HUP INT TERM
"""])
    if rollback:
        script.append(r"""
inspect_transaction
if absent "$SAVED"; then
 marker "$EN"
 case "$phase" in
  committed) quiesce_launcher; save_enabled;;
  rolled-back) echo SOURCE_ROLLED_BACK; exit 0;;
  *) exit 43;;
 esac
else
 absent "$EN"
 marker "$SAVED"
 enabled_hash=$(digest "$SAVED")
 test "$enabled_hash" != ""
fi
undo
echo SOURCE_ROLLED_BACK
""")
    else:
        reserve = 16 * 1024**2 + sum(r["before_size"] + r["size"]
                  + max(0, r["size"] - r["before_size"]) for r in rows)
        reserve += max(max(r["before_size"], r["size"]) for r in rows)
        script.extend([r"""
absent "$TX"
absent "$SAVED"
marker "$EN"
for d in "$STAGE" "$STAGE/new" "$STAGE/new/system" "$STAGE/new/system/vendor" "$STAGE/new/system/vendor/rockbox-zx300" "$STAGE/new/system/vendor/rockbox-zx300/network"; do dir "$d"; done
staging
before
free=$($B df -k /system | $B awk 'END {print $4}')
case "$free" in ''|*[!0-9]*) exit 44;; esac
""", f'test "$free" -ge {(reserve + 1023) // 1024}', r"""
quiesce_launcher
armed=1
save_enabled
writable
$B mkdir "$TX"
$B mkdir -p "$TX/new/system/vendor/rockbox-zx300/network"
copy_new
$B sync
idle
launcher_absent
""", embedded(False), r"""
read_only
test "$($B cat "$TX/state")" = committed
after
dir "$TX/backup"
backups
restore_enabled
armed=0
echo SOURCE_COMMITTED
"""])
    return ("\n".join(script) + "\n").encode("utf-8")
