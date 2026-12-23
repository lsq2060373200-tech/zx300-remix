#!/usr/bin/env python3
"""Experimental Windows coordinator: Walkman One -> Wampy -> Remix.

No UPG flashing is attempted unless --apply is supplied. A persisted trigger
attempt is NEVER automatically retried. Existing stock backups are required.
"""
from pathlib import Path
import argparse, ctypes, gzip, hashlib, importlib.util, io, json, os, re, shutil
import subprocess, sys, tarfile, time
from first_install.archive import download, inspect, file_sha, assemble, prepare_cached
from first_install import offline
from first_install.layout import MODEL_IDS
from remix import require
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('remix_full_cli',HERE/'first_install.py')
full=importlib.util.module_from_spec(spec);spec.loader.exec_module(full)
CORE={'url': 'https://github.com/lsq2060373200-tech/zx300-remix/releases/download/v0.4.0-core.20261223/zx300-remix-core-0.4.0.zip', 'sha256': '8fd661ba0c993cb82e84fa01964ec97f75a262eacf4b8fc8c0aa41df5071fb05'}
SCSI={'url':'https://www.rockbox.org/realwiki/pub/Main/SonyNWDestTool/scsitool-nwz-v27.exe','sha256':'71893c46299d0465cad41c8dcd4fcf630e003e578648b32512760ef4a43e284a'}
UPG_SHA='0e1a4ccc1b2970e63551fb20e802df058e0c3cc3633aee2650346dccd62e981b'
STOCK_UPG_SHA='563184a7d667af9e90ac707b614c3c826a73f8c838179c078d092367f0181391'
STATE_OBSERVER=None
TOKEN_FILE='.zx300-remix-setup-token'
STAGES={'prepared','staged','trigger-attempted','waiting-adb','ready','installing','installed','activation-requested','verified'}

def save(path,state):
 p=path.with_suffix('.new')
 with p.open('w',encoding='utf-8') as f:
  json.dump(state,f,indent=2);f.flush();os.fsync(f.fileno())
 os.replace(p,path)
 if STATE_OBSERVER:STATE_OBSERVER(state)

def load(path):
 s=json.loads(path.read_text(encoding='utf-8'))
 require(s.get('schema')==1 and s.get('stage') in STAGES,'Invalid setup journal')
 require(re.fullmatch('[0-9a-f]{64}',s.get('token','')),'Invalid setup token')
 require(s.get('model') in MODEL_IDS,'Invalid journal model')
 require(s.get('base','walkman-one') in ('stock','walkman-one'),'Invalid journal base')
 return s

def command(args):
 p=subprocess.run([str(x) for x in args],capture_output=True,text=True,errors='replace',timeout=30)
 require(p.returncode==0,'USB tool failed; no automatic retry. Check connection/administrator rights.')
 return p.stdout

def model(tool,drive):
 text=command([tool,'-c',drive,'get_dnk_prop','model_id'])
 ids=re.findall(r'^Model ID:\s*(0x[0-9a-fA-F]+)\s*$',text,re.M)
 require(len(ids)==1 and ids[0].lower() in MODEL_IDS,'USB model is not an unambiguous ZX300 ID; refusing firmware write (including spoofed WM1 IDs).')
 return ids[0].lower()

def usb_serial(tool,drive):
 text=command([tool,'-c',drive,'get_dnk_prop','serial_num'])
 values=re.findall(r'^Serial number:\s*([A-Za-z0-9_-]{1,64})\s*$',text,re.M)
 require(len(values)==1,'Cannot bind the USB device serial; refusing upgrade.')
 return values[0]

def volume(value=None,base="walkman-one"):
 require(sys.platform=='win32','Automatic mass-storage bootstrap currently supports Windows only.')
 if value:
  require(re.fullmatch(r'[A-Za-z]:[\\/]?',value),'Expected a drive letter such as E:')
  candidates=[Path(value[:2]+'\\')]
 else:
  candidates=[Path(chr(c)+':\\') for c in range(65,91) if ctypes.windll.kernel32.GetLogicalDrives() & (1<<(c-65))]
 candidates=[p for p in candidates if (p/'MUSIC').is_dir() and ((p/'CFW').is_dir() if base=='walkman-one' else not (p/'CFW').exists())]
 require(len(candidates)==1,'Connect exactly one compatible internal storage volume. Stock installation refuses CFW markers; do not delete them to bypass detection.')
 return candidates[0]

