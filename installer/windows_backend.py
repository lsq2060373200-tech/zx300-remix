"""Offline GUI backend. Stock-only bootstrap; no automatic StockRevert flashing."""
from pathlib import Path
import argparse
import contextlib
import ctypes
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import time
import setup_walkman_one as shared
import remix_uninstall
import maintenance
import firmware
from first_install import offline
from first_install.archive import file_sha, inspect
from remix import require

ROOT = Path(__file__).resolve().parents[1]
BACKUP_BYTES = 2885156864  # WBRt v1.0.9: system region, NOT the complete music volume.
STOCK_PLAYER = firmware.STOCK_PLAYER
W1_PLAYER = firmware.W1_PLAYER
STREAM = sys.stdout


class AuditIncomplete(ValueError):
    """The read-only report is saved, but public component verification did not pass."""


def event(kind, **values):
    STREAM.write(json.dumps(dict(kind=kind, **values), ensure_ascii=True) + '\n'); STREAM.flush()


def phase(title, progress=0, detail=''):
    event('phase', title=title, progress=progress, detail=detail)


class LogWriter(io.TextIOBase):
    def __init__(self): self.pending = ''
    def write(self, value):
        self.pending += value
        while '\n' in self.pending:
            line, self.pending = self.pending.split('\n', 1)
            if line.strip(): event('log', message=line.rstrip())
        return len(value)
    def flush(self):
        if self.pending: event('log', message=self.pending); self.pending = ''


@contextlib.contextmanager
def lock(work):
    work.mkdir(parents=True, exist_ok=True)
    with (work / 'windows-operation.lock').open('a+b') as f:
        f.seek(0)
        if sys.platform == 'win32':
            import msvcrt
            if not f.read(1): f.write(b'0'); f.flush()
            f.seek(0)
            try: msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError: raise ValueError('另一个安装窗口正在操作此工作目录，请等待它结束。')
            try: yield
            finally: f.seek(0); msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            try: yield
            finally: fcntl.flock(f, fcntl.LOCK_UN)


@contextlib.contextmanager
def device_lock():
    if sys.platform != 'win32':
        yield; return
    from ctypes import wintypes
    k=ctypes.WinDLL('kernel32',use_last_error=True)
    k.CreateMutexW.argtypes=[wintypes.LPVOID,wintypes.BOOL,wintypes.LPCWSTR]
    k.CreateMutexW.restype=wintypes.HANDLE
    k.WaitForSingleObject.argtypes=[wintypes.HANDLE,wintypes.DWORD]
    k.ReleaseMutex.argtypes=[wintypes.HANDLE];k.CloseHandle.argtypes=[wintypes.HANDLE]
    h=k.CreateMutexW(None,False,'Global\\ZX300RemixInstallerDevice')
    require(h,'Cannot create installer operation lock')
    acquired=False
    try:
        acquired=k.WaitForSingleObject(h,0) in (0,0x80)
        require(acquired,'Another ZX300 installer is active; wait for it to finish.')
        yield
    finally:
        if acquired:k.ReleaseMutex(h)
        k.CloseHandle(h)


def save(path, value):
    p = path.with_suffix('.new')
    with p.open('w', encoding='utf-8') as f:
        json.dump(value, f, ensure_ascii=False, indent=2); f.flush(); os.fsync(f.fileno())
    os.replace(p, path)


def cmd(argv, timeout=30):
    p = subprocess.run([str(x) for x in argv], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=timeout,
                       creationflags=0x08000000 if sys.platform == 'win32' else 0)
    require(p.returncode == 0, '设备读取失败，请检查 USB、驱动或管理员权限。没有自动重试刷写。')
    return p.stdout


def tool(): return offline.dependency(shared.SCSI['sha256'])
def adb(): return ROOT / 'runtime/adb/adb.exe'


def volumes():
    require(sys.platform == 'win32', '设备操作需要 Windows。')
    mask = ctypes.windll.kernel32.GetLogicalDrives()
    return [Path(chr(c)+':\\') for c in range(65, 91) if mask & (1 << (c-65)) and (Path(chr(c)+':\\')/'MUSIC').is_dir()]


