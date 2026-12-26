from pathlib import Path
import hashlib,importlib.util,io,json,os,subprocess,sys,tarfile,tempfile,unittest,zipfile
from unittest.mock import patch
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'installer'))
from first_install import archive as a,layout as l,transaction as t
spec=importlib.util.spec_from_file_location('full_installer',ROOT/'installer/first_install.py');cli=importlib.util.module_from_spec(spec);spec.loader.exec_module(cli)

class Bundles(unittest.TestCase):
 def setUp(self):self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
 def tearDown(self):self.tmp.cleanup()
 def make(self,extra=None,missing=False):
  names=l.REQUIRED[:-1] if missing else l.REQUIRED
  files={n:{'size':3,'mode':420,'sha256':a.sha(b'new')} for n in names}
  if extra:files[extra]={'size':3,'mode':420,'sha256':a.sha(b'new')}
  m={'schema':2,'kind':'first-install-core','files':files,'runtime':{'packages':{},'files':{}}}
  p=self.root/'core.zip'
  with zipfile.ZipFile(p,'w') as z:
   for n in files:z.writestr('payload/'+n,b'new')
   z.writestr('manifest.json',json.dumps(m))
  return p
 def test_core_is_not_directly_installable(self):
  p=self.make();a.inspect(p,False)
  with self.assertRaises(ValueError):a.inspect(p)
 def test_missing_component(self):
  with self.assertRaises(ValueError):a.inspect(self.make(missing=True),False)
 def test_path_escape(self):
  with self.assertRaises(ValueError):a.inspect(self.make('system/vendor/rockbox-zx300/../evil'),False)
 def test_no_boot_partition(self):
  with self.assertRaises(ValueError):a.inspect(self.make('dev/block/boot'),False)
 def test_download_requires_https(self):
  with self.assertRaises(ValueError):a.download('http://example.test/file','a'*64,self.root)
 def test_prepared_cache_tracks_core_and_preserves_old_packages(self):
  core=self.make();legacy=self.root/'zx300-remix-full.zip';legacy.write_bytes(b'old recovery package')
  with patch.object(a,'RUNTIME_REQUIRED',[]):
   first=a.prepare_cached(core,self.root,self.root)
   self.assertEqual(first,a.prepare_cached(core,self.root,self.root))
   with zipfile.ZipFile(core) as z:payload={n:z.read(n) for n in z.namelist()}
   m=json.loads(payload['manifest.json']);m['version']='next';payload['manifest.json']=json.dumps(m).encode()
   with zipfile.ZipFile(core,'w') as z:
    for n,data in payload.items():z.writestr(n,data)
   second=a.prepare_cached(core,self.root,self.root)
   self.assertNotEqual(first,second);self.assertTrue(first.exists())
   self.assertEqual(a.inspect(second)['source_core_sha256'],a.file_sha(core))
   self.assertEqual(legacy.read_bytes(),b'old recovery package')
 def test_self_consistent_but_wrong_cached_core_rejected(self):
  core=self.make()
  with patch.object(a,'RUNTIME_REQUIRED',[]):
   target=a.prepare_cached(core,self.root,self.root)
   with zipfile.ZipFile(target) as z:payload={n:z.read(n) for n in z.namelist()}
   m=json.loads(payload['manifest.json']);n=next(iter(m['files']))
   payload['payload/'+n]=b'bad';m['files'][n]['sha256']=a.sha(b'bad')
   payload['manifest.json']=json.dumps(m).encode()
   with zipfile.ZipFile(target,'w') as z:
    for n,data in payload.items():z.writestr(n,data)
   with self.assertRaisesRegex(ValueError,'pinned core'):a.prepare_cached(core,self.root,self.root)
 def test_assemble_extracts_only_pinned_regular_members(self):
  data=b'library';buf=io.BytesIO()
  with tarfile.open(fileobj=buf,mode='w:gz') as tar:
   item=tarfile.TarInfo('./usr/lib/libfixture.so');item.size=len(data);tar.addfile(item,io.BytesIO(data))
   item=tarfile.TarInfo('../../escape');item.size=3;tar.addfile(item,io.BytesIO(b'bad'))
  body=buf.getvalue();header=('data.tar.gz/'.ljust(16)+'0'.ljust(12)+'0'.ljust(6)+'0'.ljust(6)+'100644'.ljust(8)+str(len(body)).ljust(10)+'`\n').encode()
  deb=b'!<arch>\n'+header+body+(b'\n' if len(body)%2 else b'')
  digest=a.sha(deb);(self.root/digest).write_bytes(deb)
  p=self.make();m=a.inspect(p,False);n='contents/.astrapod-zx300/fonts-r14/libfixture.so'
  m['runtime']={'packages':{'fixture':{'url':'https://example.test/fixture.deb','sha256':digest}},'files':{n:{'package':'fixture','member':'usr/lib/libfixture.so','sha256':a.sha(data)}}}
  with zipfile.ZipFile(p,'w') as z:
   for name in m['files']:z.writestr('payload/'+name,b'new')
   z.writestr('manifest.json',json.dumps(m))
  with patch.object(a,'RUNTIME_REQUIRED',[n]):
   out=a.assemble(p,self.root/'full.zip',self.root);result=a.inspect(out)
  self.assertIn(n,result['files']);self.assertFalse((self.root/'escape').exists())
  with self.assertRaises(ValueError):a.assemble(p,out,self.root)

