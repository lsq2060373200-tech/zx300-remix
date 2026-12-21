import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'installer'),str(ROOT/'tests')]
from test_firmware_payload import bundle,sha
from first_install.layout import WAMPY


class Overlay(unittest.TestCase):
    def test_adds_boot_verifier_without_losing_payload_and_binds_all_checksums(self):
        source=ROOT/'tools/native_overlay.py'
        self.assertTrue(source.exists(),'Native boot completion overlay missing')
        spec=importlib.util.spec_from_file_location('native_overlay',source)
        mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
        with tempfile.TemporaryDirectory() as t:
            root=Path(t);files,m=bundle(root/'fixture.zip')
            files[WAMPY]=b'#!/bin/sh\nexec /system/vendor/unknown321/bin/wampy.zx300-original "$@"\n'
            m['files'][WAMPY].update(size=len(files[WAMPY]),sha256=sha(files[WAMPY]))
            with zipfile.ZipFile(root/'base.zip','w') as z:
                for n,b in files.items():z.writestr('payload/'+n,b)
                z.writestr('manifest.json',json.dumps(m))
            mod.build(root/'base.zip',root/'native.zip')
            with zipfile.ZipFile(root/'native.zip') as z:
                result=json.loads(z.read('manifest.json'))
                self.assertIn('system/vendor/rockbox-zx300/firmware-verify.sh',result['files'])
                checks=z.read('payload/system/vendor/rockbox-zx300/firmware-checksums.sha256').decode().splitlines()
                observed={line.split(None,1)[1]:line.split()[0] for line in checks}
                for n,s in result['files'].items():
                    if not n.endswith('/firmware-checksums.sha256'):
                        self.assertEqual(observed['/'+n],s['sha256'])
                wrapper=z.read('payload/'+WAMPY)
                self.assertEqual(wrapper.count(b'/system/vendor/rockbox-zx300/firmware-verify.sh'),1)
                self.assertIn(b'exec /system/vendor/unknown321/bin/wampy.zx300-original',wrapper)
            with self.assertRaises(FileExistsError):mod.build(root/'base.zip',root/'native.zip')

    def test_adds_boot_verifier_to_wampy_disabled_wrapper(self):
        source=ROOT/'tools/native_overlay.py'
        spec=importlib.util.spec_from_file_location('native_overlay_disabled',source)
        mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
        with tempfile.TemporaryDirectory() as t:
            root=Path(t);files,m=bundle(root/'fixture.zip')
            files[WAMPY]=b'#!/bin/sh\n# Start the Remix launcher; Wampy is intentionally disabled.\nexit 0\n'
            m['files'][WAMPY].update(size=len(files[WAMPY]),sha256=sha(files[WAMPY]))
            with zipfile.ZipFile(root/'base.zip','w') as z:
                for n,b in files.items():z.writestr('payload/'+n,b)
                z.writestr('manifest.json',json.dumps(m))
            mod.build(root/'base.zip',root/'native.zip')
            with zipfile.ZipFile(root/'native.zip') as z:
                wrapper=z.read('payload/'+WAMPY)
                verify=b'/system/vendor/rockbox-zx300/firmware-verify.sh'
                self.assertEqual(wrapper.count(verify),1)
                self.assertNotIn(b'exec /system/vendor/unknown321/bin/wampy.zx300-original',wrapper)
                self.assertTrue(wrapper.endswith(b'exit 0\n'))
                self.assertLess(wrapper.find(verify),wrapper.rfind(b'exit 0\n'))


if __name__=='__main__':unittest.main()
