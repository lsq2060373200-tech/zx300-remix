"""Windows newline regressions and conservative pre-write continuation."""
from pathlib import Path
import argparse
import hashlib
import importlib.util
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import ExitStack
from unittest.mock import Mock, patch

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'installer'))
from first_install import recovery as r, transaction as t
from first_install.layout import WAMPY, APPCFG, QEGLFS
from device_text import write_lf
import setup_walkman_one as coordinator
import windows_backend as backend
import remix
cli=coordinator.full


class Device:
    prefix=['adb','-s','fixture']
    def __init__(self):
        self.files={};self.calls=[];self.pushes=[];self.present=False;self.reject_guard=False;self.space='9999999'
    def shell(self,cmd):
        self.calls.append(cmd)
        if cmd.startswith('if test -e '+r.STATE):return 'present' if self.present else 'absent'
        if cmd.startswith(r.B+' sha256sum '):
            names=shlex.split(cmd)[2:]
            return '\n\n'.join(r.sha(self.files[p])+'  '+p for p in names)
        if cmd.startswith(r.B+' df '):return self.space
        if cmd.startswith('B=') and self.reject_guard:raise ValueError('staged guard rejected')
        if cmd==r.B+' sh '+getattr(self,'stage','')+'/resume-install-lf.sh':
            self.present=True
            return 'ZXREMIX_INSTALL_COMPLETE_REBOOT_REQUIRED'
        return ''
    def push(self,source,dest):
        data=Path(source).read_bytes();self.pushes.append((dest,data));self.files[dest]=data
    def pull(self,source,dest):Path(dest).write_bytes(self.files[source])


