"""Journaled Remix removal and handoff to the pinned upstream Wampy uninstaller.

Restores this player's saved vendor files; never claims a byte-identical Sony
partition image. A firmware-trigger attempt is never automatically repeated.
"""
from pathlib import Path
import hashlib
import json
import os
import re
import subprocess
import tarfile
import setup_walkman_one as shared
import firmware
from first_install import offline
from first_install.archive import file_sha
from first_install.layout import WAMPY, APPCFG, WAMPY_SHA256, ROOTS, SYSTEM_FILES
from first_install.services import stop_wampy_script
from remix import B, require

UPG_HASH = {'stock':'13576cf1246c33c80b6d44c95fb43f7b9260b99be8e152fd957517f03c4a516d',
            'walkman-one':'38ff6a01c0aa17ffc52eaaaa2ff1c3e024ee3be60584e1781657e944b5b75795'}
PLAYER_MD5 = {'stock':firmware.STOCK_PLAYER,'walkman-one':firmware.W1_PLAYER}
VENDOR_FILES = ('/system/vendor/sony/plugins/platforms/libqeglfs.so',
                '/system/vendor/sony/lib/libAudioAnalyzerService.so',
                '/system/vendor/sony/lib/libTunerPlayerService.so',
                '/system/vendor/sony/bin/HgrmMediaPlayerApp')
STAGES = {'prepared','ready','removing','removed','trigger-attempted','awaiting-stock','verified-adb','user-confirmed'}
TOKEN_FILE = '.zx300-remix-uninstall-token'


def save(path, value):
    tmp=path.with_suffix('.new')
    with tmp.open('w',encoding='utf-8') as f:
        json.dump(value,f,indent=2,ensure_ascii=True);f.flush();os.fsync(f.fileno())
    os.replace(tmp,path)


def load(path):
    state=json.loads(path.read_text(encoding='utf-8'))
    require(state.get('schema')==1 and state.get('stage') in STAGES, '卸载记录无效，请保留目录。')
    require(re.fullmatch('[0-9a-f]{32}',state.get('token','')), '卸载事务标识无效。')
    require(state.get('model_id') in shared.MODEL_IDS and state.get('base') in UPG_HASH, '卸载机型或基础固件记录无效。')
    require(re.fullmatch('[0-9a-f]{64}',state.get('device_sha256','')), '卸载设备记录无效。')
    require(state.get('upg_sha256')==UPG_HASH[state['base']], '卸载包版本与事务不匹配。')
    require(set(state.get('originals',{}))=={'wampy','appcfg'} and all(re.fullmatch('[0-9a-f]{64}',v) for v in state['originals'].values()), '原始入口备份记录无效。')
    require(set(state.get('vendor_originals',{}))==set(VENDOR_FILES) and all(re.fullmatch('[0-9a-f]{64}',v) for v in state['vendor_originals'].values()), '原厂文件校验清单无效。')
    return state


def package(base, directory):
    spec=json.loads((Path(__file__).parent/'first_install/bootstrap.lock.json').read_text())[base]['uninstall']
    archive=offline.dependency(spec['sha256'])
    require(file_sha(archive)==spec['sha256'], 'Wampy 卸载包校验失败。')
    with tarfile.open(archive) as tar:
        members=tar.getmembers()
        require(len(members)==1 and members[0].name=='NW_WM_FW.UPG' and members[0].isfile() and members[0].size<128*1024**2, '卸载包内容不符合固定清单。')
        data=tar.extractfile(members[0]).read()
    require(hashlib.sha256(data).hexdigest()==UPG_HASH[base], '卸载 UPG 校验失败。')
    target=directory/'NW_WM_FW.UPG';target.write_bytes(data)
    return target


def exists(d,path):
    return d.shell('if test -e '+path+'; then echo yes; else echo no; fi')=='yes'


def digest(d,path,algorithm='sha256sum'):
    parts=d.shell(B+' '+algorithm+' '+path).split()
    require(bool(parts), '设备未返回文件校验值。')
    value=parts[0]
    require(re.fullmatch('[0-9a-f]{32}' if algorithm=='md5sum' else '[0-9a-f]{64}',value), '设备文件校验值无效。')
    return value


def pull_verified(d, remote, local):
    d.shell('test -f '+remote+' && test ! -L '+remote)
    d.pull(remote,local)
    require(local.stat().st_size<=128*1024**2 and file_sha(local)==digest(d,remote), '备份复制校验失败：'+remote)
    return file_sha(local)


