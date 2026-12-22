"""Final cleanup after the Wampy bootstrap has enabled root ADB.

The first install must run while Wampy is still the boot service: Wampy is what
enables USB ADB and installs the Remix launcher wrapper.  Once Remix is installed
and reachable over ADB, this stage replaces only the boot ramdisk init (Wampy
service -> Remix init service), removes Wampy's userland payload, and restores
the Sony files that Wampy saved as ``*_vendor`` copies.  The standard adbd startup
and the persistent USB configuration stay in place.
"""
from pathlib import Path
import hashlib
import json
import os
import re
import shlex
import sys
import time

from first_install.archive import file_sha
from first_install.layout import FINALIZED, QEGLFS_STOCK_SHA256
from remix import B, require

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1]

# Do not remove /system/vendor/unknown321/dsee-r20/r20-worker: it is the Remix
# DSEE worker, not part of Wampy.
FINALIZE_CLEAN_PATHS = [
    "system/vendor/unknown321/bin",
    "system/vendor/unknown321/lib",
    "system/vendor/unknown321/usr",
    "system/vendor/unknown321/modules",
    "system/usr/lib/locale",
    "contents/wampy",
    "system/vendor/sony/lib/libprotobuf.so.32",
]
FINALIZE_BACKUP_PATHS = FINALIZE_CLEAN_PATHS + [
    "system/vendor/sony/plugins/platforms/libqeglfs.so",
    "system/vendor/sony/lib/libAudioAnalyzerService.so",
    "system/vendor/sony/lib/libTunerPlayerService.so",
    "system/vendor/sony/bin/HgrmMediaPlayerApp",
    "system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg",
]
# Wampy v1.14.1's uninstaller restores these from the vendor copies it made.
FINALIZE_VENDOR = [
    ("/system/vendor/sony/plugins/platforms/libqeglfs.so",
     "/system/vendor/sony/plugins/platforms/libqeglfs.so_vendor"),
    ("/system/vendor/sony/lib/libAudioAnalyzerService.so",
     "/system/vendor/sony/lib/libAudioAnalyzerService.so_vendor"),
    ("/system/vendor/sony/lib/libTunerPlayerService.so",
     "/system/vendor/sony/lib/libTunerPlayerService.so_vendor"),
    ("/system/vendor/sony/bin/HgrmMediaPlayerApp",
     "/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor"),
]


def _boot_tool():
    tools = str(SRC / "tools")
    if tools not in sys.path:
        sys.path.insert(0, tools)
    import remix_boot_image
    return remix_boot_image


