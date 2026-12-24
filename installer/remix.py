#!/usr/bin/env python3
"""ZX300 Remix: allowlisted, reversible UI updates for an existing r15 port.
No root exploits, partition writes, account imports or firmware images.
"""
from device_text import write_lf
from pathlib import Path
import argparse, hashlib, json, os, re, shlex, subprocess, sys, tempfile, time, zipfile
BASE = '/system/vendor/rockbox-zx300'
STORE = '/contents/.wiliwili-zx300/resources/xml'
TARGETS = {
 'sony-cloud-body.js': BASE + '/sony-cloud-body.js',
 'player_activity_zx300.xml': STORE + '/activity/player_activity_zx300.xml',
 'video_view_zx300.xml': STORE + '/views/video_view_zx300.xml',
 'main_zx300.xml': STORE + '/activity/main_zx300.xml',
 'setting_zx300.xml': STORE + '/activity/setting_zx300.xml',
 'home_tab_zx300.xml': STORE + '/fragment/home_tab_zx300.xml',
}
PROBE = BASE + '/libremix_qml_probe.so'
# Older installations may still carry the previous unstripped or stripped
# builds. Keep those hashes accepted so an in-place update can replace the
# probe with the current build.
PROBE_SHA256 = {
 'e7569e980f2cdd038267aaa6d83710073c884b81977baa7d74e77517af57bca9',
 '37bcc5f9871e8c4439f653ec0515f4134b87dc82a1523a158db5826d7eb67356',
 '7d3499b06469a3959e9de10ccbc916645931c74f49e89f8f83d432cc954efab4',
 '77f124c509bd32927cfec5330eebfaac03357b8b7361a1ce7031bc61d48bd538',
}
REQUIRED = {
 '/system/vendor/sony/plugins/platforms/libqeglfs.so': '3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7',
 BASE + '/libremix_qml_probe.so': '77f124c509bd32927cfec5330eebfaac03357b8b7361a1ce7031bc61d48bd538',
 BASE + '/launcher': 'a1b4f6d2863198978f12103da318bb153ca47dc09350d097a1339098e9498910',
 BASE + '/wiliwili-controller': '0184b03f7f3d84d74742ae02939709d3e871b538fd56616d875ed8355a876711',
 BASE + '/network/cloud-player': '5351de9a903d7f728a8ae0dacd3afa3c2652d23151a9dc9d70883f3121f5366a',
}
B = '/system/xbin/busybox'
LIMIT = 8 * 1024 * 1024

def sha(data): return hashlib.sha256(data).hexdigest()
def require(ok, message):
    if not ok: raise ValueError(message)

def read_bundle(path):
    with zipfile.ZipFile(path) as z:
        names = z.namelist()
        require(len(names) == len(set(names)), 'Duplicate ZIP entries')
        require(sum(i.file_size for i in z.infolist()) <= LIMIT, 'Bundle exceeds limit')
        require(all(not (i.external_attr >> 16 & 0o170000) == 0o120000 for i in z.infolist()), 'Symlink entry')
        manifest = json.loads(z.read('manifest.json'))
        require(manifest.get('schema') == 1 and manifest.get('kind') == 'existing-r15-ui-update', 'Unsupported bundle')
        files = manifest.get('files', {})
        require(set(files) == set(TARGETS), 'Missing or unexpected payload')
        require(set(names) == {'manifest.json'} | {'payload/' + n for n in files}, 'Unlisted ZIP entries')
        result = {}
        for n, spec in files.items():
            data = z.read('payload/' + n)
            require(spec.get('target') == TARGETS[n], 'Unexpected install target')
            require(spec.get('size') == len(data) and spec.get('sha256') == sha(data), 'Checksum mismatch: ' + n)
            result[n] = data
        return manifest, result

class Device:
    def __init__(self, serial=None, adb='adb'):
        self.adb = adb
        if not serial:
            lines = subprocess.check_output([adb, 'devices'], text=True).splitlines()[1:]
            devices = [x.split()[0] for x in lines if len(x.split()) == 2 and x.split()[1] == 'device']
            require(len(devices) == 1, 'Use --serial SERIAL: expected exactly one connected ADB device')
            serial = devices[0]
        self.prefix = [adb, '-s', serial]
    def shell(self, script):
        # Old Sony adb does not reliably forward shell exit codes. Require a trailer.
        wrapped = '( ' + script + '\n); rc=$?; echo __ZXREMIX_RC_${rc}__'
        p = subprocess.run(self.prefix + ['shell', wrapped], capture_output=True, text=True, timeout=120)
        out = p.stdout.replace('\r', '')
        require(p.returncode == 0 and out.rstrip().endswith('__ZXREMIX_RC_0__'), 'Device command failed: ' + (out + p.stderr)[-1500:])
        return out.rsplit('__ZXREMIX_RC_', 1)[0].strip()
    def push(self, local, remote):
        subprocess.run(self.prefix + ['push', str(local), remote], check=True, stdout=subprocess.DEVNULL, timeout=120)


