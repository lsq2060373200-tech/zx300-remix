"""Add the normal-boot completion hook to a verified complete bundle."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import zipfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'installer'))
from first_install.archive import inspect
from first_install.layout import WAMPY

BASE='system/vendor/rockbox-zx300/'
CHECKS=BASE+'firmware-checksums.sha256'
VERIFY=BASE+'firmware-verify.sh'


def build(source,output):
    manifest=inspect(source)
    if VERIFY in manifest['files'] or CHECKS in manifest['files']:
        raise ValueError('Native completion hook is already present')
    replacements={VERIFY:(ROOT/'installer/native/device-verify.sh').read_bytes().replace(b'\r\n',b'\n')}
    with zipfile.ZipFile(source) as src:
        wrapper=src.read('payload/'+WAMPY)
        injection=b'''# Verify a recovery update after normal Sony startup, without another reboot.
if test -f /data/zx300-remix-native/pending; then
    /system/xbin/busybox sh /system/vendor/rockbox-zx300/firmware-verify.sh \\
        </dev/null >/dev/null 2>&1 &
fi
'''
        anchor=b'exec /system/vendor/unknown321/bin/wampy.zx300-original "$@"'
        exit_anchor=b'exit 0\n'
        if wrapper.count(anchor)==1:
            replacements[WAMPY]=wrapper.replace(anchor,injection+anchor)
        elif wrapper.count(exit_anchor)==1 and wrapper.endswith(exit_anchor):
            replacements[WAMPY]=wrapper[:-len(exit_anchor)]+injection+exit_anchor
        else:
            raise ValueError('Unrecognized Wampy launch wrapper')
        for name,data in replacements.items():
            manifest['files'][name]={'sha256':hashlib.sha256(data).hexdigest(),'size':len(data),'mode':0o755}
        checks=''.join(s['sha256']+'  /'+n+'\n' for n,s in sorted(manifest['files'].items())).encode()
        replacements[CHECKS]=checks
        manifest['files'][CHECKS]={'sha256':hashlib.sha256(checks).hexdigest(),'size':len(checks),'mode':0o644}
        manifest['native_completion']='RXR1'
        with zipfile.ZipFile(output,'x',zipfile.ZIP_DEFLATED,compresslevel=5) as dst:
            for name,spec in manifest['files'].items():
                data=replacements[name] if name in replacements else src.read('payload/'+name)
                if hashlib.sha256(data).hexdigest()!=spec['sha256'] or len(data)!=spec['size']:
                    raise ValueError('Input changed while creating native payload')
                dst.writestr('payload/'+name,data)
            dst.writestr('manifest.json',json.dumps(manifest,sort_keys=True,separators=(',',':')))
    inspect(output)
    return manifest


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path);parser.add_argument('output',type=Path)
    args=parser.parse_args();m=build(args.source,args.output)
    print(json.dumps({'files':len(m['files']),'completion':m['native_completion'],'device_access':False}))