def flush_volume(drive):
 from ctypes import wintypes as w
 k=ctypes.WinDLL('kernel32',use_last_error=True)
 k.CreateFileW.argtypes=[w.LPCWSTR,w.DWORD,w.DWORD,w.LPVOID,w.DWORD,w.DWORD,w.HANDLE];k.CreateFileW.restype=w.HANDLE
 k.FlushFileBuffers.argtypes=[w.HANDLE];k.FlushFileBuffers.restype=w.BOOL
 k.CloseHandle.argtypes=[w.HANDLE]
 h=k.CreateFileW('\\\\.\\'+drive,0xC0000000,3,None,3,0,None)
 require(h!=ctypes.c_void_p(-1).value,'Cannot flush USB volume; run as administrator.')
 try:require(k.FlushFileBuffers(h),'USB volume flush failed; upgrade was not triggered.')
 finally:k.CloseHandle(h)

def overlay(destination,base="walkman-one"):
 with open(destination,'wb') as raw, gzip.GzipFile(filename='',fileobj=raw,mode='wb',mtime=0) as compressed, tarfile.open(fileobj=compressed,mode='w') as tar:
  for name in ['run.sh','enable-adb.sh']:
   source='run-stock.sh' if name=='run.sh' and base=='stock' else name
   data=(HERE/'bootstrap'/source).read_bytes();m=tarfile.TarInfo(name);m.size=len(data);m.mode=0o755
   tar.addfile(m,io.BytesIO(data))

def prepare_payload(out,core):
 cache=out/'downloads';cache.mkdir(exist_ok=True)
 if offline.enabled():
  if core:require(file_sha(core)==CORE['sha256'],'Core does not match this release')
  target=offline.prepare_full(out,CORE['sha256'])
 else:
  core=Path(core) if core else download(CORE['url'],CORE['sha256'],cache)
  require(file_sha(core)==CORE['sha256'],'This bootstrap requires the pinned core package for this release')
  target=prepare_cached(core,out,cache)
 return target

def prepare(out,core,base="walkman-one"):
 target=prepare_payload(out,core)
 cache=out/'downloads'
 lock=json.loads((HERE/'first_install/bootstrap.lock.json').read_text())[base]
 for role in ['install','uninstall']:
  s=lock[role];src=download(s['url'],s['sha256'],cache)
  if role=='install':
   with tarfile.open(src) as tar:
    members=[m for m in tar.getmembers() if m.name=='NW_WM_FW.UPG']
    require(len(members)==1 and members[0].isfile() and members[0].size<128*1024*1024,'Unexpected upstream archive')
    data=tar.extractfile(members[0]).read();require(hashlib.sha256(data).hexdigest()==(STOCK_UPG_SHA if base=='stock' else UPG_SHA),'UPG hash mismatch')
    (out/'NW_WM_FW.UPG').write_bytes(data)
  else:shutil.copy2(src,out/s['name'])
 tool=out/'scsitool.exe';shutil.copy2(download(SCSI['url'],SCSI['sha256'],cache),tool)
 overlay(out/'userdata.tar.gz',base)
 return target,tool

def stage_files(root,out,token):
 for name in ['NW_WM_FW.UPG','userdata.tar.gz','userdata','steps',TOKEN_FILE]:
  require(not (root/name).exists(),'Existing '+name+' on player; stop and resolve the prior update first.')
 require(shutil.disk_usage(root).free>256*1024*1024,'At least 256 MiB required for bootstrap staging/backup')
 for name in ['NW_WM_FW.UPG','userdata.tar.gz',TOKEN_FILE]:
  data=(out/name).read_bytes() if name!=TOKEN_FILE else token.encode('ascii')
  with (root/name).open('xb') as f:f.write(data);f.flush();os.fsync(f.fileno())
  require(file_sha(root/name)==hashlib.sha256(data).hexdigest(),'USB write verification failed')

def wait_adb(adb,state,timeout):
 deadline=time.monotonic()+timeout;last_notice=0
 while time.monotonic()<deadline:
  rows=command([adb,'devices']).splitlines()[1:]
  serials=[r.split()[0] for r in rows if len(r.split())==2 and r.split()[1]=='device']
  require(len(serials)<=1,'Disconnect other ADB devices before continuing; no automatic device selection.')
  if serials:
   d=full.FullDevice(serials[0],adb)
   d.shell_timeout=10
   try:
    # Only read commands until the staged challenge and physical model match.
    require(d.shell('cat /contents/'+TOKEN_FILE)==state['token'],'Different device')
    full.storage_ready(d)
    require(full.check(d)==state['model'],'Physical model changed')
    if state.get('base')=='stock':d.shell('test ! -f /opt2/stock/conf_bk')
    d.shell_timeout=900
    return d
   except (ValueError,subprocess.SubprocessError):pass
  if time.monotonic()-last_notice>20:
   print('Waiting for both upstream update boots and root ADB; if the player is already running, close USB mass storage and keep ADB enabled.',flush=True);last_notice=time.monotonic()
  time.sleep(2)
 raise ValueError('Timed out. Do not reflash. If Sony boots normally, enable ADB in Wampy Debug and rerun this same setup directory to resume.')

