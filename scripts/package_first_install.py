#!/usr/bin/env python3
"""Assemble a clean core from explicit build inputs; never copy device user data."""
from pathlib import Path,PurePosixPath
import argparse,io,json,hashlib,subprocess,sys,tarfile,zipfile,re
R=Path(__file__).resolve().parents[1];sys.path.insert(0,str(R/'installer'))
from first_install.archive import inspect,sha
p=argparse.ArgumentParser();p.add_argument('--build-workspace',type=Path,required=True);p.add_argument('--native',type=Path,required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--pan-client',type=Path,required=True);p.add_argument('--pan-audio',type=Path,required=True);a=p.parse_args()
w=a.build_workspace.resolve();files={};B='system/vendor/rockbox-zx300/'
def add(n,data,mode=0o644):
 if n in files:raise ValueError('Duplicate '+n)
 files[n]=(data,mode)
def copy(n,path,mode=0o644):add(n,Path(path).read_bytes(),mode)
for name in ['launcher','supervisor','sony-qt-probe-patch','sony-probe-send','wiliwili-controller']:
 copy(B+name,a.native/name,0o755)
for name,source in {'run.sh':'zx300_run.sh','remix-boot.sh':'remix_boot.sh','sony-handoff.sh':'zx300_sony_handoff.sh','sony-cloud-entry.sh':'zx300_sony_cloud_entry.sh','autostart.sh':'zx300_autostart.sh'}.items():copy(B+name,R/'tools'/source,0o755)
for dest,source in {'cloud-player':'cloud-player','state':'state','btmw-handoff':'btmw-handoff'}.items():copy(B+'network/'+dest,a.native/source,0o755)
copy(B+'network/client',a.pan_client,0o755)
copy(B+'network/client-audio',a.pan_audio,0o755)
copy(B+'network/cloud-music',a.native/'cloud-music',0o755)
copy(B+'wiliwili-network-probe',a.native/'wiliwili-network-probe',0o755)
for dest,source in {'networkctl.sh':'networkctl.sh','service.sh':'network_service.sh','restore.sh':'network_restore.sh','watchdog.sh':'network_watchdog.sh','worker.sh':'worker.sh','dhcp-hook.sh':'dhcp_hook.sh','stream_power.sh':'stream_power.sh'}.items():copy(B+'network/'+dest,R/'tools/pan'/source,0o755)
for target in [B+'network/ca.pem','contents/.wiliwili-zx300/ca.pem']:copy(target,w/'build/wiliwili-zx300/runtime/ca.pem')
copy('contents/.wiliwili-zx300/alsa.conf',R/'tools/wiliwili-zx300/alsa.conf')
copy('contents/.wiliwili-zx300/wiliwili',w/'build/wiliwili-zx300/r15/wiliwili',0o755)
# Only immutable resources. No player config, history, downloads or diagnostics.
for f in sorted((R/'sources/wiliwili/resources').rglob('*')):
 if f.is_file():copy('contents/.wiliwili-zx300/resources/'+f.relative_to(R/'sources/wiliwili/resources').as_posix(),f)
for name in ['ZX300NativeUI','libzx300_display_r7.so','libzx300_pacing.so']:
 copy('system/vendor/sony/'+('bin/' if name=='ZX300NativeUI' else 'lib/')+name,a.native/name,0o755)
copy(B+'libremix_qml_probe.so',R/'resources/remix-qml-probe/libremix_qml_probe.so')
add('system/vendor/sony/bin/ZX300NativeUI.mode',b'basic-paced\n')
copy('system/vendor/unknown321/bin/wampy',R/'resources/astrapod/wampy-launch-wrapper.sh',0o755)
for dest,source in [('NotoSansCJKsc-Regular.otf','NotoSansCJKsc-Regular.otf'),('LICENSE.txt','LICENSE.txt')]:copy('system/vendor/sony/fonts-zx300/'+dest,R/'resources/sony-cloud/fonts'/source)
q=R/'build/first-install/sony-cloud-body.js';q.parent.mkdir(parents=True,exist_ok=True)
subprocess.run([sys.executable,str(R/'tools/build_sony_cloud_script.py'),'--output',str(q)],check=True)
copy(B+'sony-cloud-body.js',q)
(R/'build/sony-audio').mkdir(parents=True,exist_ok=True)
subprocess.run([sys.executable,str(R/'tools/build_sony_classic_script.py')],check=True)
copy(B+'sony-classic-body.js',R/'build/sony-audio/sony-classic-body.js')
# Sanitized Rockbox payload. Original Apple assets are deliberately absent.
links={'root/.rockbox/fonts':'/contents/.astrapod-zx300/fonts-r14','root/CloudMusic':'/contents/.astrapod-zx300/cloud','root/Photos':'/contents/Photos','root/Pictures':'/contents/Pictures','root/Videos':'/contents/Videos'}
excluded={'root/.rockbox/themes/stock-art.bin','root/.rockbox/themes/app-icons.bin'}
out=io.BytesIO()
with tarfile.open(w/'build/sony-scroll-r30/payload.tar.gz') as src,tarfile.open(fileobj=out,mode='w:gz',compresslevel=6) as dst:
 for m in src:
  n=m.name
  if n in excluded or n.startswith('root/.rockbox/native-themes/nano7'):continue
  if n.startswith('/') or '..' in PurePosixPath(n).parts:raise ValueError('Unsafe AstraPod payload')
  if m.issym():
   if links.get(n)!=m.linkname:raise ValueError('Unexpected payload link')
  elif not (m.isdir() or m.isfile()):raise ValueError('Unexpected payload type')
  if m.isfile() and n not in ['rockbox.sony','rockbox-info.txt'] and not n.startswith('root/.rockbox/'):raise ValueError('Unexpected payload file')
  if any('/'+s+'/' in n for s in ['library','logs','cloud']):raise ValueError('User state in payload')
  data=src.extractfile(m).read() if m.isfile() else None
  if n=='root/.rockbox/config.cfg':data=(R/'resources/astrapod/config.cfg').read_bytes();m.size=len(data)
  m.uid=m.gid=m.mtime=0;m.uname=m.gname='';dst.addfile(m,io.BytesIO(data) if data is not None else None)
add(B+'payload.tar.gz',out.getvalue())
# Full Unicode Noto faces; map legacy theme filenames to open Noto replacements.
fonts={}
with zipfile.ZipFile(w/'build/downloads/astrapod-beta-0.4.1.zip') as z:
 for n in z.namelist():
  name=PurePosixPath(n).name
  if n.startswith('.rockbox/fonts/') and ('noto' in name or name in ['LICENSE-Noto.txt','24x24-icons.fnt','LICENSE-Material-Design-Icons.txt','NOTICE-HarmonyOS-Sans.txt']):fonts[name]=z.read(n)
 for n in z.namelist():
  name=PurePosixPath(n).name
  if '/fonts/' in n and 'helvetica' in name and name.endswith('.pbf'):
   size=int(name.split('-')[0]);candidates=[x for x in fonts if 'sans' in x and x.endswith('.pbf')]
   closest=min(candidates,key=lambda x:abs(int(x.split('-')[0])-size));fonts[name]=fonts[closest]
for n,data in fonts.items():add('contents/.astrapod-zx300/fonts-r14/'+n,data)
add('contents/.astrapod-zx300/fonts-r14/OPEN-FONT-SUBSTITUTIONS.txt',b'Legacy Helvetica filenames contain open Noto Sans replacements, not Apple fonts. See LICENSE-Noto.txt. Some theme metrics differ.\n')
for f in (R/'LICENSES').iterdir():
 if f.is_file():copy(B+'licenses/'+f.name,f)
for tree,prefix in [(w/'build/pan-r22/btstack','BTstack'),(w/'build/pan-r22/curl-8.23.0','curl'),(w/'build/pan-r22/mbedtls-3.6.8','MbedTLS'),(w/'build/pan-r22/cjson-1.7.19','cJSON')]:
 for f in tree.iterdir():
  if f.is_file() and f.name.startswith(('LICENSE','COPYING','NOTICE')):copy(B+'licenses/'+prefix+'-'+f.name,f)
# Dependency copyright files from the validated runtime, excluding any state.
for f in (w/'build/wiliwili-zx300/runtime/licenses').iterdir():
 if f.is_file() and not f.name.endswith('.copyright'):copy('contents/.wiliwili-zx300/licenses/'+re.sub(r'[^A-Za-z0-9._+-]','_',f.name),f)
m={'schema':2,'kind':'first-install-core','version':'0.4.0','source_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=R,text=True).strip(),'runtime':json.loads((R/'installer/first_install/runtime.lock.json').read_text()),'files':{}}
a.out.parent.mkdir(parents=True,exist_ok=True)
with zipfile.ZipFile(a.out,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
 for n,(data,mode) in sorted(files.items()):z.writestr('payload/'+n,data);m['files'][n]={'mode':mode,'size':len(data),'sha256':sha(data)}
 z.writestr('manifest.json',json.dumps(m,indent=2)+'\n')
inspect(a.out,False)
print('CORE verified:',a.out,len(files),'files, unpacked bytes:',sum(s['size'] for s in m['files'].values()))
