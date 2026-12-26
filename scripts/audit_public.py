#!/usr/bin/env python3
"""Check tracked publish inputs, including nested patch text. No network access."""
from pathlib import Path
import re,subprocess,sys,json,hashlib
root=Path(__file__).resolve().parents[1]
paths=subprocess.check_output(['git','ls-files','-z'],cwd=root).decode().split('\0')
bad=[]
patterns=[rb'/Users/[^/\s]+/',rb'/var/folders/',rb'-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----',rb'gh[pousr]_[A-Za-z0-9]{30,}',rb'github_pat_[A-Za-z0-9_]{30,}',rb'(?:MUSIC_U|__csrf)\s*[=:]\s*[\x22\x27]?[A-Za-z0-9%_-]{40,}']
for name in filter(None,paths):
 p=root/name
 if p.is_symlink():bad.append((name,'symlink'));continue
 if Path(name).parts[0] in {'sources','build','evidence','firmware','backups','dist'}:bad.append((name,'private/generated tree'))
 data=p.read_bytes()
 if len(data)>25*1024*1024:bad.append((name,'unexpected large file'))
 if data.startswith((b'\x7fELF',b'PK\x03\x04')):bad.append((name,'binary/archive in source release'))
 for pat in ([] if name == 'scripts/audit_public.py' else patterns):
  if re.search(pat,data):bad.append((name,'potential private material; inspect locally'))
lock=json.loads((root/'upstream.lock.json').read_text())['astrapod']
if hashlib.sha256((root/lock['patch']).read_bytes()).hexdigest()!=lock['patch_sha256']:bad.append(('astrapod patch','hash mismatch'))
for n,reason in bad:print(n+': '+reason,file=sys.stderr)
if bad:sys.exit(1)
print('Public-source allowlist/pattern and patch-hash checks: PASS ('+str(len(list(filter(None,paths))))+' tracked files).')