def doctor(d):
    require(d.shell(B + ' id -u') == '0', 'Root ADB is required; stock firmware is not supported')
    cmdline = d.shell('cat /proc/cmdline')
    require('icx_pm_helper.icx_modelid=0x23000004' in cmdline.split(), 'Only validated ZX300A model 0x23000004 is supported')
    for p, expected in REQUIRED.items():
        got = d.shell(B + ' sha256sum ' + shlex.quote(p)).split()[0]
        if p == PROBE:
            require(got in PROBE_SHA256, 'Unsupported/missing prerequisite: ' + p + '. This is an r15 UI update, not a clean installer.')
        else:
            require(got == expected, 'Unsupported/missing prerequisite: ' + p + '. This is an r15 UI update, not a clean installer.')
    for p in TARGETS.values(): d.shell('test -f ' + shlex.quote(p) + ' && test ! -L ' + shlex.quote(p))
    mounts = d.shell('cat /proc/mounts')
    require(any(len(x.split()) >= 4 and x.split()[1] == '/system' and 'ro' in x.split()[3].split(',') for x in mounts.splitlines()), '/system must start read-only')
    print('ZX300A model / root ADB / existing r15 prerequisites: PASS')


def quiescent(d):
    d.shell('test ! -e /tmp/zx300-wiliwili/active && test ! -e /tmp/zx300-ui && '
            'test -z "$(' + B + ' pidof wiliwili rockbox.sony)"')
    d.shell('for f in /proc/asound/card0/pcm*p/sub0/status; do '
            'test "$(cat "$f")" = closed || exit 1; done')


def transaction(stage, backup):
    """Execute on-device, so host disconnects cannot interrupt halfway through a loop.
    Keep a durable backup and journal; power-loss recovery is an explicit rollback.
    All paths are from the fixed allowlist, never from an archive's shell text.
    """
    lines = [f'''#!/system/xbin/busybox sh
set -eu
B={B}
BASE={BASE}
STAGE={shlex.quote(stage)}
BACKUP={shlex.quote(backup)}
LOCK=/data/zx300-remix-install.lock
umask 077
test "$($B id -u)" = 0
$B grep -q 'icx_pm_helper.icx_modelid=0x23000004 ' /proc/cmdline
test ! -e /tmp/zx300-wiliwili/active
test ! -e /tmp/zx300-ui
for f in /proc/asound/card0/pcm*p/sub0/status; do test "$($B cat "$f")" = closed; done
cd "$STAGE"
$B sha256sum -c SHA256SUMS
$B mkdir "$LOCK"
mounted=0
changed=0
restart=0
success=0
cleanup() {{
 rc=$?
 trap - EXIT HUP INT TERM
 set +e
 if test "$changed" = 1 && test "$success" = 0; then
   while read n target; do
     $B cp -p "$BACKUP/$n" "$target.zxremix-restore" && $B mv "$target.zxremix-restore" "$target" || rc=1
   done < "$BACKUP/targets"
 fi
 $B sync
 if test "$mounted" = 1; then $B mount -o remount,ro /system || rc=1; fi
 if test "$restart" = 1; then "$BASE/launcher" || rc=1; fi
 $B rmdir "$LOCK" || rc=1
 exit "$rc"
}}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
# Never kill an unrelated process whose PID has been recycled.
if test -s /tmp/zx300-launcher.pid; then
 read p < /tmp/zx300-launcher.pid
 case "$p" in ''|*[!0-9]*) exit 2;; esac
 test "$($B cat /proc/$p/comm)" = launcher
 restart=1
 kill "$p"
 n=0
 while kill -0 "$p" 2>/dev/null; do
   n=$((n+1)); test "$n" -le 60; $B usleep 100000
 done
fi
''']
    # Backup is established in full before the first target write, never overwritten.
    lines.append('test ! -e "$BACKUP"\n$B mkdir -p "$BACKUP"\n')
    for n, target in TARGETS.items():
        lines.append(f'$B cp -p {shlex.quote(target)} "$BACKUP/{n}"\n$B cmp {shlex.quote(target)} "$BACKUP/{n}"\n')
    lines.append("cat > \"$BACKUP/targets\" <<'END_TARGETS'\n" + ''.join(f'{n} {p}\n' for n,p in TARGETS.items()) + 'END_TARGETS\n')
    lines.append('(cd "$BACKUP"; $B sha256sum ' + ' '.join(TARGETS) + ' > SHA256SUMS)\n$B touch "$BACKUP/prepared"\n$B sync\n')
    lines.append('$B mount -o remount,rw /system\nmounted=1\nchanged=1\n')
    for n, target in TARGETS.items():
        lines.append(f'''$B cp "$STAGE/{n}" {shlex.quote(target + '.zxremix-new')}
$B chmod "$($B stat -c %a "$BACKUP/{n}")" {shlex.quote(target + '.zxremix-new')}
$B cmp "$STAGE/{n}" {shlex.quote(target + '.zxremix-new')}
$B mv {shlex.quote(target + '.zxremix-new')} {shlex.quote(target)}
$B cmp "$STAGE/{n}" {shlex.quote(target)}
''')
    lines.append('''$B sync
$B mount -o remount,ro /system
mounted=0
$B touch "$BACKUP/complete"
$B sync
success=1
echo ZXREMIX_TRANSACTION_OK
''')
    return ''.join(lines)