def stock_config(data, allow_remix=False):
    require(len(data)<256*1024, 'Sony 启动配置异常。')
    text=data.decode('utf-8')
    commands=[line for line in text.splitlines() if line.strip().startswith('command:')]
    require(len(commands)==1, 'Sony 启动配置不是受支持的单入口格式。')
    if allow_remix and commands[0]=='command: ZX300NativeUI':
        text=text.replace('command: ZX300NativeUI','command: HgrmMediaPlayerApp',1)
    else: require(commands[0]=='command: HgrmMediaPlayerApp', '没有可验证的原厂 Sony 启动入口，停止卸载。')
    return text.encode('utf-8')


def originals(d, directory, serial_hash):
    pull_verified(d,'/'+APPCFG,directory/'current-appcfg')
    pull_verified(d,'/'+WAMPY,directory/'current-wampy')
    if exists(d,'/data/zx300-remix-first/receipt.json'):
        d.pull('/data/zx300-remix-first/receipt.json',directory/'install-receipt.json')
        receipt=json.loads((directory/'install-receipt.json').read_text())
        tag=receipt.get('transaction','')
        require(re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9a-f]{8}',tag), '原安装事务不匹配。')
        remote='/contents/ZX300-Remix-Backups/'+tag
        require(receipt.get('backup')==remote and receipt.get('device_sha256')==serial_hash, '原安装备份不属于当前设备。')
        for name in ('wampy','appcfg'):
            require(pull_verified(d,remote+'/'+name,directory/name)==receipt['originals'][name], '原安装备份损坏。')
        stock_config((directory/'appcfg').read_bytes())
        provenance='device-install-receipt'
    else:
        # Only the pinned original is accepted; never treat the Remix wrapper as Wampy.
        original='/'+WAMPY+'.zx300-original'
        if not exists(d,original): original='/'+WAMPY
        pull_verified(d,original,directory/'wampy')
        (directory/'appcfg').write_bytes(stock_config((directory/'current-appcfg').read_bytes(),True))
        provenance='pinned-wampy-and-recognized-sony-entry'
    require(file_sha(directory/'wampy')==WAMPY_SHA256, '缺少固定版本的原始 Wampy 备份；不会用 Remix 启动脚本代替。')
    return {name:file_sha(directory/name) for name in ('wampy','appcfg')},provenance


def preflight(d, directory):
    model=shared.full.check(d,False);shared.full.storage_ready(d);shared.full.idle(d)
    base='walkman-one' if exists(d,'/opt2/stock/conf_bk') else 'stock'
    firmware.check_player(d,base)
    expected={}
    for target in VENDOR_FILES:
        source=target+'_vendor'
        d.shell('test -s '+source+' && test ! -L '+source)
        d.shell('test "$('+B+' od -An -tx1 -N4 '+source+' | '+B+" tr -d ' \\n')\" = 7f454c46")
        expected[target]=digest(d,source)
    firmware.check_player(d,base,original=True,backup=True)
    require(exists(d,'/contents/DevIcon.fil'), 'Sony 内部存储未就绪，不能启动上游卸载。')
    require(int(d.shell(B+" df -k /contents | "+B+" awk 'END{print $4}'"))>128*1024, '内部存储至少需要 128 MiB 用于恢复包和 boot 备份。')
    # The upstream uninstaller refuses a libqeglfs backup still linked to protobuf.
    d.shell('if '+B+' grep -q protobuf '+VENDOR_FILES[0]+'_vendor; then exit 1; fi')
    for name in ('NW_WM_FW.UPG','userdata.tar.gz','userdata','steps',TOKEN_FILE):
        require(not exists(d,'/contents/'+name), '播放器存在待处理升级文件 '+name+'，请先保留并核对旧升级，不能覆盖。')
    serial_hash=hashlib.sha256(d.prefix[-1].encode()).hexdigest()
    hashes,provenance=originals(d,directory,serial_hash)
    upg=package(base,directory)
    return {'model_id':model,'base':base,'originals':hashes,'provenance':provenance,
            'vendor_originals':expected,'upg_sha256':file_sha(upg),'device_sha256':serial_hash}


