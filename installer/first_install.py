#!/usr/bin/env python3
"""First deployment after the pinned Wampy bootstrap; finalization writes boot."""
from pathlib import Path
import argparse,hashlib,io,json,os,re,shlex,subprocess,sys,tarfile,tempfile,time,zipfile
from first_install.archive import inspect,assemble,download,file_sha
from first_install import offline
from first_install.layout import MODEL_IDS,HASHES,ROOTS,SYSTEM_FILES,ORIGINALS,WAMPY,APPCFG,QEGLFS,QEGLFS_VENDOR,QEGLFS_WAMPY_SHA256,QEGLFS_STOCK_SHA256,WAMPY_SHA256,RADIO_MD5,FINALIZED
from first_install.transaction import script
from device_text import write_lf
from remix import Device,B,require
HERE=Path(__file__).resolve().parent

class FullDevice(Device):
 def shell(self,command):
  wrapped='( '+command+'\n); rc=$?; echo __ZXREMIX_RC_${rc}__'
  p=subprocess.run(self.prefix+['shell',wrapped],capture_output=True,text=True,timeout=getattr(self,'shell_timeout',900))
  text=p.stdout.replace('\r','')
  require(p.returncode==0 and text.rstrip().endswith('__ZXREMIX_RC_0__'),'Device transaction stopped: '+(text+p.stderr)[-1200:])
  return text.rsplit('__ZXREMIX_RC_',1)[0].strip()
 def push(self,source,destination):
  subprocess.run(self.prefix+['push',str(source),destination],check=True,timeout=900)
 def pull(self,source,destination):
  subprocess.run(self.prefix+['pull',source,str(destination)],check=True,stdout=subprocess.DEVNULL,timeout=900)

def check(d,fresh=True):
 require(d.shell(B+' id -u')=='0','Complete the pinned Wampy installation and enable root ADB first')
 line=d.shell('cat /proc/cmdline')
 ids=re.findall(r'(?:^|\s)icx_pm_helper.icx_modelid=(0x[0-9a-fA-F]+)(?=\s|$)',line)
 require(len(ids)==1 and ids[0] in MODEL_IDS,'Unsupported physical model; do not override the guard')
 for p,h in HASHES.items():
  require(d.shell(B+' sha256sum '+p).split()[0]==h,'Unsupported firmware/API build: '+p)
 qeglfs=d.shell(B+' sha256sum /'+QEGLFS).split()[0]
 require(qeglfs in (QEGLFS_WAMPY_SHA256,QEGLFS_STOCK_SHA256),'Unsupported libqeglfs build')
 vendor=d.shell(B+' sha256sum /'+QEGLFS_VENDOR).split()[0]
 require(vendor==QEGLFS_STOCK_SHA256,'Missing verified stock libqeglfs vendor backup')
 for p,h in RADIO_MD5.items():
  require(d.shell(B+' md5sum '+p).split()[0]==h,'Unsupported Bluetooth firmware: '+p)
 mounts=d.shell('cat /proc/mounts')
 require(any(x.split()[1]=='/system' and 'ro' in x.split()[3].split(',') for x in mounts.splitlines() if len(x.split())>3),'/system must be read-only')
 d.shell('test -r /system/lib/libMali_linux.so')
 d.shell(B+" --list | "+B+" grep -qx flock")
 if fresh:
  require(d.shell(B+' sha256sum /'+WAMPY).split()[0]==WAMPY_SHA256,'Install the pinned Wampy v1.14.1 bootstrap first')
  for n in ROOTS+SYSTEM_FILES+[WAMPY+'.zx300-original','data/rockbox-zx300','data/zx300-remix-first']:
   d.shell('test ! -e /'+n+' && test ! -L /'+n)
  cfg=d.shell('cat /'+APPCFG)
  require(cfg.splitlines().count('command: HgrmMediaPlayerApp')==1,'Unexpected Sony launch configuration')
  for n in ORIGINALS:d.shell('test ! -L /'+n)
 print('Compatible model:',MODEL_IDS[ids[0]],ids[0],'; firmware interface hashes: PASS')
 return ids[0]