def classify(*, cfw=False, stock_marker=False, player_md5='', player_sha256='', wampy=False, remix=False, revision=''):
    if remix: return 'installed'
    if stock_marker or player_md5 in W1_PLAYER: return 'walkman-one'
    if firmware.accepted(player_md5,player_sha256): return 'wampy-ready' if wampy else 'stock'
    if cfw: return 'walkman-one-markers'
    # USB revision is supporting evidence, not proof of a stock system image.
    if revision.strip() in ('2.02', '0202'): return 'stock-candidate'
    return 'unknown'


def read_volume(root):
    scsi = tool(); drive = str(root)[:2]
    model = shared.model(scsi, drive); serial = shared.usb_serial(scsi, drive)
    try: info = cmd([scsi, '-c', drive, 'get_dev_info'])
    except (ValueError, OSError, subprocess.SubprocessError): info = ''
    # This is the USB inquiry revision, not an authoritative Sony firmware version.
    info = re.sub(r'\x1b\[[0-9;]*m', '', info)
    m = re.search(r'^[ \t]*Product revision:[ \t]*([^\r\n]*)', info, re.M)
    revision = m.group(1).strip() if m else ''
    kind = classify(cfw=(root/'CFW').exists(), revision=revision,
                    remix=any((root/n).exists() for n in ('.astrapod-zx300', 'ZX300-Remix-Backups')))
    return {'mode': 'storage', 'drive': drive, 'model_id': model, 'model': shared.MODEL_IDS[model],
            'identity': serial, 'kind': kind, 'revision': revision, 'revert_dir': str(root/'CFW/StockRevert') if (root/'CFW/StockRevert').is_dir() else ''}


def read_adb(serial):
    d = shared.full.FullDevice(serial, str(adb())); d.shell_timeout = 15
    line = d.shell('cat /proc/cmdline')
    ids = re.findall(r'(?:^|\s)icx_pm_helper.icx_modelid=(0x[0-9a-fA-F]+)(?=\s|$)', line)
    require(len(ids)==1 and ids[0] in shared.MODEL_IDS, '连接的 ADB 设备不是受支持的物理 ZX300。')
    require(d.shell(shared.full.B+' id -u')=='0', 'ADB 已连接，但没有 Wampy 所需 root 权限。')
    markers = d.shell("for p in /opt2/stock/conf_bk /system/vendor/unknown321/bin/wampy /data/zx300-remix-first/complete /data/zx300-remix-first/rolled-back /data/zx300-remix-first /system/vendor/rockbox-zx300 /system/vendor/sony/lib/libzx300_display_r7.so; do if test -e \"$p\"; then echo \"$p\"; fi; done").splitlines()
    md5 = d.shell(shared.full.B+' md5sum /system/vendor/sony/bin/HgrmMediaPlayerApp').split()[0]
    player_sha256=''
    if md5==firmware.ZX300_202_MD5:
        fields=d.shell(shared.full.B+' sha256sum '+firmware.PLAYER).split();player_sha256=fields[0] if fields else ''
    installed = any(p in markers for p in ('/data/zx300-remix-first', '/data/zx300-remix-first/complete', '/system/vendor/rockbox-zx300', '/system/vendor/sony/lib/libzx300_display_r7.so'))
    install_state = ('rolled-back' if '/data/zx300-remix-first/rolled-back' in markers else
                     'managed' if '/data/zx300-remix-first/complete' in markers else
                     'incomplete' if '/data/zx300-remix-first' in markers else 'legacy' if installed else '')
    kind = classify(stock_marker='/opt2/stock/conf_bk' in markers, player_md5=md5,player_sha256=player_sha256,
                    wampy='/system/vendor/unknown321/bin/wampy' in markers, remix=installed)
    return {'mode': 'adb', 'serial': serial, 'identity': serial, 'model_id': ids[0], 'model': shared.MODEL_IDS[ids[0]],
            'kind': kind, 'install_state': install_state, 'player_md5':md5,'player_sha256':player_sha256,
            'base_firmware':classify(stock_marker='/opt2/stock/conf_bk' in markers,player_md5=md5,player_sha256=player_sha256),
            'revision': 'Sony executable hash observed', 'revert_dir': ''}


