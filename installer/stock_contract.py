"""Public compatibility data and transaction checks for the Sony-window installer.

No per-player fields belong here. A restoration must be independently linked on
the PC, in normal boot, and again in the recovery environment.
"""
import hashlib
import json
import re
from pathlib import Path
from first_install import archive
from first_install.layout import HASHES
from restore_evidence import BOOT, SYSTEM, OFFICIAL
from native_recovery import HISTORY_NATIVE
from remix_release import evidence, transition
from sony_models import MODEL, SUPPORTED_MODELS, model_info

TARGET = '1.3.0'
BUNDLE = 'f252b0d019dfd69dca3d2d6a7a660f1af60996fe8f8ff99259df519e0fe0c5c8'
INVENTORY = 'c9e8527c9b0d94d9b99e21f668cebe91cf58077c1f311d6810f2fa382decd12f'
CHECKS = 'system/vendor/rockbox-zx300/firmware-checksums.sha256'
MIB = 1024 ** 2
STOCK = {
    '/system/vendor/sony/plugins/platforms/libqeglfs.so': '3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7',
    '/system/vendor/sony/bin/HgrmMediaPlayerApp': 'b3809b0ed65abe9060fa9f661eeae3b8460efca1bd108427b9aec32a64d5f0a4',
    '/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg': '3f22a287fa0291cb1dd3373fe166db80032a23b9af66ab446259698fc279cdef',
    '/system/vendor/sony/lib/libSoundServiceFw.so': '0ad23b67b38b6766c846485d3783650405ab87c6704a1af2951dc04d707d6bfc',
    '/system/vendor/sony/lib/libBtMw.so': '4d07f1c1080135253be96868a25ae7e6ae7694d73999a0a424d45f8081e1ef2e',
    '/system/bin/fwpchk': '5941c98b8699ae59629157d75234d2995b1b6912581ca7e4ef4d43644a0da8b8',
    '/system/bin/nvpflag': '1adb53c9beaa0336c2a9331a74dc5e2e4ec9c1efa7f0c56d6cee2640ddb2d3ab',
    '/system/bin/nvpstr': '00257a00b18b61921a10cf5961736195dfea870f07a290a698eb3ae7f8d23a22',
}
RECOVERY = {
    '/bin/fwpchk': '0732b8a820b15f9cf03736fe0b63d486d06db5bee0b7c328516b28d9c5a5f622',
    '/bin/nvpflag': '921c3db7161eee23d3231b86e7290d42b4e472b85377d3806450585d5a8f9612',
    '/bin/nvpstr': '50d58962a60af25243ab09e63bd3dccfd194cc5a285200550e7d26055fe058df',
    '/emmc@recovery': 'e14d9c451cf216eff334aa200f9ac3903a789e8d20f57a520c2dfdb4a334a3fc',
    '/install_update_script/icx_start_update.sh': 'c7dc43718835b16d2e309b9800375ec29218702f57a78ac3ea7f47a556cb0cd3',
    '/xbin/busybox': '4c21e10a81a05827d4c9c503b4617c325db616fc031160c8b5b0e9d33994c808',
}
BUSYBOX = '662be9356f538c6acb8152cd4fa98f5283bff1517d9a0507c38fda74c7632750'
APP = '/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg'
LOCK = r'''test ! -L /proc/self/fd/7
case "$ANDROID_PROPERTY_WORKSPACE" in 7,*) exit 91;; esac
test -f /contents/.zx300-native-update.lock
test ! -L /contents/.zx300-native-update.lock
test "$($B stat -c %s /contents/.zx300-native-update.lock)" = 0
exec 7</contents/.zx300-native-update.lock
$B flock -n 7'''.replace('$ANDROID_PROPERTY_WORKSPACE', '$'+'{ANDROID_PROPERTY_WORKSPACE:-}')


def need(value, message='设备或事务校验未通过'):
    if not value:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':')).encode()


def token(value, size=64):
    need(isinstance(value, str) and re.fullmatch('[0-9a-f]{%d}' % size, value))
    return value


def inspect_bundle(path):
    need(archive.file_sha(path) == BUNDLE, '应用包校验失败')
    m = archive.inspect(path)
    need(m['version'] == TARGET and sha(canonical(m['files'])) == INVENTORY)
    return m


def normal(boot):
    return {**{k:v for k,v in STOCK.items() if k != APP}, **HASHES,
            '/system/xbin/busybox': BUSYBOX, '/emmc@bootimg': token(boot)}