class Recovery(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.addCleanup(self.tmp.cleanup);self.root=Path(self.tmp.name)
        self.bundle=self.root/'bundle.zip';self.bundle.write_bytes(b'validated fixture bundle')
        self.backup=self.root/'backup';self.backup.mkdir()
        (self.backup/'wampy').write_bytes(b'original-wampy')
        (self.backup/'appcfg').write_bytes(b'command: HgrmMediaPlayerApp\n')
        (self.backup/'qeglfs').write_bytes(b'original-qeglfs')
        self.model='0x23000004';self.tag='20261208-123524-dced3104';self.d=Device()
        self.d.files['/'+QEGLFS]=b'original-qeglfs'
        self.receipt={'schema':2,'transaction':self.tag,'model_id':self.model,'device_sha256':r.sha(b'fixture'),
            'bundle_sha256':r.file_sha(self.bundle),'backup':'/contents/ZX300-Remix-Backups/'+self.tag,
            'originals':{n:r.file_sha(self.backup/n) for n in ('wampy','appcfg','qeglfs')}}
        self.save_receipt()
        self.m={'files':{n:{'sha256':r.sha(b'payload'),'size':7,'mode':493} for n in ('system/vendor/rockbox-zx300/launcher',WAMPY)}}
        self.d.stage='/contents/.zx300-remix-stage-'+self.tag
        self.original=t.script(self.d.stage,self.receipt['backup'],self.m).encode().replace(b'\n',b'\r\n')
        self.d.files[self.d.stage+'/transaction.sh']=self.original
        for n in self.m['files']:self.d.files[self.d.stage+'/payload/'+n]=b'payload'
        self.check=Mock(return_value=self.model);self.storage=Mock();self.idle=Mock()
        self.stack=ExitStack();self.addCleanup(self.stack.close)
        self.stack.enter_context(patch.object(r,'inspect',return_value=self.m))
        self.stack.enter_context(patch.object(r,'WAMPY_SHA256',r.sha(b'original-wampy')))
        self.stack.enter_context(patch.object(r,'QEGLFS_WAMPY_SHA256',r.sha(b'original-qeglfs')))
        self.stack.enter_context(patch.object(r,'QEGLFS_STOCK_SHA256',r.sha(b'stock-qeglfs')))
    def save_receipt(self):
        (self.backup/'receipt.json').write_text(json.dumps(self.receipt),encoding='utf-8')
    def run_resume(self,apply=False):
        return r.resume(self.d,self.bundle,self.backup,apply,self.check,self.storage,self.idle)
    def test_preflight_reads_only_and_keeps_original_receipt(self):
        old=(self.backup/'receipt.json').read_bytes()
        self.assertEqual(self.run_resume(),'prewrite');self.assertFalse(self.d.pushes)
        self.assertEqual(old,(self.backup/'receipt.json').read_bytes());self.assertFalse((self.backup/'recovery-lf').exists())
        self.assertFalse(any(' sh ' in c for c in self.d.calls))
    def test_crlf_recovery_uploads_only_new_lf_script(self):
        with patch.object(r,'completed') as completed:self.assertEqual(self.run_resume(True),'installed')
        self.assertEqual(len(self.d.pushes),1)
        dest,data=self.d.pushes[0];self.assertTrue(dest.endswith('/resume-install-lf.sh'));self.assertNotIn(b'\r',data)
        self.assertTrue(data.startswith(b'#!/system/xbin/busybox sh\nset -eu\n'))
        self.assertEqual(self.d.files[self.d.stage+'/transaction.sh'],self.original)
        self.assertEqual((self.backup/'recovery-lf/failed-transaction.sh').read_bytes(),self.original)
        self.assertTrue((self.backup/'recovery-lf/verified.json').exists());completed.assert_called_once()
    def test_wrong_serial_model_bundle_and_backup_rejected_without_push(self):
        for key,value in [('device_sha256','0'*64),('model_id','0x23000006'),('bundle_sha256','0'*64),('backup','/tmp/other')]:
            old=self.receipt[key];self.receipt[key]=value;self.save_receipt()
            with self.assertRaises(ValueError):self.run_resume(True)
            self.receipt[key]=old
        self.save_receipt();(self.backup/'appcfg').write_bytes(b'changed')
        with self.assertRaises(ValueError):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_unknown_old_script_rejected(self):
        self.d.files[self.d.stage+'/transaction.sh']=b'echo unsafe'
        with self.assertRaisesRegex(ValueError,'original known'):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_published_pre_service_guard_script_still_resumes(self):
        from first_install.services import stop_wampy_script
        legacy=t.script(self.d.stage,self.receipt['backup'],self.m).replace(stop_wampy_script()+'\n','').encode()
        # Independently generated from the published v0.5.6 tag with this fixture.
        self.assertEqual(r.sha(legacy),'e38d3e607fd9e5801287d6772f5f233b6a9039ea9a01960a41f575014fd715cd')
        for data in (legacy,legacy.replace(b'\n',b'\r\n')):
            with self.subTest(crlf=b'\r' in data):
                self.d.files[self.d.stage+'/transaction.sh']=data
                self.assertEqual(self.run_resume(),'prewrite')
        self.d.files[self.d.stage+'/transaction.sh']=legacy.replace(b'set -eu',b'set +e')
        with self.assertRaisesRegex(ValueError,'original known'):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_payload_corruption_rejected(self):
        self.d.files[self.d.stage+'/payload/'+WAMPY]=b'changed'
        with self.assertRaisesRegex(ValueError,'changed'):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_guard_failure_and_low_space_rejected_without_push(self):
        self.d.reject_guard=True
        with self.assertRaises(ValueError):self.run_resume(True)
        self.d.reject_guard=False;self.d.space='0'
        with self.assertRaisesRegex(ValueError,'additional space'):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_partial_install_never_reexecuted(self):
        self.d.present=True
        with patch.object(r,'completed',side_effect=ValueError('incomplete state')):
            with self.assertRaises(ValueError):self.run_resume(True)
        self.assertFalse(self.d.pushes)
        self.check.assert_called_once_with(self.d,False)
    def test_lost_reply_complete_is_verified_without_second_script(self):
        self.d.present=True
        with patch.object(r,'completed') as completed:self.assertEqual(self.run_resume(True),'complete')
        completed.assert_called_once();self.assertFalse(self.d.pushes)
    def test_checksum_parser_rejects_nonempty_noise_duplicates_missing_wrong_hash(self):
        path='/fixture';expected={path:'a'*64};good='a'*64+'  '+path
        for response in (good+'\nwarning',good+'\n'+good,'','b'*64+'  '+path,good+'\n'+'a'*64+'  /foreign'):
            with patch.object(self.d,'shell',return_value=response):
                with self.assertRaises(ValueError):r.verify_files(self.d,expected)
        with patch.object(self.d,'shell',return_value='\r\n'+good+'\r\n \t\n'):r.verify_files(self.d,expected)
    def test_changed_recovery_evidence_not_overwritten(self):
        evidence=self.backup/'recovery-lf';evidence.mkdir();(evidence/'failed-transaction.sh').write_bytes(b'other evidence')
        with self.assertRaisesRegex(ValueError,'different contents'):self.run_resume(True)
        self.assertFalse(self.d.pushes)
    def test_completed_checks_all_components_and_originals(self):
        for n in self.m['files']:self.d.files['/'+n]=b'payload'
        for n in ('wampy','appcfg','qeglfs'):self.d.files[self.receipt['backup']+'/'+n]=(self.backup/n).read_bytes()
        self.d.files[r.STATE+'/receipt.json']=json.dumps(self.receipt).encode()
        self.d.files['/'+WAMPY+'.zx300-original']=b'original-wampy'
        self.d.files['/'+APPCFG]=b'command: ZX300NativeUI\n'
        self.d.files['/'+QEGLFS]=b'stock-qeglfs'
        shell=self.d.shell
        def response(cmd):
            if cmd=='cat '+r.STATE+'/backup':return self.receipt['backup']
            return shell(cmd)
        with patch.object(self.d,'shell',side_effect=response):
            r.completed(self.d,self.m,self.receipt,self.backup)
            self.d.files['/'+WAMPY]=b'corrupt'
            with self.assertRaises(ValueError):r.completed(self.d,self.m,self.receipt,self.backup)
    @unittest.skipIf(os.name=='nt','POSIX shell guard integration runs on Linux/macOS')
    def test_real_shell_guards_reject_extra_symlink_and_changed_entry(self):
        stage=self.root/'stage';stage.mkdir();payload=stage/'payload';payload.mkdir()
        entries=self.root/'entries';entries.mkdir()
        for n in ('wampy','appcfg','qeglfs'):shutil.copyfile(self.backup/n,entries/n)
        for n in self.m['files']:
            p=payload/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'payload')
        (stage/'receipt.json').write_bytes(json.dumps(self.receipt).encode())
        (stage/'payload.sha256').write_bytes(''.join(s['sha256']+'  payload/'+n+'\n' for n,s in self.m['files'].items()).encode())
        guard=r.guards(str(stage),self.receipt,self.m).replace('/'+WAMPY,str(entries/'wampy')).replace('/'+APPCFG,str(entries/'appcfg'))
        # Use a command dispatcher for BusyBox applets, preserving real shell/find/hash.
        bb=self.root/'bb';bb.write_text('#!/bin/sh\nexec "$@"\n');bb.chmod(0o755)
        # macOS has shasum rather than sha256sum on the default PATH.
        if not shutil.which('sha256sum'):self.skipTest('requires sha256sum (Linux CI)')
        command='set -eu\nB='+shlex.quote(str(bb))+'\nSTAGE='+shlex.quote(str(stage))+'\nSTATE='+shlex.quote(str(self.root/'state'))+'\nBACKUP='+shlex.quote(str(self.root/'remote-backup'))+'\n'+guard
        def run():return subprocess.run(['sh','-c',command],capture_output=True).returncode
        self.assertEqual(run(),0)
        extra=payload/'unlisted';extra.write_bytes(b'extra');self.assertNotEqual(run(),0);extra.unlink()
        extra.symlink_to(entries/'appcfg');self.assertNotEqual(run(),0);extra.unlink()
        (entries/'appcfg').write_bytes(b'changed');self.assertNotEqual(run(),0)