def detect():
    phase('正在检测 USB ADB', .05, '只读取连接状态，不会开始安装或重启。')
    adb_problem = ''
    try: rows = cmd([adb(), 'devices']).splitlines()
    except (OSError, ValueError, subprocess.SubprocessError):
        rows = []; adb_problem = 'ADB 暂不可用，已改用存储接口检测。'
    connected = [r.split() for r in rows if len(r.split()) >= 2 and r.split()[1] in ('device','offline','unauthorized','recovery','sideload')]
    require(len(connected) <= 1, '检测到多台 ADB 设备，请断开其他手机或播放器后重新检测。未选择任何设备。')
    if connected and connected[0][1] == 'device':
        phase('通过 ADB 核对 ZX300 与现有安装', .15)
        value = read_adb(connected[0][0])
        # ADB is independently bound to the physical model and its explicit serial.
        # Never assume that a MUSIC volume belongs to it, or write via that volume.
        try: value['storage_volumes_present'] = bool(volumes())
        except (OSError, ValueError): value['storage_volumes_present'] = False
        return value
    roots = volumes()
    candidates = []
    for root in roots:
        try: candidates.append(read_volume(root))
        except (OSError, ValueError, subprocess.SubprocessError):
            event('log', message='一个 MUSIC 卷未通过 ZX300 型号或序列号识别，未选择该卷。')
    require(len(candidates) <= 1, '检测到多个有效 ZX300 存储接口，无法唯一选择。请只保留一台播放器的内部存储。')
    if candidates:
        value = candidates[0]
        value['connection_note'] = adb_problem or ('ADB 尚未就绪；本次只通过已核实的存储接口检测。' if connected else '')
        return value
    require(not connected, 'ADB 处于 '+(connected[0][1] if connected else '')+' 状态。请重新连接 USB 或完成授权；未执行安装。')
    require(not roots, '发现 MUSIC 存储卷，但未读到受支持的 ZX300 型号和序列号。请连接内部存储、允许管理员权限后重新检测。')
    return {'kind': 'disconnected', 'model': '未连接', 'mode': 'none', 'connection_note': adb_problem}


def show_device(value):
    texts = {'stock-candidate': 'USB 版本符合 Sony 2.02。尚未读取系统文件；安装前需确认原厂状态，机上还会再次校验。',
             'stock': '已通过 Sony 原厂程序哈希检查。', 'wampy-ready': '原厂 + Wampy / root ADB 已就绪，可直接备份安装 Remix。',
             'walkman-one': '检测到 Walkman One。请先使用与当前固件匹配的 StockRevert 恢复原厂，再重新检测。',
             'walkman-one-markers': '检测到 CFW 标记或残留，不能认定为原厂。请按对应 StockRevert 说明恢复后重新检测，不要删除标记绕过。',
             'installed': '已识别现有 Remix。可检查、继续原事务，或选择“卸载恢复原厂”。卸载会校验本机备份并保留账号与缓存归档。',
             'unknown': 'USB 信息不足以确认固件。若播放器系统信息为官方 2.02，可勾选原厂确认和“强制按官方 2.02 继续”；机型和机上程序哈希仍会校验。',
             'disconnected': '连接 ZX300 并开启 USB 大容量存储；已有 Wampy/ADB 时请关闭大容量存储。'}
    fields = dict(value); fields['firmware'] = fields.pop('kind')
    detail = texts[value['kind']]
    if value.get('mode')=='storage': detail += ' USB revision：'+(value.get('revision') or '未返回')+'（不等于系统固件版本）。'
    if value.get('storage_volumes_present'):
        detail += ' ADB 与存储卷同时可见：已选定 ZX300 ADB，不使用或猜测存储卷归属。'
    if value.get('mode')=='adb' and value.get('base_firmware')=='unknown':
        detail += ' Sony 主程序不在已验证基线中（MD5 '+value.get('player_md5','未读取')+'）；已有安装可以只读检查和核对原备份，但不能当作已确认原厂。'
    if value.get('install_state') == 'legacy': detail += ' 早期开发版需有可校验的原始 Wampy 和 Sony 入口才能卸载，不会当成干净原厂覆盖。'
    if value.get('install_state') in ('incomplete','rolled-back'): detail += ' 检测到未完成 / 已回退事务，请保留并选择原安装目录。'
    if value.get('connection_note'): detail += ' '+value['connection_note']
    event('device', **fields, detail=detail)


def check_same(expected, actual):
    require(expected.get('identity') and expected.get('model_id') in shared.MODEL_IDS and actual.get('identity')==expected.get('identity') and actual.get('model_id')==expected.get('model_id'), '设备身份发生变化，请连接刚才备份的同一台 ZX300。')


