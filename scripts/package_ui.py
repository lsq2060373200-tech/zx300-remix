#!/usr/bin/env python3
"""Package authored UI only."""
from pathlib import Path
import sys, subprocess, json, hashlib, zipfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'installer'))
from remix import TARGETS, read_bundle
out=ROOT/'dist';out.mkdir(exist_ok=True)
js=out/'sony-cloud-body.js'
subprocess.run([sys.executable,str(ROOT/'tools/build_sony_cloud_script.py'),'--output',str(js)],check=True)
files={'sony-cloud-body.js':js}
commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip()
manifest={'source_commit':commit,'schema':1,'kind':'existing-r15-ui-update','version':'0.1.0-preview.1','files':{}}
payload={n:p.read_bytes() for n,p in files.items()}
for n,data in payload.items():manifest['files'][n]={'target':TARGETS[n],'size':len(data),'sha256':hashlib.sha256(data).hexdigest()}
archive=out/'zx300-remix-ui-0.1.0-preview.1.zip'
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
 z.writestr('manifest.json',json.dumps(manifest,indent=2)+'\n')
 for n,data in payload.items():z.writestr('payload/'+n,data)
read_bundle(archive)
print('Verified UI update:',archive.name)
