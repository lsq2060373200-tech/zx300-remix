"""Target-bound stock-first EXE: pinned recovery bootstrap, then full deployment.

This is deliberately separate from the existing-Remix file-upgrade coordinator.
It never formats partitions, resets prior journals, or retries an update trigger.
The pinned upstream bootstrap writes boot; the normal-boot full installer keeps
its own checked originals and transaction. No network downloads or account reads.
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'installer'))
import setup_walkman_one as shared
from first_install.archive import file_sha, inspect
from first_install.recovery import verify_files, receipt_for, completed
from remix import require

FILES = {'NW_WM_FW.UPG', 'userdata.tar.gz', 'full.zip', 'scsitool.exe'}
PHASES = {'prepared', 'staging', 'staged', 'bootstrap-requested', 'bootstrap-ready',
          'installing', 'installed', 'activation-requested', 'verified'}


def sha(data): return hashlib.sha256(data).hexdigest()

def backup_policy(package, skip):
    # Earlier standalone bootstrap packages were explicit-skip only.
    mode=package.get('system_backup','explicit-skip')
    require(mode==('explicit-skip' if skip else 'full'),'Backup policy mismatch')
    return mode


def check_history(root, expected):
    directories = {n.split('/')[0] for n in expected}
    require({p.name for p in root.glob('ZX300-FW-*')} == directories, 'Unreconciled firmware transaction')
    actual = {}
    for name in directories:
        directory=root/name
        require(directory.is_dir() and not directory.is_symlink(), 'History directory link refused')
        for path in directory.rglob('*'):
            require(not path.is_symlink(), 'History link refused')
            if path.is_file(): actual[path.relative_to(root).as_posix()] = file_sha(path)
    require(actual == expected, 'Prior transaction inventory or bytes changed; preserve evidence')


def load_package(root):
    p = json.loads((Path(root) / 'package.json').read_text(encoding='utf-8'))
    require(p.get('schema') == 1 and p.get('route') == 'stock-first-bootstrap', 'Unsupported first-install route')
    require(set(p.get('files', {})) == FILES, 'Unexpected first-install package inventory')
    require(re.fullmatch('[0-9a-f]{16}', p.get('id', '')), 'Invalid package ID')
    require(p.get('model_id') == '0x23000004', 'Unvalidated target model')
    for key in ('device_sha256', 'usb_serial_sha256'):
        require(re.fullmatch('[0-9a-f]{64}', p.get(key, '')), 'Missing device binding')
    require(p.get('bootstrap_source_sha256') == shared.STOCK_UPG_SHA and p.get('bootstrap_revision') == 'checked-two-stage-v2', 'Unrecognized bootstrap provenance')
    require(p['files']['scsitool.exe'] == shared.SCSI['sha256'], 'Unrecognized USB tool')
    for name, digest in p['files'].items():
        path = Path(root) / name
        require(re.fullmatch('[0-9a-f]{64}', digest), 'Invalid payload digest')
        require(path.is_file() and not path.is_symlink() and file_sha(path) == digest, 'Damaged package: ' + name)
    inspect(Path(root) / 'full.zip')
    for name, digest in p.get('retained_history', {}).items():
        require(re.fullmatch(r'ZX300-FW-[0-9a-f]{16}/[A-Za-z0-9_./-]+', name) and '..' not in name, 'Unsafe history path')
        require(re.fullmatch('[0-9a-f]{64}', digest), 'Invalid history digest')
    return p


def stage_one(source, destination):
    source, destination = Path(source), Path(destination)
    expected = file_sha(source)
    require(not destination.is_symlink(), 'Staging link refused')
    if destination.exists():
        require(destination.is_file() and file_sha(destination) == expected, 'Foreign staged file; preserved')
        return
    part = destination.with_name(destination.name + '.part')
    require(not part.is_symlink(), 'Partial staging link refused')
    if part.exists():
        require(part.is_file() and file_sha(part) == expected, 'Incomplete/foreign partial file; preserved')
    else:
        with source.open('rb') as inp, part.open('xb') as out:
            shutil.copyfileobj(inp, out, 1024 * 1024)
            out.flush(); os.fsync(out.fileno())
        require(file_sha(part) == expected, 'Staged transfer checksum mismatch')
    require(not destination.exists(), 'Concurrent publication refused')
    part.rename(destination)


def advance(state, persist, ops):
    require(state.get('phase') in PHASES, 'Unknown first-install phase; preserve journal')
    def phase(value):
        state['phase'] = value
        state.setdefault('history', []).append({'phase': value, 'time': time.time()})
        persist()
        print(value, flush=True)
    if state['phase'] in ('prepared', 'staging'):
        phase('staging'); ops.stage(); phase('staged')
    if state['phase'] == 'staged':
        phase('bootstrap-requested')
        ops.trigger_bootstrap()
    if state['phase'] == 'bootstrap-requested':
        ops.wait_bootstrap(); phase('bootstrap-ready')
    if state['phase'] == 'bootstrap-ready':
        phase('installing'); ops.install(resume=False); phase('installed')
    elif state['phase'] == 'installing':
        ops.install(resume=True); phase('installed')
    if state['phase'] == 'installed':
        ops.verify_install(); phase('activation-requested'); ops.activate()
    if state['phase'] == 'activation-requested':
        ops.verify_boot(); phase('verified')


class Device(shared.full.FullDevice):
    # Old Windows ADB cannot open absolute Unicode paths. Keep argv separate and
    # use a relative filename in its actual Unicode working directory.
    def push(self, source, destination):
        source = Path(source).resolve()
        subprocess.run(self.prefix + ['push', source.name, destination], cwd=source.parent, check=True, timeout=900)
    def pull(self, source, destination):
        destination = Path(destination).resolve()
        subprocess.run(self.prefix + ['pull', source, destination.name], cwd=destination.parent, check=True, timeout=900, stdout=subprocess.DEVNULL)


class Operations:
    def __init__(self, bundle, work, package, state):
        self.bundle, self.work, self.p, self.s = Path(bundle), Path(work), package, state
        self.adb = str(runtime_dir() / 'adb/adb.exe')
        self.tool = self.bundle / 'scsitool.exe'
        self.target = self.bundle / 'full.zip'
        self.manifest = inspect(self.target)

    def volume(self):
        root = shared.volume(self.s.get('drive'), 'stock')
        drive = str(root)[:2]
        require(shared.model(self.tool, drive) == self.p['model_id'], 'Different physical model')
        require(sha(shared.usb_serial(self.tool, drive).encode()) == self.p['usb_serial_sha256'], 'Different USB player')
        self.s['drive'] = drive
        # A restored system can retain old transactions on internal storage.
        # Only exact explicitly bound evidence is accepted; nothing is deleted.
        check_history(root, self.p.get('retained_history', {}))
        require({p.name for p in root.glob('ZX300-FIRST-*')} <= {'ZX300-FIRST-'+self.p['id']},
                'Another first-install transaction exists; preserve and reconcile it')
        for name in ('.astrapod-zx300', 'ZX300-Remix-Backups', 'ZX300-Remix-Bootstrap-Backup'):
            require(not (root / name).exists(), 'Existing installation must be archived by the verified stock-restoration transaction: ' + name)
        return root

    def preflight(self):
        root = self.volume()
        for name in ('NW_WM_FW.UPG', 'userdata.tar.gz', 'userdata', 'steps', shared.TOKEN_FILE):
            require(not (root / name).exists(), 'Existing update content; reconcile before first installation: ' + name)
        need = shared.full.required_space(self.manifest)['/contents'] + 256 * 1024**2
        if self.p.get('system_backup')=='full':need+=838860800
        require(shutil.disk_usage(root).free > need, 'Insufficient internal storage for complete deployment')
        require(shutil.disk_usage(self.work).free > 2 * 1024**3, 'Insufficient host staging space')
        return {'passed': True, 'route': self.p['route'], 'model': self.p['model_id'],
                'system_interfaces': 'checked by recovery before bootstrap writes', 'flash_started': False,
                'system_backup': self.p.get('system_backup','explicit-skip'), 'full_components': len(self.manifest['files'])}

    def check_sony_destination(self, root):
        if self.s.get('transport') != 'sony':
            return
        # Repeat the router's checks after volume discovery, including on
        # resume. A new pending request must never become a fresh install.
        allowed = {shared.TOKEN_FILE.lower(), 'zx300-first-' + self.p['id']}
        allowed.update(name.split('/')[0].lower() for name in self.p.get('retained_history', {}))
        for entry in root.iterdir():
            name = entry.name.lower()
            if name.startswith(('rx', 'zx300-', '.zx300-', 'nw_wm_fw.upg')):
                require(name in allowed, 'Existing transaction before Sony transfer')

    def stage(self):
        root = self.volume()
        self.check_sony_destination(root)
        for name in ('userdata', 'userdata.tar.gz', 'steps'):
            require(not (root / name).exists(), 'Unexpected prior bootstrap state')
        tx = root / ('ZX300-FIRST-' + self.p['id'])
        require(not tx.is_symlink(), 'Bootstrap transaction link refused')
        tx.mkdir(exist_ok=True)
        require({p.name for p in tx.iterdir()} <= {'bootstrap.UPG', 'bootstrap.UPG.part'}, 'Unknown bootstrap transaction content')
        stage_one(self.bundle / 'NW_WM_FW.UPG', tx / 'bootstrap.UPG')
        if self.s.get('transport')!='sony':
            stage_one(self.bundle / 'NW_WM_FW.UPG', root / 'NW_WM_FW.UPG')
        token = self.work / 'token'
        if not token.exists():
            with token.open('xb') as f:
                f.write(self.s['token'].encode()); f.flush(); os.fsync(f.fileno())
        require(token.read_text() == self.s['token'], 'Host challenge changed')
        stage_one(token, root / shared.TOKEN_FILE)
        shared.flush_volume(self.s['drive'])

    def trigger_bootstrap(self):
        root = self.volume()
        require((root / shared.TOKEN_FILE).read_text() == self.s['token'], 'Challenge changed')
        require(file_sha(root / ('ZX300-FIRST-' + self.p['id']) / 'bootstrap.UPG') == self.p['files']['NW_WM_FW.UPG'], 'Preserved bootstrap changed')
        if self.s.get('transport')=='sony':
            # The protected Sony application alone copies and activates the UPG.
            # The launch intent has already been made durable by advance().
            target=ROOT/'Data/Device/NW_WM_FW.UPG'
            self.check_sony_destination(root)
            require(not target.is_symlink() and file_sha(target)==self.p['files']['NW_WM_FW.UPG'],
                    'Sony payload changed before launch')
            shared.flush_volume(self.s['drive'])
            child=subprocess.Popen([str(ROOT/'SoftwareUpdateTool.exe')],cwd=ROOT)
            child.wait()
            return  # The process exit code cannot establish success. Verify the boot.
        require(file_sha(root / 'NW_WM_FW.UPG') == self.p['files']['NW_WM_FW.UPG'], 'Bootstrap changed after staging')
        shared.flush_volume(self.s['drive'])
        shared.command([self.tool, '-c', '-s', 'nw-zx300', self.s['drive'], 'do_fw_upgrade'])

    def device(self):
        require(self.s.get('serial') and sha(self.s['serial'].encode()) == self.p['device_sha256'], 'Missing original ADB identity')
        d = Device(self.s['serial'], self.adb)
        require(shared.full.check(d, False) == self.p['model_id'], 'Different normal-boot player')
        shared.full.storage_ready(d)
        return d

    def wait_bootstrap(self):
        state = {'token': self.s['token'], 'model': self.p['model_id'], 'base': 'stock'}
        d = shared.wait_adb(self.adb, state, 900)
        require(sha(d.prefix[-1].encode()) == self.p['device_sha256'], 'Different ADB identity after bootstrap')
        self.s['serial'] = d.prefix[-1]
        d = self.device()
        tx='/contents/ZX300-FIRST-'+self.p['id']
        d.shell('test -f '+tx+'/stage2-committed')
        require(d.shell('/bin/nvpflag -x fup') == '0xFFFFFFFF' and
                d.shell('/bin/nvpflag -x fur') == '0x4C504D43', 'Recovery has not reported a completed update')
        d.shell('(cd '+tx+'; /xbin/busybox sha256sum -c boot-after.sha256)')
        d.shell('size=$(/xbin/busybox stat -c %s '+tx+'/steps/3.updateBootImg/boot); '+
                'test "$(/xbin/busybox head -c "$size" /emmc@bootimg | /xbin/busybox sha256sum | /xbin/busybox cut -d \' \' -f1)" = '+
                '"$(/xbin/busybox sha256sum '+tx+'/steps/3.updateBootImg/boot | /xbin/busybox cut -d \' \' -f1)"')
        remote = '/contents/ZX300-Remix-Bootstrap-Backup/' + self.s['token'] + '/boot-before.img'
        directory = self.work / 'bootstrap-backup'; directory.mkdir(exist_ok=True)
        local = directory / 'boot-before.img'
        if not local.exists(): d.pull(remote, local)
        require(local.stat().st_size == 16777216, 'Unexpected original boot backup length')
        require(d.shell(shared.full.B + ' sha256sum ' + remote).split()[0] == file_sha(local), 'Boot backup mismatch')
        self.s['boot_backup_sha256'] = file_sha(local)
        if self.s.get('system_backup')=='full':
            d.shell('(cd '+tx+'; test ! -L system-before.img && test ! -L system-before.sha256 && '
                    'test "$(/xbin/busybox stat -c %s system-before.img)" = 838860800 && '
                    '/xbin/busybox sha256sum -c system-before.sha256)')
            self.s['system_backup_sha256']=d.shell(shared.full.B+' sha256sum '+tx+'/system-before.img').split()[0]

    def install(self, resume=False):
        d = self.device()
        require(d.shell('cat /contents/' + shared.TOKEN_FILE) == self.s['token'], 'Different setup challenge')
        boot = self.work / 'bootstrap-backup/boot-before.img'
        require(boot.is_file() and file_sha(boot) == self.s['boot_backup_sha256'], 'Original boot backup changed')
        if resume:
            shared.full.resume_install(d, self.target, self.work / 'remix-backup', True)
        else:
            shared.full.install(d, self.target, self.work / 'remix-backup', False)
            shared.full.idle(d)
            shared.full.install(d, self.target, self.work / 'remix-backup', True)

    def verify_install(self):
        d = self.device()
        backup = self.work / 'remix-backup'
        receipt = receipt_for(d, self.target, backup, self.p['model_id'])
        completed(d, self.manifest, receipt, backup)
        verify_files(d, {'/' + n: f['sha256'] for n, f in self.manifest['files'].items()})
        if self.s['phase']=='installed':
            self.s['before_activation_boot_id']=d.shell('cat /proc/sys/kernel/random/boot_id')

    def activate(self):
        d = self.device()
        subprocess.run(d.prefix + ['reboot'], check=True, timeout=30)

    def verify_boot(self):
        d = Device(self.s['serial'], self.adb)
        previous=self.s.get('before_activation_boot_id')
        require(previous, 'Missing original boot identity; do not repeat activation')
        deadline=time.monotonic()+300
        d.shell_timeout=10
        while time.monotonic()<deadline:
            try:
                current=d.shell('cat /proc/sys/kernel/random/boot_id')
                if current and current!=previous:break
            except (ValueError,subprocess.SubprocessError):pass
            time.sleep(2)
        else:raise ValueError('No new normal boot observed; preserve activation journal')
        shared.wait_activation(d, 300)
        self.verify_install()
        self.s['verified_boot_id']=current


@contextlib.contextmanager
def lock(work):
    work.mkdir(parents=True, exist_ok=True)
    with (work / 'host.lock').open('a+b') as f:
        f.seek(0); f.write(b'0'); f.flush(); f.seek(0)
        if os.name == 'nt':
            import msvcrt
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


@contextlib.contextmanager
def device_lock(identity):
    """Serialize different first-install EXEs targeting this physical player."""
    if os.name != 'nt':
        yield
        return
    import ctypes
    from ctypes import wintypes as w
    kernel=ctypes.WinDLL('kernel32',use_last_error=True)
    kernel.CreateMutexW.argtypes=[w.LPVOID,w.BOOL,w.LPCWSTR];kernel.CreateMutexW.restype=w.HANDLE
    kernel.WaitForSingleObject.argtypes=[w.HANDLE,w.DWORD];kernel.WaitForSingleObject.restype=w.DWORD
    kernel.ReleaseMutex.argtypes=[w.HANDLE];kernel.CloseHandle.argtypes=[w.HANDLE]
    handle=kernel.CreateMutexW(None,False,'Local\\ZX300RemixFirst-'+identity)
    require(handle, 'Cannot acquire device coordinator mutex')
    acquired=False
    try:
        acquired=kernel.WaitForSingleObject(handle,0) in (0,128)
        require(acquired,'Another first-install coordinator owns this player')
        yield
    finally:
        if acquired:kernel.ReleaseMutex(handle)
        kernel.CloseHandle(handle)


def runtime_dir():
    return ROOT / ('runtime/compat' if sys.version_info[:2]==(3,8) else 'runtime')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    group = parser.add_mutually_exclusive_group()
    for name in ('check-package', 'preflight', 'apply', 'resume', 'status'): group.add_argument('--' + name, action='store_true')
    parser.add_argument('--skip-system-backup', action='store_true')
    parser.add_argument('--sony-transfer',action='store_true')
    args = parser.parse_args()
    bundle = ROOT / 'bundle'; package = load_package(bundle)
    if args.sony_transfer:
        # Validate both offline components before staging, even on a resume.
        # "adb version" does not start a daemon or interact with USB.
        subprocess.run([str(runtime_dir()/'adb/adb.exe'),'version'],check=True,
                       timeout=15,capture_output=True,creationflags=0x08000000)
    if args.check_package:
        print(json.dumps({'package_checked': True, 'route': package['route'], 'flash_started': False})); return
    with device_lock(package['device_sha256']), lock(args.work):
        journal = args.work / 'journal.json'
        state = json.loads(journal.read_text(encoding='utf-8')) if journal.exists() else None
        if state:
            require(state.get('package_sha256') == file_sha(bundle / 'package.json') and state.get('phase') in PHASES, 'Journal/package mismatch')
            require(state.get('transport','direct')==('sony' if args.sony_transfer else 'direct'),'Installation transport changed')
        if args.status:
            print(json.dumps(state or {'phase': 'not-started'}, ensure_ascii=False)); return
        if not state:
            require(not args.resume, 'No original transaction to resume')
            state = {'schema': 1, 'phase': 'prepared', 'package_sha256': file_sha(bundle / 'package.json'),
                     'transport':'sony' if args.sony_transfer else 'direct',
                     'token': os.urandom(32).hex(), 'system_backup': package.get('system_backup','explicit-skip')}
            ops = Operations(bundle, args.work, package, state)
            result = ops.preflight(); print(json.dumps(result), flush=True)
            if not args.apply: return
            backup_policy(package,args.skip_system_backup)
            shared.save(journal, state)
        else:
            require(args.resume, 'Existing transaction: use --status or --resume, never repeat --apply')
            require(state.get('system_backup')==backup_policy(package,args.skip_system_backup),'Backup policy mismatch')
            ops = Operations(bundle, args.work, package, state)
        advance(state, lambda: shared.save(journal, state), ops)


if __name__ == '__main__':
    try: main()
    except Exception as exc:
        print('STOPPED: ' + str(exc) + '; preserve journals and backups, no automatic reflash.', file=sys.stderr)
        sys.exit(1)
