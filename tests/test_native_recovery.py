import importlib.util
from pathlib import Path
import sys
import subprocess
import tempfile
import io
import json
import tarfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'installer')]


class NativeRecovery(unittest.TestCase):
    def setUp(self):
        p=ROOT/'tools/native_recovery.py'
        self.assertTrue(p.exists(),'Self-contained recovery wrapper missing')
        spec=importlib.util.spec_from_file_location('native_recovery',p)
        self.m=importlib.util.module_from_spec(spec);spec.loader.exec_module(self.m)

    def profile(self):
        return dict(id='a'*16,model_id='0x23000004',device_sha256='b'*64,usb_serial_sha256='b'*64,
                    recovery={p:'c'*64 for p in self.m.RECOVERY_REQUIRED},
                    normal={p:'d'*64 for p in self.m.NORMAL_REQUIRED},
                    history_sha256='f'*64,history_schema=2,
                    installed_receipt_sha256='e'*64,system_bytes=838860800,
                    space_skip_bytes=2500*1024*1024,space_full_bytes=3500*1024*1024)

    def test_missing_interfaces_or_unsafe_identity_cannot_build(self):
        p=self.profile();self.m.validate(p)
        for key in self.m.RECOVERY_REQUIRED:
            q={**p,'recovery':dict(p['recovery'])};del q['recovery'][key]
            with self.subTest(key=key),self.assertRaises(ValueError):self.m.validate(q)
        for field,value in [('id','../x'),('device_sha256',''),('model_id','0x21000000')]:
            with self.subTest(field=field),self.assertRaises(ValueError):self.m.validate({**p,field:value})

    def test_host_request_is_bound_and_no_completion_before_normal_boot(self):
        p=self.profile()
        result=self.m.request_script(p,'f'*64)
        self.assertIn('RX1',result)
        self.assertIn('explicit-skip',result)
        self.assertIn('full',result)
        self.assertIn('a'*16,result)
        self.assertIn('test "$($B wc -l',result)
        self.assertIn('request_upg',result)
        self.assertNotIn('verified',result)
        self.assertNotIn('eval ',result)
        self.assertNotIn('source ',result)

    def test_reentry_restores_originals_and_never_replays_forward(self):
        from test_standalone_transaction import StandaloneTransaction, TARGETS, unix
        fixture=StandaloneTransaction();fixture.setUp()
        cases=[('prepared',None),('write-0',None),('write-1',None),(None,None),
               ('write-0','rollback'),('write-0','backup'),('write-0','request'),
               ('write-0','unknown'),(None,'completed')]
        for point,fault in cases:
            with self.subTest(point=point,fault=fault),tempfile.TemporaryDirectory(prefix='rx-fixture-') as tmp:
                root=Path(tmp);tx,device,rows=fixture.prepare(root)
                initial=fixture.execute(root,rows,checkpoint=point)
                self.assertEqual(initial.returncode,97 if point else 0,initial.stderr)
                (root/'bb').write_text('#!/bin/sh\ncase "$1" in mount|sync) exit 0;; esac\nexec "$@"\n',newline='\n')
                request=root/'request';request.write_bytes(b'bound request\n')
                (tx/'request.txt').write_bytes(request.read_bytes())
                rollback=fixture.m.script(rows,root=unix(device),transaction=unix(tx),rollback=True)
                rollback=rollback.replace('B=/xbin/busybox','B="'+unix(root/'bb')+'"').replace('$B flock -n 9','true')
                (tx/'rollback.sh').write_text(rollback,newline='\n')
                before=(device/TARGETS[0]).read_bytes()
                if fault=='rollback':(tx/'rollback.sh').write_text('exit 0\n')
                if fault=='backup':(tx/'backup/2').write_bytes(b'corrupt')
                if fault=='request':(tx/'request.txt').write_bytes(b'foreign request\n')
                if fault=='unknown':(tx/'state').write_text('unknown\n')
                if fault=='completed':(tx/'result.txt').write_bytes(b'preserved completion receipt\n')
                snippet=self.m.reentry_script(rollback.encode(), 'exit 99 # not a prewrite fixture')
                code='set -eu\nB="'+unix(root/'bb')+'"\nTX="'+unix(tx)+'"\nREQUEST="'+unix(request)+'"\n'+snippet+'\nexit 98\n'
                (root/'reentry.sh').write_text(code,newline='\n')
                result=subprocess.run(['C:/Program Files/Git/bin/bash.exe',str(root/'reentry.sh')],capture_output=True,text=True,timeout=40)
                if fault:
                    self.assertNotIn(result.returncode,(0,10),result.stderr)
                    self.assertEqual((device/TARGETS[0]).read_bytes(),before)
                else:
                    self.assertEqual(result.returncode,10,result.stderr)
                    self.assertEqual((device/TARGETS[0]).read_bytes(),b'original 0')
                    self.assertFalse((device/TARGETS[1]).exists())
                    self.assertEqual((tx/'state').read_text().strip(),'rolled-back')
                self.assertTrue((tx/'backup/0').exists())

    def test_packaging_rebuilds_scripts_and_binds_metadata_and_payload(self):
        with tempfile.TemporaryDirectory(prefix='rx-package-binding-') as tmp:
            root=Path(tmp);archive=root/'payload.tar.gz'
            name='system/vendor/rockbox-zx300/firmware-checksums.sha256'
            verify='system/vendor/rockbox-zx300/firmware-verify.sh'
            content={verify:(ROOT/'installer/native/device-verify.sh').read_bytes().replace(b'\r\n',b'\n'),
                     'system/vendor/rockbox-zx300/launcher':b'checked fixture\n',
                     'contents/.astrapod-zx300/ca.pem':b'already installed asset\n'*10000}
            content[name]=''.join(self.m.sha(data)+'  /'+path+'\n' for path,data in sorted(content.items())).encode()
            rows=[dict(path=path,before=None,after=self.m.sha(data),size=len(data),mode=0o644) for path,data in content.items()]
            reused=next(f for f in rows if f['path'].endswith('/ca.pem'))
            reused['before']=reused['after']
            with tarfile.open(archive,'w:gz') as tar:
                for path,data in [('manifest.json',b'{}')]+[('payload/'+path,data) for path,data in content.items()]:
                    member=tarfile.TarInfo(path);member.size=len(data);member.mode=0o644
                    tar.addfile(member,io.BytesIO(data))
            package=root/'package'
            meta=self.m.build(self.profile(),archive,rows,package)
            self.assertEqual(self.m.verify_built_package(package),meta)
            self.assertEqual(meta['space_budget']['reused_files'],1)
            self.assertLess(meta['space_skip_bytes'],1024**3)
            self.assertNotIn('/ca.pem',(package/'engine.sh').read_text())
            self.assertIn('/ca.pem',(package/'update.sh').read_text())
            from sony_upg import unpack
            packed=unpack((package/'NW_WM_FW.UPG').read_bytes())
            spec=json.loads((package/'manifest.json').read_text())['archive']
            delta=b''.join(data[:row['size']] for data,row in zip(packed[4:],spec['chunks']))
            with tarfile.open(fileobj=io.BytesIO(delta)) as tar:
                self.assertNotIn('payload/'+reused['path'],tar.getnames())
            original=(package/'NW_WM_FW.UPG').read_bytes()
            for field,value in [('manifest_sha256','0'*64),('id','b'*16),('model_id','0x21000000'),
                                ('space_skip_bytes',1024**3),('stock_first_install',True)]:
                with self.subTest(field=field):
                    (package/'native-package.json').write_text(json.dumps({**meta,field:value}))
                    with self.assertRaises(ValueError):self.m.verify_built_package(package)
            for fault in ('omission','duplicate','wrong-path','stale-verifier'):
                with self.subTest(fault=fault):
                    changed=dict(content)
                    if fault=='omission':changed[name]=changed[name].splitlines(keepends=True)[0]
                    if fault=='duplicate':changed[name]+=changed[name].splitlines(keepends=True)[0]
                    if fault=='wrong-path':changed[name]=changed[name].replace(b'/launcher',b'/other-file')
                    if fault=='stale-verifier':
                        changed[verify]=b'#!/bin/sh\nexit 0\n'
                        changed[name]=''.join(self.m.sha(data)+'  /'+path+'\n' for path,data in sorted(changed.items()) if path!=name).encode()
                    bad_rows=[dict(path=path,before=None,after=self.m.sha(data),size=len(data),mode=0o644) for path,data in changed.items()]
                    bad_archive=root/(fault+'.tar.gz')
                    with tarfile.open(bad_archive,'w:gz') as tar:
                        for path,data in [('manifest.json',b'{}')]+[('payload/'+path,data) for path,data in changed.items()]:
                            member=tarfile.TarInfo(path);member.size=len(data);member.mode=0o644
                            tar.addfile(member,io.BytesIO(data))
                    with self.assertRaises(ValueError):self.m.validate_archive(bad_archive,bad_rows)
            from sony_upg import pack,unpack,HARD_MAX_SIZE
            entries=unpack(original,max_size=HARD_MAX_SIZE)
            for entry in (0,2,len(entries)-1):
                with self.subTest(entry=entry):
                    altered=list(entries);altered[entry]=b'foreign bytes'
                    raw=pack(altered,max_size=HARD_MAX_SIZE)
                    (package/'NW_WM_FW.UPG').write_bytes(raw)
                    (package/'native-package.json').write_text(json.dumps({**meta,'upg_sha256':self.m.sha(raw)}))
                    with self.assertRaises(ValueError):self.m.verify_built_package(package)


if __name__=='__main__':unittest.main()