def finalize_script(stage, backup, bootdev, boot_before_sha, boot_new_sha, boot_new_size, files_sha):
    """Build the rerunnable device script. Boot is written before Wampy cleanup."""
    clean = "".join(
        f'if test -e "/{p}" || test -L "/{p}"; then $B rm -rf "/{p}"; fi\n'
        for p in FINALIZE_CLEAN_PATHS
    )
    restore = ""
    for dest, vendor in FINALIZE_VENDOR:
        restore += (
            f'test -f {shlex.quote(vendor)} && test ! -L {shlex.quote(vendor)}\n'
            f'$B cp -p {shlex.quote(vendor)} {shlex.quote(dest + ".zxremix-finalize")}\n'
            f'$B chmod 755 {shlex.quote(dest + ".zxremix-finalize")}\n'
            f'$B chown 0:2000 {shlex.quote(dest + ".zxremix-finalize")}\n'
            f'$B mv {shlex.quote(dest + ".zxremix-finalize")} {shlex.quote(dest)}\n'
        )
    return f'''#!/system/xbin/busybox sh
set -eu
B={B}
STAGE={shlex.quote(stage)}
BACKUP={shlex.quote(backup)}
BOOTDEV={shlex.quote(bootdev)}
umask 077
exec 9>/data/zx300-remix-first.lock
$B flock -n 9
test -f /data/zx300-remix-first/complete
test ! -e /data/zx300-remix-first/rolled-back
test ! -e {FINALIZED}
mounted=0
cleanup() {{
    rc=$?
    trap - EXIT HUP INT TERM
    $B sync
    if test "$mounted" = 1; then $B mount -o remount,ro /system || rc=1; fi
    exit "$rc"
}}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
# The host verified all three files; verify them again before touching boot.
test -f "$STAGE/boot-new.img"
test "$($B sha256sum "$STAGE/boot-new.img" | $B cut -d ' ' -f1)" = {boot_new_sha}
test -f "$BACKUP/wampy-files.tar.gz"
test "$($B sha256sum "$BACKUP/wampy-files.tar.gz" | $B cut -d ' ' -f1)" = {files_sha}
test -f "$BACKUP/boot-before.img"
test "$($B sha256sum "$BACKUP/boot-before.img" | $B cut -d ' ' -f1)" = {boot_before_sha}
test "$($B sha256sum "$BOOTDEV" | $B cut -d ' ' -f1)" = {boot_before_sha}
# A failed write restores the untouched pre-finalization boot partition.
if ! $B dd if="$STAGE/boot-new.img" of="$BOOTDEV" bs=1048576; then
    $B dd if="$BACKUP/boot-before.img" of="$BOOTDEV" bs=1048576 || true
    $B sync
    exit 1
fi
$B sync
if test "$($B head -c {boot_new_size} "$BOOTDEV" | $B sha256sum | $B cut -d ' ' -f1)" != {boot_new_sha}; then
    $B dd if="$BACKUP/boot-before.img" of="$BOOTDEV" bs=1048576 || true
    $B sync
    exit 1
fi
$B touch /data/zx300-remix-first/finalize-boot
$B mount -o remount,rw /system
mounted=1
{clean}{restore}# Verify that the Wampy payload and boot dependency are gone.
test ! -e /system/vendor/unknown321/bin
test ! -e /system/vendor/unknown321/lib
test ! -e /system/vendor/unknown321/usr
test ! -e /system/vendor/unknown321/modules
test ! -e /system/usr/lib/locale
test ! -e /contents/wampy
test ! -L /system/vendor/sony/lib/libprotobuf.so.32
test -x /system/vendor/rockbox-zx300/remix-boot.sh
test -f /system/vendor/sony/lib/libAudioAnalyzerService.so
test -f /system/vendor/sony/lib/libTunerPlayerService.so
test -f /system/vendor/sony/bin/HgrmMediaPlayerApp
test "$($B sha256sum /system/vendor/sony/plugins/platforms/libqeglfs.so | $B cut -d ' ' -f1)" = {QEGLFS_STOCK_SHA256}
$B mount -o remount,ro /system
mounted=0
$B touch {FINALIZED}
$B sync
echo ZXREMIX_FINALIZED
'''