def backup_tools():
    lockfile = json.loads((ROOT/'installer/windows/backup.lock.json').read_text())
    result = {}
    for name, digest in lockfile['members'].items():
        p = ROOT/'runtime/backup'/name
        require(p.is_file() and file_sha(p)==digest, '内置备份组件缺失或损坏：'+name)
        result[name] = p
    return result


def backup_receipt(work):
    p = work/'system-backup.json'
    return json.loads(p.read_text(encoding='utf-8')) if p.exists() else None


def validate_backup(work, device):
    r = backup_receipt(work)
    require(r and r.get('stage')=='verified', '请先完成系统备份。')
    check_same(r['device'], device)
    p = Path(r['path'])
    require(p.is_file() and p.stat().st_size==BACKUP_BYTES, '备份长度不符，保留现有文件并重新备份。')
    phase('校验系统备份', .1, '读取约 2.68 GiB 系统恢复备份；不会修改播放器。')
    require(file_sha(p)==r['sha256'], '备份 SHA256 不符，禁止继续安装。')
    return p.parent


def prepare_adb_driver(work):
    # Sony init.usbcfg.rc's ADB-only ID. Never bind its MSC or audio composite IDs.
    tools=backup_tools()
    phase('准备 USB ADB 驱动', .15, '安装 Sony ADB 专用 054C:0B8B WinUSB 驱动；不替换大容量存储或 USB DAC 驱动。')
    drivers=cmd([Path(os.environ.get('SystemRoot','C:/Windows'))/'System32/pnputil.exe','/enum-drivers'])
    if re.search(r'VID_054C&PID_0B8B[^\r\n]*libwdi', drivers, re.I):return
    with (work/'adb-driver.log').open('ab') as log:
        p=subprocess.run([str(tools['wdi-simple.exe']), '--name','ZX300 USB ADB','--vid','0x054C','--pid','0x0B8B',
            '--type','0','--timeout','120000','--log','0','--dest',str(work/'adb-driver')],
            stdout=log,stderr=subprocess.STDOUT,timeout=180,creationflags=0x08000000 if sys.platform=='win32' else 0)
    require(p.returncode==0,'USB ADB 驱动安装未成功，固件尚未触发。保留 adb-driver.log；不会关闭签名检查。')


def backup_command(tools, image):
    # Read-only protocol. Never add the flash/restore -F switch here.
    return [str(tools['flash_tool.exe']), '-d', str(tools['DA.bin']), '-l', str(BACKUP_BYTES), '-R', '-D', str(image)]