def restored_paths(record):
    j, p = record['journal'], record['profile']
    model_info(p['model_id'])
    need(p['recovery'] == RECOVERY and
         p['normal'] == normal(j['boot_backup_sha256']))
    need(j['official_upg'] == OFFICIAL and j['phase'] == 'stock-verified')
    need(re.fullmatch('[0-9a-f]{16,32}', j['id']))
    root = '/contents/ZX300-RESTORE-'+j['id']
    need(root == j['remote'] and j['history_sha256'] == p['history_sha256'] == record['history_sha256'])
    prior = p['release']['prior']
    need(transition(p) and prior['id'] == j['prior'] and prior['upg'] == j['prior_upg'])
    token(p['usb_serial_sha256'])
    files = {root+'/stock-verification.json': record['verification_sha256'],
             root+'/official-restored.UPG': OFFICIAL, root+'/prior-remix.UPG': prior['upg'],
             root+'/activation-requested.json': record['activation_sha256'],
             root+'/prepared.json': record['prepared_sha256'],
             '/data/zx300-remix-first/receipt.json': p['installed_receipt_sha256'],
             '/data/zx300-remix-first/complete': sha(b''),
             '/data/zx300-remix-native/backups.sha256': prior['backups']}
    for name, text in evidence(p).items():
        parent = '/data/zx300-remix-native' if name in ('boot.sha256','pending') else '/contents/RX'+prior['id']
        files[parent+'/'+name] = sha(text.encode('ascii'))
    return {n:token(v) for n,v in files.items()}


def history_command(restore_root, new_tx):
    need(re.fullmatch(r'/contents/ZX300-RESTORE-[0-9a-f]{16,32}', restore_root))
    need(re.fullmatch(r'/contents/ZX300-FIRST-[0-9a-f]{16}', new_tx))
    # The local history was recorded before the restore. Check those two
    # directories individually, preserving every other historical marker.
    return 'TX='+restore_root+'\n'+HISTORY_NATIVE.replace(
        'if test "$d" = "$TX"', 'if test "$d" = '+new_tx+' || test "$d" = "$TX"')


def hash_guard(path, digest):
    need(re.fullmatch(r'/[A-Za-z0-9_./@-]+',path) and '..' not in path)
    return 'test "$($B sha256sum '+path+' | $B cut -d " " -f1)" = '+token(digest)


SONY_ORIGINALS = {
    APP: STOCK[APP],
    '/system/vendor/sony/plugins/platforms/libqeglfs.so':STOCK['/system/vendor/sony/plugins/platforms/libqeglfs.so'],
    '/system/vendor/sony/lib/libTunerPlayerService.so':'e7e0937b20cf984027f9b4794222b492364007bc9f344f3b52e15ada936ea8b9',
    '/system/vendor/sony/lib/libAudioAnalyzerService.so':'6a7dfb2fa5aaa8d1556877b6b7e8c12f7486e0923531bdb3511814d050589839',
}


def factory_workdir(identity):
    return '/dev/shm/zx300-first-'+token(identity,16)


def factory_scratch_guards(identity):
    """Use the 64 MiB tmpfs from stock recovery init.rc, never rootfs or option2."""
    scratch=factory_workdir(identity)
    return [
        'test -d /dev/shm', 'test ! -L /dev/shm', 'test -w /dev/shm', 'test -x /dev/shm',
        # Extracted tools are executed in place. A directory on /dev, an
        # overlapping mount, or a noexec tmpfs cannot serve as scratch.
        """$B awk '$2=="/dev/shm" { n++; if ($3=="tmpfs" && $4 ~ /(^|,)rw(,|$)/ && $4 !~ /(^|,)(ro|noexec)(,|$)/) ok=1 } END { exit !(n==1 && ok) }' /proc/mounts""",
        'test ! -e '+scratch, 'test ! -L '+scratch,
        'scratch_df=$($B df -k /dev/shm)',
        """test "$($B printf '%s\\n' "$scratch_df" | $B awk '$NF=="/dev/shm" && $4 ~ /^[0-9]+$/ {print $4}')" -ge 65536""",
    ]