def wait_activation(d,timeout):
 deadline=time.monotonic()+timeout
 d.shell_timeout=10
 last_notice=0
 while time.monotonic()<deadline:
  try:
   d.shell('test -f /data/zx300-remix-first/complete && test ! -f /data/zx300-remix-first/rolled-back')
   d.shell('for pf in /tmp/zx300-launcher.pid /tmp/zx300-wiliwili/pid; do test -s "$pf" || exit 1; read p < "$pf"; case "$p" in '+"''|*[!0-9]*) exit 1;; esac; kill -0 \"$p\" || exit 1; done")
   d.shell(full.B+' grep -l libzx300_display_r7.so /proc/[0-9]*/maps >/dev/null')
   d.shell_timeout=900
   return
  except (ValueError,subprocess.SubprocessError):time.sleep(3)
  if time.monotonic()-last_notice>20:
   print('Waiting for Remix services after the activation reboot...',flush=True);last_notice=time.monotonic()
 raise ValueError('Installation completed, but startup verification timed out. Keep the setup folder and inspect the player; firmware will not be reflashed on resume.')

def run(a):
 require(sys.platform=='win32','Windows is required for the automatic USB bootstrap; see docs/ONE_CLICK.md.')
 require(shutil.which(a.adb),'ADB is missing. Use the complete Windows bundled ZIP, or pass --adb with an executable path.')
 out=a.work_dir.expanduser().resolve();out.mkdir(parents=True,exist_ok=True)
 journal=out/'setup-state.json'
 state=load(journal) if journal.exists() else None
 base=getattr(a,'base','walkman-one')
 require(base in ('stock','walkman-one'),'Invalid base')
 if state:require(state.get('base','walkman-one')==base,'This journal belongs to a different firmware route; preserve it for recovery')
 if state and state['stage']=='verified':print('This setup already completed. No changes made.');return
 if state and state['stage']=='installing':target=prepare_payload(out,a.core);tool=None
 else:target,tool=prepare(out,a.core,base)
 if not state:
  root=volume(a.drive,base);drive=str(root)[:2];mid=model(tool,drive)
  identity=usb_serial(tool,drive)
  for n in ['.wiliwili-zx300','.astrapod-zx300','ZX300-Remix-Backups','ZX300-Remix-Bootstrap-Backup']:
   require(not (root/n).exists(),'An existing Remix/bootstrap environment is present; use its existing updater or resume its setup journal.')
  backup=a.stock_backup
  skip_system_backup=getattr(a,'skip_system_backup',False) is True
  require(not skip_system_backup or base=='stock','Backup skipping is only supported by the stock GUI route')
  if not backup and not skip_system_backup and a.interactive:backup=Path(input('Path to your completed stock/WBRt backup folder: ').strip().strip('"'))
  require(skip_system_backup or (backup is not None and backup.is_dir() and any(p.is_file() and p.stat().st_size>0 for p in backup.rglob('*'))),'An existing stock backup folder is required. This program cannot certify its restorability.')
  print('Plan:',MODEL_IDS[mid],drive,base+' -> Wampy v1.14.1 -> Remix -> activation reboot. The upstream updater writes the boot image.')
  if not a.apply:print('Read-only device preflight complete. Add --apply to install.');return
  if a.interactive:require(input('Keep USB connected. Type INSTALL to proceed: ').strip()=='INSTALL','Cancelled')
  state={'schema':1,'base':base,'stage':'prepared','token':os.urandom(32).hex(),'model':mid,'drive':drive,'usb_serial':identity,'stock_backup':str(backup.resolve()) if backup else None,'skip_system_backup':skip_system_backup,'manual_stock_override':getattr(a,'manual_stock_override',False) is True,'bundle_sha256':file_sha(target)}
  save(journal,state)
 require(a.apply,'Use --apply to resume this transaction; it will never automatically retry a firmware trigger.')
 require(state['bundle_sha256']==file_sha(target),'Prepared full bundle changed')
 if state['stage']=='prepared':
  root=volume(state['drive'],base);require(model(tool,state['drive'])==state['model'],'Different USB model')
  require(usb_serial(tool,state['drive'])==state['usb_serial'],'Different USB device')
  stage_files(root,out,state['token']);state['stage']='staged';save(journal,state)
 if state['stage']=='staged':
  root=volume(state['drive'],base);require(model(tool,state['drive'])==state['model'],'Different USB model')
  require(usb_serial(tool,state['drive'])==state['usb_serial'],'Different USB device')
  require((root/TOKEN_FILE).read_text()==state['token'],'Different player/token')
  for n in ['NW_WM_FW.UPG','userdata.tar.gz']:require(file_sha(root/n)==file_sha(out/n),'Staged file changed')
  flush_volume(state['drive'])
  state['stage']='trigger-attempted';save(journal,state)  # journal BEFORE sending command
  command([tool,'-c','-s','nw-zx300',state['drive'],'do_fw_upgrade'])
  state['stage']='waiting-adb';save(journal,state)
 if state['stage'] in ['trigger-attempted','waiting-adb','ready']:
  d=wait_adb(a.adb,state,a.timeout);state['stage']='ready';state['serial']=d.prefix[-1];save(journal,state)
  boot=out/'bootstrap-backup';boot.mkdir(exist_ok=True)
  remote='/contents/ZX300-Remix-Bootstrap-Backup/'+state['token']+'/boot-before.img'
  d.pull(remote,boot/'boot-before.img')
  require(d.shell(full.B+' sha256sum '+remote).split()[0]==file_sha(boot/'boot-before.img'),'Boot backup copy mismatch')
  # First-install has its own checksum guards and durable rollback journal.
  full.install(d,target,out/'remix-backup',False)
  full.idle(d)
  state['stage']='installing';save(journal,state)
  full.install(d,target,out/'remix-backup',True)
  state['stage']='installed';save(journal,state)
 elif state['stage']=='installing':
  require(state.get('serial'),'Original ADB identity is missing; retain the transaction')
  d=full.FullDevice(state['serial'],a.adb)
  require(d.shell('cat /contents/'+TOKEN_FILE)==state['token'],'Different player/token')
  require(full.check(d,False)==state['model'],'Different physical model')
  boot=out/'bootstrap-backup'/'boot-before.img'
  require(boot.is_file() and not boot.is_symlink() and boot.stat().st_size==16777216,'Original 16 MiB boot backup is required for bootstrap continuation')
  remote='/contents/ZX300-Remix-Bootstrap-Backup/'+state['token']+'/boot-before.img'
  require(d.shell(full.B+' sha256sum '+remote).split()[0]==file_sha(boot),'Original boot backup differs from player')
  full.resume_install(d,target,out/'remix-backup',True)
  state['stage']='installed';save(journal,state)
 if state['stage']=='installed':
  d=full.FullDevice(state['serial'],a.adb)
  require(d.shell('cat /contents/'+TOKEN_FILE)==state['token'],'Different player')
  require(full.check(d,False)==state['model'],'Different model')
  d.shell('test -f /data/zx300-remix-first/complete && '+full.B+' rm /contents/'+TOKEN_FILE)
  d.shell(full.B+' sync')
  state['stage']='activation-requested';save(journal,state)
  # A failed USB return after reboot is uncertain, not permission to retry it.
  subprocess.run(d.prefix+['reboot'],check=True,timeout=30)
  time.sleep(10)
 if state['stage']=='activation-requested':
  d=full.FullDevice(state['serial'],a.adb)
  wait_activation(d,min(a.timeout,300))
  require(full.check(d,False)==state['model'],'Different model after activation')
  state['stage']='verified';save(journal,state)
  print('Installed, rebooted and startup-checked. No separate Wampy menu step is needed. Test audio, touch and network on the player.')
  print('Backups:',out/'remix-backup','and',out/'bootstrap-backup')