def storage_ready(d):
 config=d.shell('getprop sys.sony.config').strip().lower()
 require(not any(x in config.split(',') for x in ('msc','mass_storage')), '请在播放器关闭 USB 大容量存储后继续，ADB 可以保持开启。当前只允许检测，避免电脑和播放器同时写内部存储。')
 mounts=d.shell('cat /proc/mounts')
 require(any(len(x.split())>3 and x.split()[1]=='/contents' and 'rw' in x.split()[3].split(',') and x.split()[2] not in ('tmpfs','rootfs') for x in mounts.splitlines()), '播放器内部存储尚未挂载为可写文件系统。请关闭 USB 大容量存储并等待 Sony 恢复存储，再继续原安装事务。')


def idle(d):
 d.shell('test ! -e /tmp/zx300-wiliwili/active && test ! -e /tmp/zx300-ui')
 d.shell('for f in /proc/asound/card0/pcm*p/sub0/status; do test "$(cat "$f")" = closed || exit 1; done')

def required_space(manifest):
 result={}
 for mount,prefix in [('/system','system/'),('/contents','contents/')]:
  need=sum(s['size'] for n,s in manifest['files'].items() if n.startswith(prefix))
  if mount=='/contents':need=3*sum(s['size'] for s in manifest['files'].values())
  result[mount]=need+64*1024*1024
 return result

def space(d,manifest):
 for mount,need in required_space(manifest).items():
  free=int(d.shell(B+' df -k '+mount+' | '+B+" awk 'END{print $4}'"))*1024
  require(free>need,'Not enough free space on '+mount+'; required bytes: '+str(need))