def factory_guards(source):
    """Validate pristine stock while /data and /system are mounted read-only.

    The USB scan cannot attest private history, interface bytes or battery.
    Abort before the existing bootstrap is allowed to modify the system.
    """
    need(set(source)=={'id','nonce','device_sha256','usb_serial_sha256','policy','model_id'})
    model_info(source['model_id'])
    need(source['policy'] in ('full','explicit-skip'))
    token(source['device_sha256'])
    token(source['usb_serial_sha256'])
    tx='/contents/ZX300-FIRST-'+token(source['id'],16)
    challenge=token(source['nonce'])
    checks=[
        LOCK,
        'test "$(/bin/nvpflag -x fup)" = 0x70555766',
        'test "$(/bin/nvpstr ufn)" = NW_WM_FW',
        'test -z "$($B pidof HgrmMediaPlayerApp || true)"',
        'capacity=$($B cat /sys/class/power_supply/battery/capacity)',
        'test "$capacity" -ge 50','test "$capacity" -le 100',
        'test "$($B cat /sys/class/block/mmcblk0p19/size)" = 1638400',
        'test "$($B cat /sys/class/block/mmcblk0p8/size)" = 32768',
        'test "$($B cat /sys/class/block/mmcblk0p9/size)" = 32768',
        'test "$($B readlink /emmc@android)" = /dev/block/mmcblk0p19',
        'test "$($B readlink /emmc@bootimg)" = /dev/block/mmcblk0p8',
        'test "$($B readlink /emmc@recovery)" = /dev/block/mmcblk0p9',
        'test -f "$TX/challenge"', 'test ! -L "$TX/challenge"',
        hash_guard(tx+'/challenge',sha(challenge.encode())),
        'test -f /contents/.zx300-remix-setup-token','test ! -L /contents/.zx300-remix-setup-token',
        hash_guard('/contents/.zx300-remix-setup-token',sha(challenge.encode())),
        hash_guard('/emmc@bootimg',BOOT), hash_guard('/emmc@android',SYSTEM),
        hash_guard('/system/xbin/busybox',BUSYBOX),
        'for path in /data/zx300-* /data/rockbox-zx300 /contents/RX* '
        '/contents/ZX300-* /contents/.zx300-* /contents/RemixDev-* /contents/CFW '
        '/contents/ZX300_REMIX_DISABLE /contents/.astrapod-zx300 '
        '/contents/NW_WM_FW.UPG.remix-part /system/vendor/sony/bin/ZX300NativeUI '
        '/system/vendor/sony/lib/libprotobuf.so.32; do',
        ' case "$path" in "$TX"|/contents/.zx300-native-update.lock|/contents/.zx300-remix-setup-token) continue;; esac',
        ' test ! -e "$path"; test ! -L "$path"', 'done',
        'for path in "$TX"/* "$TX"/.[!.]* "$TX"/..?*; do',
        ' if test "$path" = "$TX/challenge" || test "$path" = "$TX/bootstrap.UPG"; then continue; fi',
        ' test ! -e "$path"; test ! -L "$path"', 'done',
        'test "$($B df -k /system | $B awk \'END{print $4}\')" -ge 196608',
        'test "$($B df -k /data | $B awk \'END{print $4}\')" -ge 1024',
        *factory_scratch_guards(source['id']),
    ]
    for name,digest in sorted({**STOCK,**SONY_ORIGINALS}.items()):
        checks.extend(['test -f '+name,'test ! -L '+name,hash_guard(name,digest)])
    # Preserve the actual originals independently of the optional system image.
    checks.extend(['$B mkdir "$TX/sony-before"',
                   '(set -C; $B cat /proc/sys/kernel/random/boot_id > "$TX/first-boot-id")'])
    for name,digest in SONY_ORIGINALS.items():
        saved=tx+'/sony-before/'+name.split('/')[-1]
        checks.extend(['$B cp '+name+' '+saved,hash_guard(saved,digest)])
    checks.append('$B sync')
    return checks


def restore_guards(record, identity, full):
    files = restored_paths(record)
    tx = '/contents/ZX300-FIRST-'+token(identity,16)
    j = record['journal']
    need(identity != j['prior'] and identity != record['profile']['id'])
    challenge = token(record['challenge'])
    need(record['system_backup'] == ('full' if full else 'explicit-skip'))
    checks = [
        LOCK, 'test "$(/bin/nvpflag -x fup)" = 0x70555766',
        'test "$(/bin/nvpstr ufn)" = NW_WM_FW',
        'test -z "$($B pidof HgrmMediaPlayerApp || true)"',
        'capacity=$($B cat /sys/class/power_supply/battery/capacity)',
        'test "$capacity" -ge 50', 'test "$capacity" -le 100',
        'test "$($B cat /sys/class/block/mmcblk0p19/size)" = 1638400',
        'test "$($B cat /sys/class/block/mmcblk0p8/size)" = 32768',
        'test "$($B cat /sys/class/block/mmcblk0p9/size)" = 32768',
        'test -f "$TX/challenge"', 'test ! -L "$TX/challenge"',
        hash_guard(tx+'/challenge',sha(challenge.encode())),
        hash_guard('/emmc@bootimg',BOOT), hash_guard('/emmc@android',SYSTEM),
        'test ! -e /data/zx300-remix-first/rolled-back',
        'test ! -e /system/vendor/sony/bin/ZX300NativeUI',
        'test ! -e /contents/ZX300_REMIX_DISABLE',
        'test ! -e /contents/RX'+identity, 'test ! -e /contents/ZX300-Remix.request.'+identity,
        'test ! -e /data/zx300-remix-verified-'+j['prior'],
        'test -d /data/rockbox-zx300', 'test -f /data/rockbox-zx300/enabled',
        'test ! -L /data/rockbox-zx300', 'test ! -L /data/zx300-remix-first',
        'test ! -L /data/zx300-remix-native',
    ]
    for path,h in sorted(files.items()):
        checks.extend(['test -f '+path, 'test ! -L '+path, hash_guard(path,h)])
    checks.append('$B sha256sum -c /data/zx300-remix-native/backups.sha256 >/dev/null')
    cmd = history_command(j['remote'],tx)
    checks += ['test "$('+cmd+' | $B sha256sum | $B cut -d " " -f1)" = '+token(record['history_sha256'])]
    return checks