class ProductionWriters(unittest.TestCase):
    def test_lf_bytes_no_bom(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'x';write_lf(p,'#!/bin/sh\r\nset -eu\n# 中文\r')
            self.assertEqual(p.read_bytes(),'#!/bin/sh\nset -eu\n# 中文\n'.encode())
    def test_actual_install_and_rollback_push_lf_on_windows(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);bundle=root/'x.zip'
            import zipfile
            with zipfile.ZipFile(bundle,'w') as z:z.writestr('payload/'+WAMPY,b'payload')
            m={'files':{WAMPY:{'size':7,'mode':493,'sha256':r.sha(b'payload')}}}
            d=Device();d.files['/'+WAMPY]=b'wampy';d.files['/'+APPCFG]=b'command: HgrmMediaPlayerApp\n';d.files['/'+QEGLFS]=b'original-qeglfs'
            shell=d.shell
            def response(cmd):
                if cmd.startswith(r.B+' sh '):return 'ZXREMIX_INSTALL_COMPLETE_REBOOT_REQUIRED ZXREMIX_ROLLBACK_COMPLETE'
                if ' sha256sum /contents/ZX300-Remix-Backups/' in cmd:
                    name=cmd.split('/')[-1];return r.file_sha(root/'backup'/name)+'  '+cmd.split()[-1]
                return shell(cmd)
            with patch.object(cli,'inspect',return_value=m),patch.object(cli,'check',return_value='0x23000004'),patch.object(cli,'storage_ready'),patch.object(cli,'space'),patch.object(cli,'idle'),patch.object(d,'shell',side_effect=response):
                cli.install(d,bundle,root/'backup',True)
                cli.rollback(d,root/'backup',True)
            scripts=[data for path,data in d.pushes if path.endswith('.sh')]
            self.assertEqual(len(scripts),2)
            for data in scripts:
                self.assertNotIn(b'\r',data);self.assertTrue(data.startswith(b'#!/system/xbin/busybox sh\nset -eu\n'))
    def test_legacy_updater_uses_lf_for_script_and_checksum(self):
        d=Device()
        original=d.shell
        def response(cmd):
            if cmd.startswith(r.B+' sh '):return 'ZXREMIX_TRANSACTION_OK'
            return original(cmd)
        with patch.object(remix,'doctor'),patch.object(remix,'quiescent'),patch.object(d,'shell',side_effect=response):
            remix.install(d,{'fixture':b'payload'},True)
        files={p.rsplit('/',1)[-1]:data for p,data in d.pushes}
        for name in ('transaction.sh','SHA256SUMS'):self.assertNotIn(b'\r',files[name])
        for row in files['SHA256SUMS'].decode().splitlines():
            digest,name=row.split();self.assertEqual(digest,r.sha(files[name]))



class Coordinators(unittest.TestCase):
    def test_windows_adb_resume_failure_keeps_original_journal(self):
        self.adb_resume(fail=True)
    def test_windows_adb_resume_success_advances_only_after_verified(self):
        self.adb_resume(fail=False)
    def adb_resume(self,fail):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);bundle=root/'full.zip';bundle.write_bytes(b'bundle')
            device={'identity':'fixture','serial':'fixture','model_id':'0x23000004','mode':'adb'}
            state={'schema':1,'stage':'installing','device':device,'bundle_sha256':r.file_sha(bundle)}
            journal=root/'windows-session.json';backend.save(journal,state);before=journal.read_bytes()
            with patch.object(backend,'detect',return_value=device),patch.object(backend,'adb',return_value='adb'),patch.object(backend,'phase'),patch.object(backend.offline,'prepare_full',return_value=bundle),patch.object(coordinator.full,'FullDevice'),patch.object(coordinator.full,'resume_install',side_effect=ValueError('guard') if fail else None) as resume,patch.object(coordinator.full,'install') as fresh,patch.object(backend,'finish_adb') as finish,patch.object(backend,'prepare_adb_driver') as driver:
                if fail:
                    with self.assertRaises(ValueError):backend.install(root,{'confirmed':True},True)
                    self.assertEqual(journal.read_bytes(),before);finish.assert_not_called()
                else:
                    backend.install(root,{'confirmed':True},True)
                    self.assertEqual(json.loads(journal.read_text())['stage'],'installed');finish.assert_called_once()
                resume.assert_called_once();fresh.assert_not_called();driver.assert_not_called()
    def test_bootstrap_installing_reuses_transaction_without_firmware_trigger(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);bundle=root/'bundle.zip';bundle.write_bytes(b'full')
            boot=root/'bootstrap-backup/boot-before.img';boot.parent.mkdir();boot.write_bytes(b'\0'*(16*1024*1024))
            state={'schema':1,'base':'stock','stage':'installing','token':'a'*64,'model':'0x23000004','serial':'fixture','bundle_sha256':r.file_sha(bundle)}
            journal=root/'setup-state.json';coordinator.save(journal,state);before=journal.read_bytes()
            args=argparse.Namespace(work_dir=root,base='stock',core=None,adb='adb',apply=True)
            d=Device()
            def shell(cmd):
                if cmd.startswith('cat /contents/'):return 'a'*64
                if 'sha256sum' in cmd:return r.file_sha(boot)+'  boot-before.img'
                return ''
            d.shell=shell
            with patch.object(coordinator.sys,'platform','win32'),patch.object(coordinator.shutil,'which',return_value='adb'),patch.object(coordinator,'prepare_payload',return_value=bundle),patch.object(coordinator,'prepare') as prepare,patch.object(coordinator,'command') as trigger,patch.object(coordinator.full,'FullDevice',return_value=d),patch.object(coordinator.full,'check',return_value=state['model']),patch.object(coordinator.full,'resume_install',side_effect=ValueError('stop before writes')) as resume,patch.object(coordinator.full,'install') as fresh:
                with self.assertRaisesRegex(ValueError,'stop before writes'):coordinator.run(args)
                resume.assert_called_once();prepare.assert_not_called();trigger.assert_not_called();fresh.assert_not_called()
                self.assertEqual(journal.read_bytes(),before)

if __name__=='__main__':unittest.main()