def main():
 p=argparse.ArgumentParser(description=__doc__)
 p.add_argument('--work-dir',type=Path,default=Path('zx300-setup'));p.add_argument('--drive')
 p.add_argument('--stock-backup',type=Path);p.add_argument('--core',type=Path)
 p.add_argument('--adb',default='adb');p.add_argument('--timeout',type=int,default=900)
 p.add_argument('--apply',action='store_true');p.add_argument('--interactive',action='store_true')
 a=p.parse_args()
 if sys.platform=='win32' and a.apply and not ctypes.windll.shell32.IsUserAnAdmin():
  # UAC remains an explicit OS prompt. Pass a quoted argv, not interpolated code.
  params=subprocess.list2cmdline([str(Path(__file__).resolve())]+sys.argv[1:])
  execute=ctypes.windll.shell32.ShellExecuteW
  execute.argtypes=[ctypes.c_void_p,ctypes.c_wchar_p,ctypes.c_wchar_p,ctypes.c_wchar_p,ctypes.c_wchar_p,ctypes.c_int]
  execute.restype=ctypes.c_void_p
  result=execute(None,'runas',sys.executable,params,os.getcwd(),1)
  require((result or 0)>32,'Administrator elevation cancelled or failed')
  return
 run(a)
if __name__=='__main__':
 try:main()
 except (ValueError,OSError,KeyError,subprocess.SubprocessError,tarfile.TarError) as e:
  print('Stopped:',e,file=sys.stderr);sys.exit(1)