BB=r'''#!/usr/bin/env python3
import os,sys,hashlib,subprocess
from pathlib import Path
cmd,*args=sys.argv[1:];root=Path(os.environ['MOCK_ROOT'])
if cmd=='id':print(0);sys.exit(0)
if cmd=='flock':
 import fcntl
 fcntl.flock(int(args[-1]),fcntl.LOCK_EX|fcntl.LOCK_NB);sys.exit(0)
if cmd=='mount':
 with (root/'mount.log').open('a') as f:f.write(' '.join(args)+'\n')
 sys.exit(0)
if cmd in ('sync','usleep'):sys.exit(0)
if cmd in ('sha256sum','md5sum'):
 digest=lambda n:getattr(hashlib,'sha256' if cmd=='sha256sum' else 'md5')(Path(n).read_bytes()).hexdigest()
 if args[0]=='-c':
  for line in Path(args[1]).read_text().splitlines():
   h,n=line.split('  ',1)
   if digest(n)!=h:sys.exit(1)
 else:
  for n in args:print(digest(n)+'  '+n)
 sys.exit(0)
if cmd=='mv' and args[-1]==os.environ.get('FAIL_AT') and not (root/'failed').exists():
 (root/'failed').touch();sys.exit(1)
assert cmd in {'grep','mkdir','cp','cmp','chmod','mv','touch','rmdir','cat','rm','cut','find','dd','sed'},cmd
sys.exit(subprocess.run([cmd]+args).returncode)
'''
class Transactions(unittest.TestCase):
 def exercise(self,fail=False,bad_model=False):
  with tempfile.TemporaryDirectory() as tmp:
   r=Path(tmp);bb=r/'busybox';bb.write_text(BB);bb.chmod(0o755)
   for n in ['data','contents','tmp','system/vendor/sony/lib','proc/asound/card0/pcm0p/sub0']: (r/n).mkdir(parents=True,exist_ok=True)
   (r/'proc/cmdline').write_text('icx_pm_helper.icx_modelid='+('0x10000000' if bad_model else '0x23000006')+' rest\n')
   (r/'proc/asound/card0/pcm0p/sub0/status').write_text('closed\n')
   (r/'init.wampy.rc').write_text('service wampy /bin/logwrapper '+str(r)+'/'+l.WAMPY+'\n  oneshot\n')
   for n,data in [(l.WAMPY,b'original-wampy'),(l.APPCFG,b'name: HgrmMediaPlayerApp\ncommand: HgrmMediaPlayerApp\n'),(l.QEGLFS,b'original-qeglfs')]:
    p=r/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data)
   p=r/l.QEGLFS_VENDOR;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'stock-qeglfs')
   original={n:(r/n).read_bytes() for n in l.ORIGINALS}
   stage=r/'contents/stage';stage.mkdir();(stage/'receipt.json').write_text('{}')
   names=[n+'/fixture' for n in l.ROOTS]+l.SYSTEM_FILES+[l.WAMPY];m={'files':{}}
   for n in names:
    p=stage/'payload'/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'new');m['files'][n]={'sha256':a.sha(b'new'),'mode':493,'size':3}
   (stage/'payload.sha256').write_text(''.join(a.sha(b'new')+'  payload/'+n+'\n' for n in names))
   def run(rollback=False):
    with patch.object(t,'HASHES',{}),patch.object(t,'RADIO_MD5',{}),patch.object(t,'WAMPY_SHA256',a.sha(b'original-wampy')),patch.object(t,'QEGLFS_WAMPY_SHA256',a.sha(b'original-qeglfs')),patch.object(t,'QEGLFS_STOCK_SHA256',a.sha(b'stock-qeglfs')):s=t.script('/contents/stage','/contents/backup',m,rollback)
    s=s.replace(t.B,'__BB__').replace('/payload/system','/payload/__SYSREL__').replace('/payload/contents','/payload/__CONTREL__')
    mapping={p:'__PATH'+str(i)+'__' for i,p in enumerate(['/system','/contents','/data','/proc','/tmp','/init.wampy.rc'])}
    for p,k in mapping.items():s=s.replace(p,k)
    for p,k in mapping.items():s=s.replace(k,str(r)+p)
    s=s.replace('__BB__',str(bb)).replace('__SYSREL__','system').replace('__CONTREL__','contents');env=dict(os.environ,MOCK_ROOT=str(r))
    s='getprop() { test "$1" = init.svc.wampy; echo stopped; }\n'+s
    if fail and not rollback:env['FAIL_AT']=str(r/l.WAMPY)
    return subprocess.run(['sh','-c',s],capture_output=True,text=True,env=env)
   result=run();self.assertEqual(result.returncode==0,not(fail or bad_model),result.stdout+result.stderr)
   if bad_model:self.assertFalse((r/'contents/backup').exists());return
   self.assertIn('remount,ro',(r/'mount.log').read_text());self.assertTrue((r/'data/zx300-remix-first.lock').is_file())
   for n,label in [(l.WAMPY,'wampy'),(l.APPCFG,'appcfg'),(l.QEGLFS,'qeglfs')]:self.assertEqual((r/'contents/backup'/label).read_bytes(),original[n])
   if fail:
    for n in l.ORIGINALS:self.assertEqual((r/n).read_bytes(),original[n])
    self.assertFalse((r/'data/rockbox-zx300/enabled').exists())
   else:
    self.assertTrue((r/'data/zx300-remix-first/complete').exists());self.assertIn(b'ZX300NativeUI',(r/l.APPCFG).read_bytes())
    self.assertEqual((r/l.QEGLFS).read_bytes(),b'stock-qeglfs')
   # Rollback works both after successful install and a partial activation.
   user=r/'contents/.astrapod-zx300/cloud/my-music.mp3';user.parent.mkdir(parents=True,exist_ok=True);user.write_bytes(b'user')
   account=r/'data/rockbox-zx300/account';account.parent.mkdir(parents=True,exist_ok=True);account.write_bytes(b'private')
   result=run(True);self.assertEqual(result.returncode,0,result.stdout+result.stderr)
   for n in l.ORIGINALS:self.assertEqual((r/n).read_bytes(),original[n])
   self.assertEqual(user.read_bytes(),b'user');self.assertEqual(account.read_bytes(),b'private')
   self.assertFalse((r/l.ROOTS[0]).exists());self.assertFalse((r/'data/rockbox-zx300/enabled').exists())
 def test_install_and_rollback(self):self.exercise()
 def test_failed_activation_restores_sony_and_can_rollback(self):self.exercise(fail=True)
 def test_wrong_model_never_writes(self):self.exercise(bad_model=True)

class Models(unittest.TestCase):
 def test_compiled_model_guard(self):
  with tempfile.TemporaryDirectory() as tmp:
   p=Path(tmp);src=p/'test.c';src.write_text('#include "'+str(ROOT/'tools/zx300_model.h')+'"\nint main(int c,char **v){return zx300_model_from_cmdline(v[1])?0:1;}\n')
   subprocess.run(['cc',str(src),'-o',str(p/'test')],check=True)
   for id in ['04','06','07']:self.assertEqual(subprocess.run([str(p/'test'),'icx_pm_helper.icx_modelid=0x230000'+id]).returncode,0)
   for line in ['icx_pm_helper.icx_modelid=0x23000005','xicc icx_pm_helper.icx_modelid=0x23000004evil','Xicx_pm_helper.icx_modelid=0x23000004','model=0x23000004']:self.assertNotEqual(subprocess.run([str(p/'test'),line]).returncode,0)
if __name__=='__main__':unittest.main()