def install(d,bundle,backup_dir,apply):
 m=inspect(bundle);model=check(d);storage_ready(d);space(d,m)
 if not apply:print('Dry run passed: FULL first-install payload; no writes. Use --apply after stopping playback.');return
 idle(d)
 backup_dir=Path(backup_dir).expanduser().resolve()
 require(not backup_dir.exists(),'Use a new host backup directory')
 backup_dir.mkdir(parents=True,mode=0o700)
 tag=time.strftime('%Y%m%d-%H%M%S',time.gmtime())+'-'+os.urandom(4).hex()
 stage='/contents/.zx300-remix-stage-'+tag;remote_backup='/contents/ZX300-Remix-Backups/'+tag
 receipt={'schema':2,'transaction':tag,'model_id':model,'device_sha256':hashlib.sha256(d.prefix[-1].encode()).hexdigest(),
  'bundle_sha256':file_sha(bundle),'backup':remote_backup,'originals':{}}
 for n,label in [(WAMPY,'wampy'),(APPCFG,'appcfg'),(QEGLFS,'qeglfs')]:
  d.pull('/'+n,backup_dir/label)
  digest=file_sha(backup_dir/label)
  require(d.shell(B+' sha256sum /'+n).split()[0]==digest,'Original backup hash mismatch')
  receipt['originals'][label]=digest
 (backup_dir/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
 print('Verified host backup:',backup_dir,flush=True)
 # Construct a safe tar ourselves from validated regular ZIP members.
 with tempfile.TemporaryDirectory() as tmp:
  tmp=Path(tmp);tarpath=tmp/'stage.tar.gz'
  with zipfile.ZipFile(bundle) as z,tarfile.open(tarpath,'w:gz',compresslevel=3) as tar:
   def add(name,data,mode=0o644):
    t=tarfile.TarInfo(name);t.size=len(data);t.mode=mode;tar.addfile(t,io.BytesIO(data))
   sums=[]
   for n,s in m['files'].items():
    add('payload/'+n,z.read('payload/'+n),s['mode']);sums.append(s['sha256']+'  payload/'+n+'\n')
   add('payload.sha256',''.join(sums).encode())
   add('receipt.json',json.dumps(receipt).encode())
  tx=tmp/'transaction.sh';write_lf(tx,script(stage,remote_backup,m))
  d.shell(B+' mkdir -m 700 '+stage)
  d.push(tarpath,stage+'/stage.tar.gz');d.push(tx,stage+'/transaction.sh')
  expected=file_sha(tarpath);txhash=file_sha(tx)
  # Check staged scripts and archive before allowing the device to run/extract.
  d.shell('test "$('+B+' sha256sum '+stage+'/stage.tar.gz | '+B+' cut -d " " -f1)" = '+expected+
   ' && test "$('+B+' sha256sum '+stage+'/transaction.sh | '+B+' cut -d " " -f1)" = '+txhash+
   ' && '+B+' tar xzf '+stage+'/stage.tar.gz -C '+stage)
  print('Installing on device; keep USB connected. The device keeps its own rollback journal.',flush=True)
  result=d.shell(B+' sh '+stage+'/transaction.sh')
  require('ZXREMIX_INSTALL_COMPLETE_REBOOT_REQUIRED' in result,'No completion marker; retain backup and stage for recovery')
 d.shell(B+' rm -rf '+stage)
 print('Full installation complete. Backups retained on computer and player. Reboot normally to activate.')
 print('After verify succeeds, run first_install.py finalize to remove the Wampy boot service and payload.')
 print('Emergency bypass: create an empty ZX300_REMIX_DISABLE file at internal storage root.')

def resume_install(d,bundle,backup_dir,apply):
 from first_install.recovery import resume
 return resume(d,bundle,backup_dir,apply,check,storage_ready,idle)

def rollback(d,backup_dir,apply):
 finalized=d.shell('if test -e '+FINALIZED+'; then echo present; else echo absent; fi')
 require(finalized=='absent','Finalization is complete; first_install rollback is no longer valid; use the finalization backup.')
 model=check(d,False);storage_ready(d);root=Path(backup_dir);receipt=json.loads((root/'receipt.json').read_text())
 require(receipt['model_id']==model and receipt['device_sha256']==hashlib.sha256(d.prefix[-1].encode()).hexdigest(),'Backup belongs to another device')
 tag=receipt['transaction'];require(re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9a-f]{8}',tag),'Bad transaction ID')
 remote='/contents/ZX300-Remix-Backups/'+tag
 require(receipt['backup']==remote,'Bad backup path')
 for n in ['wampy','appcfg','qeglfs']:
  require(file_sha(root/n)==receipt['originals'][n],'Host backup corrupted')
  require(d.shell(B+' sha256sum '+remote+'/'+n).split()[0]==receipt['originals'][n],'Computer/device backups differ')
 d.shell('test "$(cat /data/zx300-remix-first/backup)" = '+remote+' && cd '+remote+' && '+B+' sha256sum -c originals.sha256')
 if not apply:print('Rollback preflight passed. User caches, accounts and pairing will be retained.');return
 idle(d)
 stage='/contents/.zx300-remix-rollback-'+os.urandom(8).hex();d.shell(B+' mkdir -m 700 '+stage)
 with tempfile.TemporaryDirectory() as tmp:
  tx=Path(tmp)/'rollback.sh';write_lf(tx,script(stage,remote,{},True));d.push(tx,stage+'/rollback.sh')
  d.shell('test "$('+B+' sha256sum '+stage+'/rollback.sh | '+B+' cut -d " " -f1)" = '+file_sha(tx))
  result=d.shell(B+' sh '+stage+'/rollback.sh');require('ZXREMIX_ROLLBACK_COMPLETE' in result,'Rollback incomplete')
 d.shell(B+' rm -rf '+stage)
 print('Remix removed; pre-Remix Wampy/Sony configuration restored. Reboot normally. Use the matching Wampy uninstaller separately to return further toward stock.')

def prepare(base,core,out,cache):
 out=Path(out);out.mkdir(parents=True,exist_ok=True)
 lock=json.loads((HERE/'first_install/bootstrap.lock.json').read_text())
 # Fetch the upstream installer and its matching uninstaller together.
 import shutil
 for role in ['install','uninstall','windows']:
  spec=lock[base][role];p=download(spec['url'],spec['sha256'],cache)
  shutil.copy2(p,out/spec['name'])
 if offline.enabled():
  from setup_walkman_one import CORE
  if core:require(file_sha(core)==CORE['sha256'],'Core does not match this release')
  prepared=offline.prepare_full(out,CORE['sha256'])
  full=out/'zx300-remix-full.zip'
  if full.exists():require(inspect(full)==inspect(prepared),'Existing prepared payload differs; preserve it for recovery')
  else:shutil.copyfile(prepared,full)
 else:
  require(core is not None,'Source checkout needs --core built from the verified main commit. See docs/FIRST_INSTALL.md.')
  full=assemble(core,out/'zx300-remix-full.zip',cache)
 (out/'SHA256SUMS').write_text(''.join(file_sha(p)+'  '+p.name+'\n' for p in sorted(out.iterdir()) if p.is_file() and p.name!='SHA256SUMS'))
 print('Prepared complete payload:',full)
 print('Selected base:',base,'; stock ZX300 does not require Walkman One.')
 print('Back up first; install Wampy v1.14.1 for this base, enable ADB and reboot, then run first_install.py install. See docs/FIRST_INSTALL.md. After verify, run finalize to remove Wampy.')

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--serial',default=os.getenv('ZX300_SERIAL'));p.add_argument('--adb',default='adb')
 sub=p.add_subparsers(dest='action',required=True)
 a=sub.add_parser('prepare');a.add_argument('--base',choices=['stock','walkman-one'],required=True,help='stock: factory Sony ZX300 (recommended); walkman-one: only if already installed');a.add_argument('--core',type=Path,help='For source installs, supply the core built from the verified main commit. See docs/FIRST_INSTALL.md.');a.add_argument('--out',type=Path,required=True);a.add_argument('--cache',type=Path,default=Path.home()/'.cache/zx300-remix')
 sub.add_parser('doctor')
 a=sub.add_parser('install');a.add_argument('bundle',type=Path);a.add_argument('--backup-dir',type=Path,required=True);a.add_argument('--apply',action='store_true')
 a=sub.add_parser('resume-install');a.add_argument('bundle',type=Path);a.add_argument('--backup-dir',type=Path,required=True);a.add_argument('--apply',action='store_true')
 a=sub.add_parser('rollback');a.add_argument('--backup-dir',type=Path,required=True);a.add_argument('--apply',action='store_true')
 a=sub.add_parser('finalize');a.add_argument('--backup-dir',type=Path,required=True);a.add_argument('--apply',action='store_true')
 sub.add_parser('verify')
 a=p.parse_args()
 if a.action=='prepare':prepare(a.base,a.core,a.out,a.cache);return
 d=FullDevice(a.serial,a.adb)
 if a.action=='doctor':check(d)
 elif a.action=='install':install(d,a.bundle,a.backup_dir,a.apply)
 elif a.action=='resume-install':resume_install(d,a.bundle,a.backup_dir,a.apply)
 elif a.action=='rollback':rollback(d,a.backup_dir,a.apply)
 elif a.action=='finalize':
  from first_install.finalize import run as finalize_run
  finalize_run(d,a.backup_dir,a.apply,check,storage_ready,idle)
 else:
  check(d,False)
  d.shell('test -f /data/zx300-remix-first/complete && test ! -f /data/zx300-remix-first/rolled-back')
  d.shell('for pf in /tmp/zx300-launcher.pid /tmp/zx300-wiliwili/pid; do test -s "$pf" || exit 1; read p < "$pf"; case "$p" in '+"''|*[!0-9]*) exit 1;; esac; kill -0 \"$p\" || exit 1; done")
  d.shell(B+' grep -l libzx300_display_r7.so /proc/[0-9]*/maps >/dev/null')
  print('Post-reboot: installed marker, launcher, controller and Sony display library present. Test login, audio and playback separately.')
if __name__=='__main__':
 try:main()
 except (ValueError,KeyError,OSError,subprocess.SubprocessError,zipfile.BadZipFile) as e:print('Stopped:',e,file=sys.stderr);sys.exit(1)