def archive_paths(token):
    remote='/contents/ZX300-Remix-Uninstall/'+token
    paths=list(dict.fromkeys(ROOTS+SYSTEM_FILES+[WAMPY+'.zx300-original',
        'system/vendor/unknown321/bin/zxremix-enable-adb.sh','data/rockbox-zx300','data/zx300-remix-first',
        'contents/.astrapod-zx300','contents/ZX300-Remix-Backups','contents/ZX300-Remix-Bootstrap-Backup',
        'contents/.zx300-remix-setup-token','contents/ZX300_REMIX_DISABLE']))
    # Move the whole AstraPod directory once, including fonts and private caches.
    paths=[p for p in paths if p!='contents/.astrapod-zx300/fonts-r14']
    pairs=[]
    for index,path in enumerate(paths):
        mount=path.split('/')[0]
        dest=('/'+mount+'/vendor/zx300-remix-uninstall/'+token if mount=='system' else
              '/data/zx300-remix-uninstall/'+token if mount=='data' else remote+'/saved')+'/'+str(index)
        pairs.append(('/'+path,dest))
    return pairs


def removal_script(token, hashes):
    require(re.fullmatch('[0-9a-f]{32}',token), 'Invalid token')
    remote='/contents/ZX300-Remix-Uninstall/'+token
    text=f'''#!/system/xbin/busybox sh
set -eu
B={B}
R={remote}
umask 077
test "$($B cat "$R/token")" = {token}
$B grep -Eq '(^| )icx_pm_helper.icx_modelid=0x2300000[467]( |$)' /proc/cmdline
exec 9>/data/zx300-remix-first.lock
$B flock -n 9
'''
    for name,value in hashes.items():
        require(name in ('wampy','appcfg') and re.fullmatch('[0-9a-f]{64}',value), 'Invalid original hash')
        text+=f'test "$($B sha256sum "$R/{name}" | $B cut -d " " -f1)" = {value}\n'
    text+='''if test -f "$R/removed"; then echo ZXREMIX_REMOVED; exit 0; fi
for f in /proc/asound/card0/pcm*p/sub0/status; do test "$($B cat "$f")" = closed; done
test ! -e /tmp/zx300-ui
for pf in /tmp/zx300-launcher.pid; do
 if test -s "$pf"; then
  read p < "$pf"; case "$p" in ''|*[!0-9]*) exit 2;; esac
  if test -e /proc/$p/comm; then
   c=$($B cat /proc/$p/comm); case "$c" in launcher) ;; *) exit 2;; esac
   kill "$p"; n=0; while kill -0 "$p" 2>/dev/null; do n=$((n+1)); test "$n" -lt 60; $B usleep 100000; done
  fi
 fi
done
mounted=0
cleanup() { rc=$?; trap - EXIT HUP INT TERM; $B sync; if test "$mounted" = 1; then $B mount -o remount,ro /system || rc=1; fi; exit "$rc"; }
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
'''
    text+=stop_wampy_script()
    text+='''
$B mount -o remount,rw /system
mounted=1
'''
    for name,target,mode in [('wampy',WAMPY,'755'),('appcfg',APPCFG,'644')]:
        text+=f'$B cp "$R/{name}" /{target}.remix-restore\n$B chmod {mode} /{target}.remix-restore\n$B mv /{target}.remix-restore /{target}\n$B cmp "$R/{name}" /{target}\n'
    # Quarantine fixed owned paths on the same filesystem. Accounts and caches survive.
    for path,dest in archive_paths(token):
        parent=dest.rsplit('/',1)[0]
        text+=f'''if test -e {path} || test -L {path}; then
 test ! -e {dest} && test ! -L {dest}
 $B mkdir -p {parent}
 $B mv {path} {dest}
fi
'''
    text+='''$B sync
$B touch "$R/removed"
$B sync
echo ZXREMIX_REMOVED
'''
    return text


def same_device(d,state):
    require(hashlib.sha256(d.prefix[-1].encode()).hexdigest()==state['device_sha256'], '卸载记录属于另一台设备。')
    require(shared.full.check(d,False)==state['model_id'], '卸载设备机型变化。')
    shared.full.storage_ready(d)