def run(d, backup_dir, apply, check, storage_ready, idle):
    model = check(d, False)
    storage_ready(d)
    already = d.shell("if test -e " + FINALIZED + " || test -L " + FINALIZED +
                      "; then echo present; else echo absent; fi")
    require(already in ("present", "absent"), "Uncertain finalization marker")
    if already == "present":
        print("Finalization is already complete; Wampy boot/userland is not active.")
        return
    d.shell("test -f /data/zx300-remix-first/complete && test ! -e /data/zx300-remix-first/rolled-back")
    d.shell("test -x /system/vendor/rockbox-zx300/remix-boot.sh")
    for _, vendor in FINALIZE_VENDOR:
        d.shell("test -f " + vendor + " && test ! -L " + vendor)
    if not apply:
        print("Finalization preflight passed: installed Remix, root ADB, Remix boot script and Sony vendor backups present. No writes.")
        return
    idle(d)
    backup_dir = Path(backup_dir).expanduser().resolve()
    require(not backup_dir.exists(), "Use a new host backup directory")
    backup_dir.mkdir(parents=True, mode=0o700)
    tag = time.strftime("%Y%m%d-%H%M%S", time.gmtime()) + "-" + os.urandom(4).hex()
    stage = "/contents/.zx300-remix-finalize-" + tag
    backup = "/contents/ZX300-Remix-Finalize/" + tag
    d.shell(B + " mkdir -p " + shlex.quote(stage) + " " + shlex.quote(backup) +
            " && " + B + " chmod 700 " + shlex.quote(stage) + " " + shlex.quote(backup))
    free = int(d.shell(B + " df -k /contents | " + B + " awk 'END{print $4}'")) * 1024
    require(free > 128 * 1024 * 1024, "Internal storage needs 128 MiB free for the finalization backup")
    boot = d.shell(B + " awk '$1 == \"bootimg\" {print $NF}' /proc/dumchar_info").strip()
    require(re.fullmatch(r"/dev/(?:block/)?[A-Za-z0-9_.-]+", boot) is not None,
            "Cannot uniquely identify the boot partition")
    d.shell(B + " dd if=" + shlex.quote(boot) + " of=" + shlex.quote(backup + "/boot-before.img") +
            " bs=1048576 && " + B + " sync")
    size = int(d.shell(B + " stat -c %s " + shlex.quote(backup + "/boot-before.img")))
    require(1024 ** 2 <= size <= 64 * 1024 ** 2, "Unexpected boot partition size")
    d.shell('test "$(' + B + ' head -c 8 ' + shlex.quote(boot) + ')" = ANDROID!')
    d.pull(backup + "/boot-before.img", backup_dir / "boot-before.img")
    before = (backup_dir / "boot-before.img").read_bytes()
    require(file_sha(backup_dir / "boot-before.img") == hashlib.sha256(before).hexdigest(),
            "Host boot backup mismatch")
    require(d.shell(B + " sha256sum " + shlex.quote(backup + "/boot-before.img")).split()[0] ==
            hashlib.sha256(before).hexdigest(), "Device boot backup differs from host backup")
    rbi = _boot_tool()
    init_remix = (SRC / "resources/boot/init.remix.rc").read_bytes()
    patched = rbi.patch_boot_image(before, init_remix)
    (backup_dir / "boot-new.img").write_bytes(patched)
    # Keep a complete, verified inventory with the host receipt for recovery.
    listed = " ".join(shlex.quote(p) for p in FINALIZE_BACKUP_PATHS)
    d.shell(f'''set --
for p in {listed}; do
    if test -e "$p" || test -L "$p"; then set -- "$@" "$p"; fi
done
test "$#" -gt 0
cd /
{B} tar czf {shlex.quote(backup + "/wampy-files.tar.gz")} "$@"
''')
    d.pull(backup + "/wampy-files.tar.gz", backup_dir / "wampy-files.tar.gz")
    files_sha = file_sha(backup_dir / "wampy-files.tar.gz")
    require(d.shell(B + " sha256sum " + shlex.quote(backup + "/wampy-files.tar.gz")).split()[0] == files_sha,
            "Device Wampy backup mismatch")
    d.push(backup_dir / "boot-new.img", stage + "/boot-new.img")
    require((backup_dir / "boot-new.img").stat().st_size == len(patched), "Host boot image length changed")
    host_sha = hashlib.sha256(patched).hexdigest()
    receipt = {
        "schema": 1,
        "transaction": tag,
        "model_id": model,
        "device_sha256": hashlib.sha256(d.prefix[-1].encode()).hexdigest(),
        "boot_device": boot,
        "boot_before_sha256": hashlib.sha256(before).hexdigest(),
        "boot_new_sha256": host_sha,
        "boot_new_size": len(patched),
        "wampy_files_sha256": files_sha,
        "stage": stage,
        "backup": backup,
    }
    (backup_dir / "finalize.json").write_text(json.dumps(receipt, indent=2) + "\n")
    tx = backup_dir / "finalize.sh"
    tx.write_text(finalize_script(stage, backup, boot, receipt["boot_before_sha256"],
                                  host_sha, len(patched), files_sha), encoding="utf-8", newline="\n")
    d.push(tx, stage + "/finalize.sh")
    require(d.shell(B + " sha256sum " + stage + "/finalize.sh").split()[0] == file_sha(tx),
            "Device finalization script mismatch")
    result = d.shell(B + " sh " + stage + "/finalize.sh")
    require("ZXREMIX_FINALIZED" in result, "No finalization marker; keep the boot/Wampy backups and retry")
    d.shell(B + " rm -rf " + shlex.quote(stage))
    print("Finalization complete. Reboot normally to start Remix without Wampy.")
    print("The host backup is " + str(backup_dir) + "; the device backup is " + backup + ".")
    print("ADB stays enabled by the standard adbd/USB configuration; check it after the reboot.")