def backup(work, device, consent):
    require(consent, '请先勾选备份驱动和设备操作确认。')
    require(device.get('identity') and device.get('model_id') in shared.MODEL_IDS, '请先识别受支持的 ZX300 机型和序列号。')
    old = backup_receipt(work)
    if old and old.get('stage')=='awaiting-device':
        check_same(old['device'], device)
        image=Path(old['path'])
        require(image.is_file() and image.stat().st_size==BACKUP_BYTES and file_sha(image)==old['sha256'], '之前的完整读取校验失败，请保留日志。')
        old['stage']='verified'
        save(work/'system-backup.json',old); save(image.parent/'receipt.json',old)
        phase('已核验上次读取的系统备份',1,str(image))
        return device
    tools = backup_tools()
    cancel = work/'cancel-backup'
    if cancel.exists(): cancel.unlink()
    target = work/'system-backups'/time.strftime('%Y%m%d-%H%M%S')
    target.mkdir(parents=True, exist_ok=False)
    image = target/'system-region.bin'; log = target/'read.log'
    save(work/'system-backup.json', {'schema':1,'stage':'reading','device':device,'path':str(image)})
    require(shutil.disk_usage(work).free > BACKUP_BYTES + 2*1024**3, '电脑需要至少 5 GiB 空闲空间用于备份和安装。')
    phase('准备备份驱动', .03, '仅为 MediaTek 0E8D:2000 安装备份驱动；不会关闭 Windows 驱动签名检查。')
    with log.open('wb') as out:
        drivers = cmd([Path(os.environ.get('SystemRoot', 'C:/Windows'))/'System32/pnputil.exe', '/enum-drivers'])
        driver_present = bool(re.search(r'VID_0E8D&PID_2000[^\r\n]*libwdi', drivers, re.I))
        p = subprocess.run([str(tools['wdi-simple.exe']), '--name', 'ZX300 Backup (MT65xx Preloader)', '--vid','0x0E8D','--pid','0x2000','--type','0','--timeout','120000','--log','0','--dest',str(target/'driver')], stdout=out, stderr=subprocess.STDOUT, timeout=180, creationflags=0x08000000 if sys.platform=='win32' else 0) if not driver_present else None
        require(p is None or p.returncode==0, '备份驱动安装未成功。请查看日志，不要反复刷机或关闭签名检查。')
        phase('进入备份模式', .05, '拔下 USB 并正常关机；按住播放键和音量－，重新插入 USB。程序只读取系统，约需 20–40 分钟；不包含完整音乐库。')
        args=backup_command(tools, image)
        event('phase', title='等待进入备份模式', cancellable=True)
        child=subprocess.Popen(args,stdout=out,stderr=subprocess.STDOUT,creationflags=0x08000000 if sys.platform=='win32' else 0)
        deadline=time.monotonic()+5400
        while child.poll() is None:
            if cancel.exists():
                child.terminate(); child.wait(timeout=15)
                event('phase', title='只读备份已取消', cancellable=False)
                raise ValueError('已停止只读备份；部分文件和日志保留。正常开机后可以重新备份。')
            if time.monotonic()>deadline:
                child.terminate(); child.wait(timeout=15); raise ValueError('读取备份超时，保留部分备份和日志；没有写入固件。')
            size=image.stat().st_size if image.exists() else 0
            event('progress',progress=min(.9,.05+.85*size/BACKUP_BYTES),title='等待设备 / 读取系统备份',detail=('拔下 USB 并正常关机，按住播放键和音量－再插入 USB。' if size==0 else '')+'已读取 %.0f MiB / %.0f MiB'%(size/1024**2,BACKUP_BYTES/1024**2))
            time.sleep(2)
        event('phase', title='读取结束', cancellable=False)
        require(child.returncode==0 and image.exists() and image.stat().st_size==BACKUP_BYTES, '备份读取未完整完成。保留日志，不会继续刷写。')
    phase('核对备份并等待设备重新连接', .93, '备份读取结束，请正常开机并恢复刚才的 USB 模式。正在核对同一台播放器。')
    digest=file_sha(image)
    receipt={'schema':1,'stage':'awaiting-device','device':device,'path':str(image),'size':BACKUP_BYTES,'sha256':digest,'scope':'WBRt system region; not full media; no restore test performed'}
    save(work/'system-backup.json',receipt);save(target/'receipt.json',receipt)
    (target/'SHA256SUMS').write_text(digest+'  system-region.bin\n',encoding='ascii')
    deadline=time.monotonic()+900
    actual=None
    while time.monotonic()<deadline:
        try:
            actual=detect()
            if actual['kind']!='disconnected': check_same(device,actual); break
        except (OSError,subprocess.SubprocessError): pass
        time.sleep(3)
    require(actual and actual.get('identity')==device.get('identity'), '备份已保存，但设备尚未重连。恢复原 USB 模式后重新检测；不要把部分记录当作完成。')
    receipt={'schema':1,'stage':'verified','device':actual,'path':str(image),'size':BACKUP_BYTES,'sha256':digest,'scope':'WBRt system region; not full media; no restore test performed'}
    save(work/'system-backup.json',receipt)
    save(target/'receipt.json',receipt)
    (target/'SHA256SUMS').write_text(digest+'  system-region.bin\n',encoding='ascii')
    phase('系统备份已保存并校验', 1, str(image)); return actual


def ensure_stock(d, confirmed, force=False):
    if d['kind']=='unknown' and force is True:
        require(confirmed is True and d.get('mode')=='storage' and d.get('identity') and d.get('model_id') in shared.MODEL_IDS,
                '手动继续仅适用于已识别机型和序列号的 ZX300 存储模式，且需确认官方 2.02。')
        event('log', message='用户手动确认官方 2.02：跳过 USB 版本分类，保留机型、原厂程序和接口哈希校验。')
        return
    require(d['kind'] in ('stock','stock-candidate','wampy-ready'), '请先恢复受支持的原厂 Sony 2.02；Walkman One、实际程序不匹配和现有 Remix 不会强制覆盖。')
    if d['kind']=='stock-candidate': require(confirmed is True, '请先确认官方 Sony 2.02。USB revision 不能单独证明系统版本，机上仍会核对程序哈希。')


