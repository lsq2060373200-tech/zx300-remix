"""Build a fixed, device-local installation transaction; no boot/NVP writes."""
from .layout import ROOTS,SYSTEM_FILES,WAMPY,APPCFG,QEGLFS,QEGLFS_VENDOR,QEGLFS_WAMPY_SHA256,QEGLFS_STOCK_SHA256,HASHES,WAMPY_SHA256,RADIO_MD5
from .services import stop_wampy_script
B='/system/xbin/busybox'

def script(stage,backup,manifest,rollback=False,preflight=""):
 # stage/backup are generated hexadecimal transaction identifiers by the host.
 pre=f'''#!/system/xbin/busybox sh
set -eu
B={B}
STAGE={stage}
BACKUP={backup}
STATE=/data/zx300-remix-first
LOCK=/data/zx300-remix-first.lock
umask 077
test "$($B id -u)" = 0
$B grep -Eq '(^| )icx_pm_helper.icx_modelid=0x(2300000[467]|21000008)( |$)' /proc/cmdline
for f in /proc/asound/card0/pcm*p/sub0/status; do test "$($B cat "$f")" = closed; done
test ! -e /tmp/zx300-wiliwili/active
test ! -e /tmp/zx300-ui
exec 9>"$LOCK"
$B flock -n 9
mounted=0
changed=0
success=0
cleanup() {{
 rc=$?
 trap - EXIT HUP INT TERM
 set +e
 if test "$changed" = 1 && test "$success" = 0; then
   if test "$mounted" = 0; then $B mount -o remount,rw /system && mounted=1 || rc=1; fi
   $B cp -p "$BACKUP/wampy" /{WAMPY}.remix-restore && $B mv /{WAMPY}.remix-restore /{WAMPY} || rc=1
   $B cp -p "$BACKUP/appcfg" /{APPCFG}.remix-restore && $B mv /{APPCFG}.remix-restore /{APPCFG} || rc=1
   $B cp -p "$BACKUP/qeglfs" /{QEGLFS}.remix-restore && $B mv /{QEGLFS}.remix-restore /{QEGLFS} || rc=1
   $B chmod 755 /{WAMPY}; $B chmod 644 /{APPCFG} /{QEGLFS}
   $B rm -f /data/rockbox-zx300/enabled
 fi
 $B sync
 if test "$mounted" = 1; then $B mount -o remount,ro /system || rc=1; fi
 # Keep the inode: removing a flock file can create two independent locks.
 # The kernel releases the lock on exit or power loss.
 exit "$rc"
}}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
'''
 if rollback:
  pre+='''test -f "$STATE/prepared"
cd "$BACKUP"
$B sha256sum -c originals.sha256
# Do not remove another app's recycled process ID.
for pf in /tmp/zx300-launcher.pid /tmp/zx300-wiliwili/pid; do
 if test -s "$pf"; then
  read p < "$pf"; case "$p" in ''|*[!0-9]*) exit 2;; esac
  if test -e /proc/$p/comm; then
   c=$($B cat /proc/$p/comm); case "$c" in launcher|wiliwili-contro|wiliwili-contro*) ;; *) exit 2;; esac
   kill "$p"; n=0; while kill -0 "$p" 2>/dev/null; do n=$((n+1)); test "$n" -lt 60; $B usleep 100000; done
  fi
 fi
done
if test -f /system/vendor/rockbox-zx300/network/networkctl.sh; then
 $B sh /system/vendor/rockbox-zx300/network/networkctl.sh suspend
fi
'''
  pre+=stop_wampy_script()
  pre+='''
$B mount -o remount,rw /system
mounted=1
changed=1
'''
  pre+=f'''$B cp "$BACKUP/wampy" /{WAMPY}.remix-new
$B chmod 755 /{WAMPY}.remix-new
$B mv /{WAMPY}.remix-new /{WAMPY}
$B cp "$BACKUP/appcfg" /{APPCFG}.remix-new
$B chmod 644 /{APPCFG}.remix-new
$B mv /{APPCFG}.remix-new /{APPCFG}
$B cp "$BACKUP/qeglfs" /{QEGLFS}.remix-new
$B chmod 644 /{QEGLFS}.remix-new
$B mv /{QEGLFS}.remix-new /{QEGLFS}
$B rm -f /{WAMPY}.zx300-original /data/rockbox-zx300/enabled
'''
  # File-only rollback; retain accounts, pairing, cache, and original backups.
  for n in ROOTS+SYSTEM_FILES:pre+='$B rm -rf /'+n+'\n'
  pre+='''$B sync
$B mount -o remount,ro /system
mounted=0
$B touch "$STATE/rolled-back"
success=1
echo ZXREMIX_ROLLBACK_COMPLETE_REBOOT_REQUIRED
'''
  return pre
 pre+=preflight
 pre+='''test ! -e "$STATE"
cd "$STAGE"
$B sha256sum -c payload.sha256
'''
 for p,h in HASHES.items():pre+=f'test "$($B sha256sum {p} | $B cut -d " " -f1)" = {h}\n'
 pre+=f'''test -f /{QEGLFS} && test ! -L /{QEGLFS}
case "$($B sha256sum /{QEGLFS} | $B cut -d " " -f1)" in {QEGLFS_WAMPY_SHA256}|{QEGLFS_STOCK_SHA256}) ;; *) echo 'Unexpected libqeglfs build' >&2; exit 1;; esac
test "$($B sha256sum /{QEGLFS_VENDOR} | $B cut -d " " -f1)" = {QEGLFS_STOCK_SHA256}
test "$($B sha256sum /{WAMPY} | $B cut -d " " -f1)" = {WAMPY_SHA256}
'''
 for p,h in RADIO_MD5.items():pre+=f'test "$($B md5sum {p} | $B cut -d " " -f1)" = {h}\n'
 for n in ROOTS+SYSTEM_FILES+[WAMPY+'.zx300-original','data/rockbox-zx300']:
  pre+='test ! -e /'+n+' && test ! -L /'+n+'\n'
 pre+=f'''test ! -L /{WAMPY}
test ! -L /{APPCFG}
test "$($B grep -c '^command: HgrmMediaPlayerApp$' /{APPCFG})" = 1
test ! -e "$BACKUP"
'''
 pre+=stop_wampy_script()
 pre+=f'''
$B mkdir -p "$BACKUP" "$STATE"
$B cp -p /{WAMPY} "$BACKUP/wampy"
$B cp -p /{APPCFG} "$BACKUP/appcfg"
$B cp -p /{QEGLFS} "$BACKUP/qeglfs"
(cd "$BACKUP"; $B sha256sum wampy appcfg qeglfs > originals.sha256)
$B cmp /{WAMPY} "$BACKUP/wampy"
$B cmp /{APPCFG} "$BACKUP/appcfg"
$B cmp /{QEGLFS} "$BACKUP/qeglfs"
printf '%s\\n' "$BACKUP" > "$STATE/backup"
$B cp "$STAGE/receipt.json" "$STATE/receipt.json"
$B touch "$STATE/prepared"
$B sync
$B mount -o remount,rw /system
mounted=1
changed=1
'''
 # No activation until every directory and file is verified.
 for n in ROOTS:
  pre+=f'$B mkdir -p /{n}\n$B cp -R "$STAGE/payload/{n}/." /{n}/\n'
 for n in SYSTEM_FILES:pre+=f'$B cp "$STAGE/payload/{n}" /{n}\n'
 for n,s in manifest['files'].items():
  if n!=WAMPY:pre+=f'$B chmod {s["mode"]:o} /{n}\ntest "$($B sha256sum /{n} | $B cut -d " " -f1)" = {s["sha256"]}\n'
 for n in ['system/vendor/rockbox-zx300','system/vendor/sony/fonts-zx300']:
  pre+=f'$B find /{n} -type d -exec $B chmod 755 {{}} \\;\n'
 pre+=f'''$B cp "$BACKUP/wampy" /{WAMPY}.zx300-original
$B chmod 755 /{WAMPY}.zx300-original
$B cp -p /{QEGLFS_VENDOR} /{QEGLFS}.remix-new
$B chmod 644 /{QEGLFS}.remix-new
test "$($B sha256sum /{QEGLFS}.remix-new | $B cut -d ' ' -f1)" = {QEGLFS_STOCK_SHA256}
$B mv /{QEGLFS}.remix-new /{QEGLFS}
$B sed 's/^command: HgrmMediaPlayerApp$/command: ZX300NativeUI/' "$BACKUP/appcfg" > /{APPCFG}.remix-new
$B chmod 644 /{APPCFG}.remix-new
$B mv /{APPCFG}.remix-new /{APPCFG}
$B mkdir -p /data/rockbox-zx300/network
$B chmod 700 /data/rockbox-zx300 /data/rockbox-zx300/network
$B dd if=/dev/urandom of=/data/rockbox-zx300/network/random-seed bs=64 count=1
$B chmod 600 /data/rockbox-zx300/network/random-seed
$B touch /data/rockbox-zx300/enabled
$B cp "$STAGE/payload/{WAMPY}" /{WAMPY}.remix-new
$B chmod 755 /{WAMPY}.remix-new
$B mv /{WAMPY}.remix-new /{WAMPY}
$B sync
$B mount -o remount,ro /system
mounted=0
$B touch "$STATE/complete"
$B sync
success=1
echo ZXREMIX_INSTALL_COMPLETE_REBOOT_REQUIRED
'''
 return pre
