from pathlib import Path
import hashlib, io, json, tarfile, urllib.request, zipfile, os
from .layout import allowed,REQUIRED
MAX_SIZE=1024*1024*1024
# Local build: the wiliwili application and its isolated runtime are omitted.
RUNTIME_REQUIRED=[]

def sha(data):return hashlib.sha256(data).hexdigest()
def file_sha(path):
 h=hashlib.sha256()
 with open(path,'rb') as f:
  for b in iter(lambda:f.read(1024*1024),b''):h.update(b)
 return h.hexdigest()
def download(url,digest,cache):
 from . import offline
 if offline.enabled():return offline.dependency(digest)
 if not url.startswith('https://'):raise ValueError('HTTPS required')
 p=Path(cache)/digest;p.parent.mkdir(parents=True,exist_ok=True)
 if p.is_file() and file_sha(p)==digest:return p
 part=p.with_suffix('.part')
 with urllib.request.urlopen(url,timeout=90) as r,part.open('wb') as f:
  total=0
  while True:
   chunk=r.read(1024*1024)
   if not chunk:break
   total+=len(chunk)
   if total>MAX_SIZE:raise ValueError('Download exceeds size limit')
   f.write(chunk)
 if file_sha(part)!=digest:part.unlink();raise ValueError('Download hash mismatch')
 os.replace(part,p);return p

def inspect(path,complete=True):
 with zipfile.ZipFile(path) as z:
  names=z.namelist()
  if len(names)!=len(set(names)) or len(names)>20000:raise ValueError('Duplicate/excessive ZIP entries')
  if sum(x.file_size for x in z.infolist())>MAX_SIZE:raise ValueError('ZIP size limit')
  if any((x.external_attr>>16)&0o170000==0o120000 for x in z.infolist()):raise ValueError('Symlink ZIP member')
  m=json.loads(z.read('manifest.json'))
  if m.get('schema')!=2 or m.get('kind') not in ['first-install-core','first-install-complete']:raise ValueError('Wrong package kind')
  if complete and m['kind']!='first-install-complete':raise ValueError('Run prepare to assemble runtime dependencies first')
  files=m['files']
  if not set(REQUIRED)<=set(files) or set(names)!={'manifest.json'}|{'payload/'+n for n in files}:raise ValueError('Missing/extra payloads')
  for n,s in files.items():
   if not allowed(n) or s['mode'] not in [420,493]:raise ValueError('Forbidden destination/mode: '+n)
   i=z.getinfo('payload/'+n)
   if i.file_size!=s['size'] or sha(z.read(i))!=s['sha256']:raise ValueError('Bad payload hash: '+n)
  if complete:
   if not set(RUNTIME_REQUIRED)<=set(files):raise ValueError('Required runtime loader/libraries missing')
   for n,s in m['runtime']['files'].items():
    if n not in files or files[n]['sha256']!=s['sha256']:raise ValueError('Missing runtime dependency: '+n)
  return m

def deb_data(path):
 # ar container: read only the data tarball, never execute maintainer scripts.
 with open(path,'rb') as f:
  if f.read(8)!=b'!<arch>\n':raise ValueError('Not a deb/ar archive')
  while True:
   h=f.read(60)
   if not h:break
   if len(h)!=60 or h[-2:]!=b'`\n':raise ValueError('Bad ar member')
   name=h[:16].decode().strip().rstrip('/');size=int(h[48:58]);data=f.read(size)
   if len(data)!=size:raise ValueError('Truncated ar member')
   if size%2:f.read(1)
   if name.startswith('data.tar'):return tarfile.open(fileobj=io.BytesIO(data),mode='r:*')
 raise ValueError('Missing data tar in deb')

def assemble(core,out,cache):
 m=inspect(core,False);m['kind']='first-install-complete'
 m['source_core_sha256']=file_sha(core)
 runtime=m['runtime'];by_package={}
 for n,s in runtime['files'].items():by_package.setdefault(s['package'],[]).append((n,s))
 out=Path(out)
 if out.exists():raise ValueError('Refusing to overwrite existing output')
 partial=out.with_suffix('.partial')
 try:
  with zipfile.ZipFile(core) as src,zipfile.ZipFile(partial,'w',zipfile.ZIP_DEFLATED,compresslevel=5) as dst:
   for n in m['files']:dst.writestr('payload/'+n,src.read('payload/'+n))
   for key,items in by_package.items():
    spec=runtime['packages'][key];print('Runtime dependency:',key,flush=True)
    path=download(spec['url'],spec['sha256'],cache)
    with deb_data(path) as tar:
     members={x.name.lstrip('./'):x for x in tar.getmembers() if x.isfile()}
     for n,s in items:
      member=members.get(s['member'])
      if not member or member.size>128*1024*1024:raise ValueError('Missing/oversized library')
      data=tar.extractfile(member).read()
      if sha(data)!=s['sha256']:raise ValueError('Library hash mismatch')
      dst.writestr('payload/'+n,data);m['files'][n]={'mode':493,'size':len(data),'sha256':sha(data)}
   dst.writestr('manifest.json',json.dumps(m,indent=2)+'\n')
  inspect(partial);os.replace(partial,out)
 finally:
  if partial.exists():partial.unlink()
 return out

def prepare_cached(core,directory,cache):
 # A fixed filename could silently reuse a valid but obsolete full package.
 # Bind the cache to the complete core digest, and verify its provenance and
 # payloads before reuse. Preserve old packages for recovery of old journals.
 digest=file_sha(core);expected=inspect(core,False)
 target=Path(directory)/('zx300-remix-full-'+digest+'.zip')
 if not target.exists():assemble(core,target,cache)
 actual=inspect(target)
 if (actual.get('source_core_sha256')!=digest or
     actual.get('version')!=expected.get('version') or
     actual.get('runtime')!=expected.get('runtime') or
     any(actual['files'].get(n)!=spec for n,spec in expected['files'].items())):
  raise ValueError('Cached full package does not match the pinned core')
 return target