def backup_policy(request):
    skip=request.get('skip_system_backup') is True
    require(not skip or request.get('skip_backup_ack') is True, '跳过系统备份需要明确确认：本次不会生成系统区域恢复镜像。')
    return skip


def journal_phase(state):
    stages={'prepared':('已准备 Wampy',.20),'staged':('已校验播放器上的引导文件',.25),'trigger-attempted':('正在进入 Wampy 安装，请勿拔线',.30),'waiting-adb':('等待两次正常启动和自动开启 ADB',.40),'ready':('Wampy / ADB 已就绪',.50),'installing':('备份原始入口并安装 Remix',.65),'installed':('Remix 已安装',.85),'activation-requested':('等待正常启动并验证服务',.92),'verified':('安装完成',1)}
    if state.get('stage') in stages:
        detail='本次已跳过系统区域备份；boot 和 Remix 入口备份已保留。' if state.get('stage')=='verified' and state.get('skip_system_backup') else ''
        phase(*stages[state['stage']],detail=detail)


def finish_adb(work,state,d):
    if state['stage']=='installed':
        state['stage']='activation-requested'; save(work/'windows-session.json',state)
        phase('正常重启并验证 Remix',.9)
        subprocess.run(d.prefix+['reboot'],check=True,timeout=30); time.sleep(10)
    if state['stage']=='activation-requested':
        shared.wait_activation(d,300); state['stage']='verified';save(work/'windows-session.json',state)
    phase('安装完成',1,'请在播放器确认触控、声音与网络。Remix 入口备份已保留。'+('本次已跳过系统区域备份。' if state.get('skip_system_backup') else '系统区域备份也已保留。'))


def install(work,request,resume=False):
    require(request.get('confirmed'), '请先确认备份、供电及设备操作。')
    require(not (work/'uninstall-state.json').exists(), '此目录包含卸载事务，请先完成恢复；重新安装请选择新的工作目录，旧记录和备份保留。')
    if any((work/n).exists() for n in ('force-state.json','modifications.json')):
        raise ValueError('此目录包含非标准安装记录，不能自动继续刷写。已安装设备请用完整检查或回退预检；保留原记录。')
    statefile=work/'setup-state.json'; adbstate=work/'windows-session.json'
    if statefile.exists():
        state=shared.load(statefile)
        require(state.get('base')=='stock', '这是旧 Walkman One 安装事务。保留它及备份，不能改作原厂流程或重复刷写。')
        if state['stage'] in ('prepared','staged','trigger-attempted','waiting-adb'):
            prepare_adb_driver(work)
        shared.STATE_OBSERVER=journal_phase
        shared.run(argparse.Namespace(work_dir=work,drive=None,stock_backup=None,core=None,adb=str(adb()),timeout=900,apply=True,interactive=False,base='stock'))
        return
    if adbstate.exists():
        state=json.loads(adbstate.read_text(encoding='utf-8'))
        require(state.get('schema')==1 and state['stage'] in ('installing','installed','activation-requested','verified'), '未知安装阶段，请保留原事务。')
        d=detect(); check_same(state['device'],d)
        require(d.get('mode')=='adb','继续安装需要同一播放器的 ADB 连接。')
        dev=shared.full.FullDevice(d['serial'],str(adb()))
        if state['stage']=='installing':
            full=offline.prepare_full(work,shared.CORE['sha256'])
            require(file_sha(full)==state['bundle_sha256'],'原事务完整包摘要不一致，请保留原文件。')
            phase('核验中断事务后继续安装',.65,'核对同一设备、原始入口与已暂存文件；不重刷 Wampy，不清除旧记录。')
            shared.full.resume_install(dev,full,work/'remix-backup',True)
            state['stage']='installed';save(adbstate,state)
        finish_adb(work,state,dev);return
    require(not resume,'此工作目录没有可继续的官方安装事务。已有 Remix 请完整检查，或选择含 remix-backup 的原工作目录做回退预检。')
    skip=backup_policy(request)
    d=detect();show_device(d);ensure_stock(d,request.get('stock_confirmed'),request.get('force_stock'))
    if d.get('mode')=='adb':
        shared.full.storage_ready(shared.full.FullDevice(d['serial'],str(adb())))
        shared.full.check(shared.full.FullDevice(d['serial'],str(adb())))
    backupdir=None
    if skip:
        phase('已选择跳过系统区域备份', .1, '本次不生成整段系统恢复镜像；Wampy 引导时仍保存 boot，Remix 安装时仍保存入口备份。')
    else:
        if not (backup_receipt(work) and backup_receipt(work).get('stage')=='verified'):
            d=backup(work,d,request.get('driver_consent'))
        backupdir=validate_backup(work,d)
    ensure_stock(d,request.get('stock_confirmed'),request.get('force_stock'))
    if d['mode']=='storage':
        prepare_adb_driver(work)
        shared.STATE_OBSERVER=journal_phase
        shared.run(argparse.Namespace(work_dir=work,drive=d['drive'],stock_backup=backupdir,skip_system_backup=skip,manual_stock_override=request.get('force_stock') is True,core=None,adb=str(adb()),timeout=900,apply=True,interactive=False,base='stock'))
    else:
        dev=shared.full.FullDevice(d['serial'],str(adb()));shared.full.check(dev);shared.full.idle(dev)
        full=offline.prepare_full(work,shared.CORE['sha256']);shared.full.install(dev,full,work/'remix-backup',False)
        state={'schema':1,'stage':'installing','device':d,'bundle_sha256':file_sha(full),'skip_system_backup':skip,'manual_stock_override':request.get('force_stock') is True};save(adbstate,state)
        phase('备份原始入口并安装 Remix',.65)
        shared.full.install(dev,full,work/'remix-backup',True)
        state['stage']='installed';save(adbstate,state);finish_adb(work,state,dev)