def stage(d, directory, state):
    remote='/contents/ZX300-Remix-Uninstall/'+state['token']
    if exists(d,remote+'/token'):
        require(d.shell('cat '+remote+'/token')==state['token'], '设备卸载事务冲突。')
    else:
        if exists(d,remote): d.shell('test -d '+remote+' && test ! -L '+remote+' && test -z "$('+B+' ls -A '+remote+')"')
        else: d.shell(B+' mkdir -p '+remote)
        (directory/'token').write_text(state['token'],encoding='ascii');d.push(directory/'token',remote+'/token')
    (directory/'token').write_text(state['token'],encoding='ascii')
    save(directory/'archive-map.json',dict(archive_paths(state['token'])))
    d.push(directory/'archive-map.json',remote+'/archive-map.json')
    for name in ('wampy','appcfg','NW_WM_FW.UPG'):
        expected=state['originals'][name] if name!='NW_WM_FW.UPG' else state['upg_sha256']
        require(file_sha(directory/name)==expected, '电脑卸载文件校验失败。')
        d.push(directory/name,remote+'/'+name)
        require(digest(d,remote+'/'+name)==expected, '设备卸载文件校验失败。')
    # Backup only the currently active boot block. Never write a block device here.
    boot=d.shell(B+" awk '$1 == \"bootimg\" {print $NF}' /proc/dumchar_info").splitlines()
    require(len(boot)==1 and re.fullmatch(r'/dev/(?:block/)?[A-Za-z0-9_.-]+',boot[0]), '无法唯一识别 bootimg，停止卸载。')
    d.shell('test "$('+B+' head -c 8 '+boot[0]+')" = \"ANDROID!\"')
    d.shell(B+' dd if='+boot[0]+' of='+remote+'/boot-before.img bs=1048576 && '+B+' sync')
    size=int(d.shell(B+' stat -c %s '+remote+'/boot-before.img'))
    require(1024**2<=size<=64*1024**2, 'boot 备份长度异常。')
    d.pull(remote+'/boot-before.img',directory/'boot-before.img')
    require(file_sha(directory/'boot-before.img')==digest(d,remote+'/boot-before.img'), 'boot 备份校验失败。')
    state['boot_backup_sha256']=file_sha(directory/'boot-before.img')
    d.push(directory/'token','/contents/'+TOKEN_FILE)
    require(d.shell('cat /contents/'+TOKEN_FILE)==state['token'], '卸载设备绑定失败。')
    return remote


def pending(state, phase):
    extra='基础固件为 Walkman One：Wampy 卸载完成后仍须按对应 StockRevert 说明恢复，之后再确认原厂。' if state['base']=='walkman-one' else '正常回到 Sony 后，在系统信息确认官方 2.02，再点击“确认原厂启动”。'
    phase('等待恢复后的启动确认', .9, '已记录升级触发，不会重复发送。ADB 可能关闭；请勿重复刷写。'+extra)


def run(work,request,detect,adb,phase):
    require(request.get('confirmed') is True and request.get('uninstall_ack') is True, '卸载需要在图形界面明确确认。')
    journal=work/'uninstall-state.json'
    state=load(journal) if journal.exists() else None
    if state and state['stage'] in ('trigger-attempted','awaiting-stock','verified-adb','user-confirmed'):
        if state['stage'] in ('verified-adb','user-confirmed'):
            phase('卸载流程已完成',1,'原记录和备份已保留。若要重新安装，请选择新的工作目录。')
        else: pending(state,phase)
        return
    value=detect()
    require(value.get('mode')=='adb', '卸载需要 root ADB，请关闭大容量存储，保留 ADB。')
    require(state or value.get('kind') in ('installed','wampy-ready'), '没有可卸载的 Remix / Wampy。')
    d=shared.full.FullDevice(value['serial'],str(adb()))
    if not state:
        token=os.urandom(16).hex();directory=work/'uninstall'/token;directory.mkdir(parents=True)
        phase('核对卸载条件并保存原始入口',.1,'账号、缓存和旧事务将归档保留；不会猜测缺失的原始文件。')
        state=preflight(d,directory)
        state.update(schema=1,token=token,stage='prepared');save(journal,state)
    directory=work/'uninstall'/state['token'];same_device(d,state)
    for target,expected in state['vendor_originals'].items():
        require(digest(d,target+'_vendor')==expected, 'Sony 原始文件备份在卸载期间发生变化，停止恢复。')
    remote='/contents/ZX300-Remix-Uninstall/'+state['token']
    if state['stage']=='prepared':
        phase('备份 boot 并准备匹配的 Wampy 卸载包',.25)
        stage(d,directory,state);state['stage']='ready';save(journal,state)
    if state['stage'] in ('ready','removing'):
        shared.full.idle(d)
        state['stage']='removing';save(journal,state)
        require((directory/'boot-before.img').is_file() and file_sha(directory/'boot-before.img')==state.get('boot_backup_sha256'), 'boot 备份缺失或损坏，停止卸载。')
        script=directory/'remove-remix.sh'
        with script.open('w',encoding='utf-8',newline='\n') as f: f.write(removal_script(state['token'],state['originals']))
        d.push(script,remote+'/remove-remix.sh');require(digest(d,remote+'/remove-remix.sh')==file_sha(script),'卸载脚本校验失败。')
        phase('移除 Remix 入口并归档应用与用户数据',.5)
        require('ZXREMIX_REMOVED' in d.shell(B+' sh '+remote+'/remove-remix.sh'), '未收到卸载完成标记。保留事务后继续，不重刷。')
        state['stage']='removed';save(journal,state)
    if state['stage']=='removed':
        require((directory/'boot-before.img').is_file() and file_sha(directory/'boot-before.img')==state.get('boot_backup_sha256'), 'boot 备份缺失或损坏，停止触发卸载。')
        shared.full.idle(d)
        for name in ('userdata.tar.gz','userdata','steps'):
            require(not exists(d,'/contents/'+name), '存在其他升级的 '+name+'，不会触发固件更新。')
        if exists(d,'/contents/NW_WM_FW.UPG'):
            require(digest(d,'/contents/NW_WM_FW.UPG')==state['upg_sha256'],'已有不同升级文件，不覆盖。')
        else:
            require(digest(d,remote+'/NW_WM_FW.UPG')==state['upg_sha256'],'暂存卸载包校验失败。')
            d.shell(B+' mv '+remote+'/NW_WM_FW.UPG /contents/NW_WM_FW.UPG && '+B+' sync')
        require(digest(d,'/contents/NW_WM_FW.UPG')==state['upg_sha256'],'卸载包写入校验失败。')
        # Durable intent before ANY firmware-trigger command. A lost reply is uncertain.
        state['stage']='trigger-attempted';save(journal,state)
        phase('正在启动 Wampy 卸载，请勿拔线',.75,'上游卸载会经过两次启动；断开 ADB 不等于已恢复成功。')
        try:
            result=subprocess.run(d.prefix+['shell','nvpflag fup 0x70555766 && sync && reboot'],capture_output=True,timeout=30)
            state['trigger_returncode']=result.returncode
        except (OSError,subprocess.SubprocessError): state['trigger_returncode']=None
        state['stage']='awaiting-stock';save(journal,state)
        pending(state,phase)