def install(d, payload, apply):
    doctor(d)
    if not apply:
        print('Dry run: bundle and prerequisites validated; no files written and no playback stopped.')
        print('Close wiliwili/AstraPod and stop audio before running again with --apply.')
        return
    quiescent(d)
    # /data is small. Backups remain local and private, not uploaded to GitHub.
    needed = sum(len(x) for x in payload.values()) * 3 // 1024 + 2048
    free = int(d.shell(B + " df -k /data | " + B + " awk 'END{print $4}'"))
    require(free > needed, 'Not enough /data space for verified backup; move old backups yourself')
    tag = time.strftime('%Y%m%d-%H%M%S', time.gmtime()) + '-' + os.urandom(3).hex()
    stage = '/data/zx300-remix-stage-' + tag
    backup = '/data/zx300-remix-backups/' + tag
    d.shell(B + ' mkdir -m 700 ' + stage)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        for n,data in payload.items(): (tmp/n).write_bytes(data)
        write_lf(tmp/'transaction.sh',transaction(stage, backup))
        sums = ''.join(sha((tmp/n).read_bytes()) + '  ' + n + '\n' for n in list(payload) + ['transaction.sh'])
        write_lf(tmp/'SHA256SUMS',sums)
        for p in tmp.iterdir(): d.push(p, stage + '/' + p.name)
        result = d.shell(B + ' sh ' + stage + '/transaction.sh')
        require('ZXREMIX_TRANSACTION_OK' in result, 'Missing completion marker; inspect backup before retrying')
    d.shell(B + ' rm -rf ' + stage)
    print('Installed and /system restored read-only. Rollback ID:', tag)


def rollback(d, tag, apply):
    require(re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9a-f]{6}', tag), 'Invalid backup ID')
    doctor(d)
    backup = '/data/zx300-remix-backups/' + tag
    d.shell('test -f ' + backup + '/prepared && cd ' + backup + ' && ' + B + ' sha256sum -c SHA256SUMS')
    if not apply:
        print('Rollback backup checksums: PASS. Use --apply to restore.'); return
    # Read only fixed text payloads; no account files or arbitrary backup targets.
    payload={n:d.shell(B + ' base64 ' + backup + '/' + n) for n in TARGETS}
    import base64
    install(d, {n:base64.b64decode(v) for n,v in payload.items()}, True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--serial', default=os.environ.get('ZX300_SERIAL'))
    p.add_argument('--adb', default='adb')
    sub=p.add_subparsers(dest='command', required=True)
    sub.add_parser('doctor')
    i=sub.add_parser('install'); i.add_argument('bundle',type=Path); i.add_argument('--apply',action='store_true')
    r=sub.add_parser('rollback');r.add_argument('backup_id');r.add_argument('--apply',action='store_true')
    args=p.parse_args()
    payload=None
    if args.command=='install': _,payload=read_bundle(args.bundle) # verify before contacting hardware
    d=Device(args.serial,args.adb)
    if args.command=='doctor':doctor(d)
    elif args.command=='install':install(d,payload,args.apply)
    else:rollback(d,args.backup_id,args.apply)

if __name__=='__main__':
    try:main()
    except (ValueError,KeyError,OSError,subprocess.SubprocessError,zipfile.BadZipFile) as e:
        print('Stopped:',e,file=sys.stderr);sys.exit(1)