def check_existing(work):
    value=detect();show_device(value)
    require(value.get('mode')=='adb','检查已有 Remix 需要 root ADB；检测允许 ADB 与存储同时可见。')
    require(value.get('kind')=='installed','未检测到已有 Remix，请重新检测。')
    dev=shared.full.FullDevice(value['serial'],str(adb()));dev.shell_timeout=30
    phase('正在核对发布清单',.2,'完整只读检查，不执行安装、修复、回退或重启。')
    findings=[]
    try: shared.full.check(dev,False)
    except (ValueError,OSError,subprocess.SubprocessError):findings.append('固件接口或只读挂载未通过当前基线检查。')
    manifest,bundle_hash=maintenance.bundled_manifest()
    payload=maintenance.compare_payload(dev,manifest,phase)
    if not payload['complete']:findings.append('组件校验未全部通过：缺失 '+str(len(payload['missing']))+'，差异 '+str(len(payload['different']))+'，未核验 '+str(len(payload['unchecked']))+'。存储共享时部分文件可能不可读。')
    status=[]
    try:
        status=dev.shell('for p in /tmp/zx300-launcher.pid; do if test -s "$p"; then read n < "$p"; case "$n" in '+"''|*[!0-9]*) ;; *) if kill -0 \"$n\" 2>/dev/null; then echo \"$p\"; fi;; esac; fi; done").splitlines()
    except (ValueError,OSError,subprocess.SubprocessError):findings.append('无法读取运行状态，可能已断开 USB。')
    for name,path in [('Remix 启动器','/tmp/zx300-launcher.pid')]:
        if path not in status:findings.append(name+'当前未运行或状态不可读。')
    phase('核对旧事务与备份',.75,'旧的本地 force/modifications 记录仅标记存在，不执行、不转换为官方事务。')
    transactions=maintenance.transaction_report(work)
    backups=maintenance.backup_report(work,value)
    rollback=maintenance.rollback_preflight(work,dev)
    if transactions['nonstandard_records_present']:findings.append('存在非标准安装记录；保留原文件，可按同设备入口备份做回退预检，不自动接续自定义刷写。')
    if backups['system_region']!='verified-current-device':findings.append('没有在当前工作目录核实同设备系统区域备份；boot/入口备份不能替代。此项不阻止已有组件的只读检查。')
    if not rollback['passed']:findings.append(rollback['reason'])
    firmware={'classification':value.get('base_firmware','unknown'),'player_md5':value.get('player_md5','未读取'),'player_sha256':value.get('player_sha256','')}
    if firmware['classification']=='unknown':findings.append('Sony 主程序来源未确认；不能凭 912 个应用文件一致就确认原厂固件，也不能跳过卸载恢复的原文件校验。')
    originals={}
    for name,path in [('wampy_original','/'+maintenance.WAMPY+'.zx300-original'),('wampy_current','/'+maintenance.WAMPY)]:
        try:originals[name]=maintenance.file_digest(dev,path)
        except (ValueError,OSError,subprocess.SubprocessError):originals[name]=None
    originals['pinned_original_present']=originals.get('wampy_original')==maintenance.WAMPY_SHA256 or originals.get('wampy_current')==maintenance.WAMPY_SHA256
    report={'schema':2,'checked_at':maintenance.datetime.datetime.now(maintenance.datetime.timezone.utc).isoformat(),
            'model':value['model'],'device_sha256':hashlib.sha256(value['serial'].encode()).hexdigest(),
            'install_state':value.get('install_state',''),'firmware':firmware,'payload':payload,
            'release_bundle_sha256':bundle_hash,'runtime_pids_present':status,'originals':originals,
            'space':maintenance.space_report(dev,manifest),'transactions':transactions,'backups':backups,'rollback':rollback,
            'findings':findings,'read_only':True,'hardware_acceptance':'not-tested','fresh_install_performed':False}
    maintenance.write_report(work,report,save)
    for item in findings:event('log',message=item)
    detail=str(payload['matched'])+'/'+str(payload['expected'])+' 个组件一致。'+('已保存完整报告，点击“查看检查报告”。' if not findings else '另有 '+str(len(findings))+' 项待核对，点击“查看检查报告”。')+'本次未安装或重启。'
    if not payload['complete']:
        raise AuditIncomplete(detail+' 组件核验未通过；报告已保留，本次未修改播放器。')
    phase('已有 Remix 组件核验通过',1,detail)