def confirm(work,request,detect,adb,phase):
    require(request.get('confirmed') is True and request.get('stock_confirmed') is True, '请先确认播放器已正常进入 Sony 且系统信息为官方 2.02。')
    journal=work/'uninstall-state.json';state=load(journal)
    require(state['stage'] in ('trigger-attempted','awaiting-stock','verified-adb','user-confirmed'), '尚未进入原厂启动确认阶段。')
    value=detect();require(value.get('model_id')==state['model_id'], '请连接同一台恢复后的 ZX300。')
    if value.get('mode')=='adb':
        d=shared.full.FullDevice(value['serial'],str(adb()))
        require(hashlib.sha256(value['serial'].encode()).hexdigest()==state['device_sha256'], '不是原卸载设备。')
        d.shell('test ! -f /opt2/stock/conf_bk && test ! -e /'+WAMPY+' && test ! -e /system/vendor/rockbox-zx300 && test ! -e /data/zx300-remix-first')
        firmware.check_player(d,'stock',original=True)
        # A Walkman One -> StockRevert transition has different saved vendor hashes.
        if state['base']=='stock':
            for path,expected in state['vendor_originals'].items():require(digest(d,path)==expected,'上游原始文件恢复尚未通过校验：'+path)
        require(digest(d,'/'+APPCFG)==state['originals']['appcfg'], 'Sony 启动配置尚未恢复。')
        require(d.shell('cat /contents/'+TOKEN_FILE)==state['token'], '卸载事务绑定不符。')
        d.shell('if '+B+' grep -q init.wampy.rc /init.rc; then exit 1; fi')
        state['stage']='verified-adb'
    elif value.get('mode')=='storage':
        root=Path(value['drive']+'\\')
        require((root/TOKEN_FILE).read_text(encoding='ascii').strip()==state['token'], '恢复后的存储卷不属于本卸载事务。')
        require(not (root/'CFW').exists(),'仍有 CFW 标记，请完成对应 StockRevert 并核实后继续，不要删除标记伪装原厂。')
        require(not (root/'NW_WM_FW.UPG').exists(), '升级文件仍在，请先核实升级是否结束。')
        state['stage']='user-confirmed'
    else: raise ValueError('请连接恢复后的同一台 ZX300；ADB 关闭时可开启大容量存储。')
    save(journal,state)
    phase('原厂启动确认完成',1,('已通过 ADB 核对原始程序和启动入口。' if state['stage']=='verified-adb' else '已绑定同一设备，按你的确认记录官方 2.02 启动；未读取系统分区验证。')+'备份和数据归档保留。重新安装请选择新的工作目录；本流程不是整机分区镜像重刷。')