def rollback_check(work):
    value=detect();show_device(value)
    require(value.get('mode')=='adb','回退预检需要同一台 ZX300 的 root ADB。')
    result=maintenance.rollback_preflight(work,shared.full.FullDevice(value['serial'],str(adb())))
    save(work/'rollback-preflight.json',dict(result,read_only=True))
    phase('回退预检通过' if result['passed'] else '回退条件尚未满足',1,result['reason']+' 本次没有回退或重启。')


def rollback(work,request):
    require(request.get('confirmed'), '请确认要恢复安装前的配置。')
    d=detect();require(d.get('mode')=='adb','回退需要同一台 ZX300 的 root ADB。')
    dev=shared.full.FullDevice(d['serial'],str(adb()))
    shared.full.rollback(dev,work/'remix-backup',False)
    shared.full.rollback(dev,work/'remix-backup',True)
    phase('Remix 已回退',1,'已恢复安装前 Wampy/Sony 入口；请正常重启一次。此操作不等于卸载 Wampy或恢复整机原厂。')


def run(request):
    work=Path(request['work']).expanduser().resolve()
    action=request['action']
    with device_lock(), lock(work):
        if action=='probe': show_device(detect())
        elif action=='backup':
            require(request.get('confirmed'),'请先确认备份和设备操作。');d=detect();show_device(d);backup(work,d,request.get('driver_consent'))
        elif action in ('install','resume'): install(work,request,action=='resume')
        elif action=='rollback': rollback(work,request)
        elif action=='uninstall-stock': remix_uninstall.run(work,request,detect,adb,phase)
        elif action=='confirm-stock-restored': remix_uninstall.confirm(work,request,detect,adb,phase)
        elif action=='inspect-existing': check_existing(work)
        elif action=='rollback-check': rollback_check(work)
        elif action=='verify':
            d=detect();require(d.get('mode')=='adb','启动验证需要 ADB。')
            dev=shared.full.FullDevice(d['serial'],str(adb()));shared.full.check(dev,False);shared.wait_activation(dev,120);phase('启动检查通过',1,'检查不代替耳机实听和触控测试。')
        else: raise ValueError('未知操作。')
    event('complete', action=action)


def main():
    p=argparse.ArgumentParser();p.add_argument('--request',type=Path,required=True);a=p.parse_args()
    try:
        import bundled_entry
        phase('校验内置安装组件',0)
        bundled_entry.verify(ROOT)
        request=json.loads(a.request.read_text(encoding='utf-8-sig'))
        with contextlib.redirect_stdout(LogWriter()): run(request)
    except AuditIncomplete as exc:
        event('audit-incomplete',message=str(exc),detail='查看工作目录内的检查报告；未核验项不能视为通过。');sys.exit(2)
    except Exception as exc:
        event('error',message=str(exc),detail='操作已停止。保留工作目录、日志与备份，不要删除事务后重新刷机。');sys.exit(1)


if __name__=='__main__': main()
