from pathlib import Path
import contextlib,hashlib,json,os,subprocess,sys,tempfile,unittest
from types import SimpleNamespace
from unittest.mock import Mock,patch
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'installer'))
import firmware as f
import maintenance as m
import windows_backend as w


def manifest(count=33):
    return {'files':{'system/vendor/rockbox-zx300/test'+str(n):{'sha256':'a'*64,'size':123} for n in range(count)}}


class Maintenance(unittest.TestCase):
    def test_official_hash_requires_sha256_and_preserves_other_baselines(self):
        self.assertTrue(f.accepted(f.ZX300_202_MD5,f.ZX300_202_SHA256))
        for sha in ('','a'*64):self.assertFalse(f.accepted(f.ZX300_202_MD5,sha))
        self.assertFalse(f.accepted(f.ZX300_202_MD5,f.ZX300_202_SHA256,base='walkman-one'))
        self.assertFalse(f.accepted('f96c52d789ba078d797f417921fa7412',original=True))
        self.assertTrue(f.accepted('609961954aed9d7e9fbbd9924be8018c',original=True))
        self.assertEqual(w.classify(player_md5=f.ZX300_202_MD5,player_sha256=f.ZX300_202_SHA256),'stock')
        self.assertEqual(w.classify(player_md5=f.ZX300_202_MD5),'unknown')

    def test_current_and_vendor_original_use_same_verified_player(self):
        for backup in (False,True):
            for sha in (f.ZX300_202_SHA256,'a'*64):
                d=Mock();p=f.PLAYER+('_vendor' if backup else '')
                d.shell.side_effect=[f.ZX300_202_MD5+'  '+p,sha+'  '+p]
                if sha==f.ZX300_202_SHA256:self.assertEqual(f.check_player(d,original=backup,backup=backup),f.ZX300_202_MD5)
                else:
                    with self.assertRaises(ValueError):f.check_player(d,backup=backup)
                self.assertEqual(d.shell.call_count,2);d.push.assert_not_called()

    def test_adb_detection_reads_sha_only_for_new_official_hash(self):
        for sha,base in [(f.ZX300_202_SHA256,'stock'),('a'*64,'unknown')]:
            d=Mock();d.shell.side_effect=['icx_pm_helper.icx_modelid=0x23000004','0','/system/vendor/rockbox-zx300',f.ZX300_202_MD5+' app',sha+' app']
            with patch.object(w.shared.full,'FullDevice',return_value=d):
                value=w.read_adb('private-serial');self.assertEqual(value['base_firmware'],base);self.assertEqual(value['kind'],'installed')

    def test_complete_batched_payload_never_writes(self):
        data=manifest();d=Mock()
        def shell(command):
            self.assertNotIn('>',command)
            paths=command.split(';')[0].split()[3:]
            return '\n'.join('a'*64+'  '+p for p in paths)
        d.shell.side_effect=shell
        result=m.compare_payload(d,data,Mock())
        self.assertTrue(result['complete']);self.assertEqual(result['matched'],33);self.assertEqual(d.shell.call_count,3)
        d.push.assert_not_called();d.pull.assert_not_called()

    def test_reported_sixteen_hashes_with_fifteen_empty_lines(self):
        data=manifest(16);d=Mock()
        rows=['a'*64+'  /'+n for n in sorted(data['files'])]
        response='\n\n'.join(rows)
        self.assertEqual(len(response.splitlines()),31)
        d.shell.return_value=response
        result=m.compare_payload(d,data,Mock())
        self.assertTrue(result['complete']);self.assertEqual(result['matched'],16)
        d.push.assert_not_called();d.pull.assert_not_called()

    def test_legacy_adb_line_endings_through_full_device_wrapper(self):
        data=manifest(33)
        for separator in ('\n','\r\n','\r\r\n','\n \t\n'):
            with self.subTest(separator=repr(separator)):
                d=w.shared.full.FullDevice('fixture','adb')
                def response(args,**kwargs):
                    command=args[-1];paths=command.split(';')[0].split()[4:]
                    rows=['a'*64+'  '+p for p in paths]
                    raw=separator+separator.join(rows)+separator+'__ZXREMIX_RC_0__'+separator
                    return subprocess.CompletedProcess(args,0,raw,'')
                with patch.object(w.shared.full.subprocess,'run',side_effect=response) as run:
                    result=m.compare_payload(d,data,Mock())
                    self.assertTrue(result['complete']);self.assertEqual(result['matched'],33)
                    self.assertEqual(run.call_count,3)
                    for call in run.call_args_list:self.assertEqual(call.args[0][3],'shell')

    def test_blank_lines_never_hide_bad_nonempty_records(self):
        data=manifest(2);a,b=sorted(data['files']);valid='a'*64+'  /'+a
        bad_rows=[valid, 'a'*64+'  /system/vendor/rockbox-zx300/extra', 'g'*64+'  /'+b,
                  'a'*63+'  /'+b, 'a'*64+'  /'+b+' extra', 'adb: diagnostic message']
        for bad in bad_rows:
            d=Mock();d.shell.return_value='\n'+valid+'\n \t\n'+bad+'\n'
            result=m.compare_payload(d,data,Mock())
            self.assertFalse(result['complete']);self.assertEqual(result['unchecked'],[a,b])
        d=Mock();d.shell.return_value='\n \t\r\n'
        self.assertFalse(m.compare_payload(d,data,Mock())['complete'])

    def test_missing_and_changed_records_remain_failures_with_blank_lines(self):
        data=manifest(3);a,b,c=sorted(data['files']);d=Mock()
        d.shell.return_value='a'*64+'  /'+a+'\n\nMISSING /'+b+'\n\n'+'b'*64+'  /'+c
        r=m.compare_payload(d,data,Mock())
        self.assertEqual(r['matched'],1);self.assertEqual(r['missing'],[b]);self.assertEqual(r['different'],[c]);self.assertFalse(r['complete'])

    def test_later_transport_failure_keeps_only_previously_verified_batches(self):
        data=manifest(33);names=sorted(data['files']);d=Mock()
        d.shell.side_effect=['\n\n'.join('a'*64+'  /'+n for n in names[:16]),subprocess.TimeoutExpired('adb',120)]
        r=m.compare_payload(d,data,Mock())
        self.assertEqual(r['matched'],16);self.assertEqual(r['unchecked'],names[16:]);self.assertFalse(r['complete'])

    def test_missing_changed_partial_and_disconnected_are_not_success(self):
        names=sorted(manifest(3)['files']);paths=['/'+n for n in names]
        cases=[('MISSING '+paths[0]+'\n'+'b'*64+' '+paths[1]+'\n'+'a'*64+' '+paths[2],1,0),
               ('a'*64+' '+paths[0],0,3),
               ('\n'.join('a'*64+' '+paths[0] for _ in range(3)),0,3),
               (subprocess.TimeoutExpired('adb',120),0,3)]
        for output,matched,unchecked in cases:
            d=Mock()
            if isinstance(output,Exception):d.shell.side_effect=output
            else:d.shell.return_value=output
            result=m.compare_payload(d,manifest(3),Mock())
            self.assertFalse(result['complete']);self.assertEqual(result['matched'],matched);self.assertEqual(len(result['unchecked']),unchecked)

    def test_incomplete_audit_saves_report_before_failing(self):
        value={'mode':'adb','kind':'installed','serial':'fixture','model':'ZX300','model_id':'0x23000004','base_firmware':'stock'}
        dev=Mock();dev.shell.return_value='/tmp/zx300-launcher.pid'
        payload={'expected':912,'matched':16,'missing':[],'different':[],'unchecked':['system/vendor/rockbox-zx300/fixture'],'complete':False}
        with tempfile.TemporaryDirectory() as tmp,contextlib.ExitStack() as stack:
            for obj,name,result in [(w,'detect',value),(w,'show_device',None),(w,'phase',None),(w,'event',None),
                (w.shared.full,'FullDevice',dev),(w.shared.full,'check',None),
                (m,'bundled_manifest',({'files':{}},'a'*64)),(m,'compare_payload',payload),
                (m,'backup_report',{'system_region':'verified-current-device'}),(m,'rollback_preflight',{'passed':True,'reason':'ok'}),
                (m,'file_digest',None),(m,'space_report',{})]:stack.enter_context(patch.object(obj,name,return_value=result))
            root=Path(tmp)
            with self.assertRaises(w.AuditIncomplete):w.check_existing(root)
            report=json.loads((root/'existing-remix-check.json').read_text(encoding='utf-8'))
            self.assertFalse(report['payload']['complete']);self.assertEqual(report['payload']['matched'],16)
            self.assertTrue(report['read_only']);self.assertTrue((root/'existing-remix-check.txt').is_file())
            dev.push.assert_not_called();dev.pull.assert_not_called()

    def test_cli_partial_audit_has_distinct_nonzero_exit(self):
        import bundled_entry
        with tempfile.TemporaryDirectory() as tmp:
            request=Path(tmp)/'request.json';request.write_text('{"action":"inspect-existing"}',encoding='utf-8')
            with patch.object(w.argparse.ArgumentParser,'parse_args',return_value=SimpleNamespace(request=request)),patch.object(bundled_entry,'verify'),patch.object(w,'phase'),patch.object(w,'event') as event,patch.object(w,'run',side_effect=w.AuditIncomplete('fixture')):
                with self.assertRaises(SystemExit) as exit:w.main()
                self.assertEqual(exit.exception.code,2)
                event.assert_called_once();self.assertEqual(event.call_args.args[0],'audit-incomplete')

    def test_invalid_manifest_cannot_become_a_shell_command(self):
        for path in ('system/vendor/rockbox-zx300/a;reboot','contents/../../system/a','data/private-cookie'):
            d=Mock()
            with self.assertRaises(ValueError):m.compare_payload(d,{'files':{path:{'sha256':'a'*64}}},Mock())
            d.shell.assert_not_called()

    def test_existing_inspection_uses_actual_space_not_two_gb_gate(self):
        d=Mock();d.shell.return_value=str(int(1.64*1024**2))
        with patch.object(m.shared.full,'required_space',return_value={'/system':95362350,'/contents':1700856412}):
            r=m.space_report(d,manifest())
            self.assertTrue(r['/contents']['fresh_install_space_sufficient']);self.assertFalse(r['maintenance_blocked_by_space'])

    def test_custom_records_are_not_authorization_or_resume_input(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect') as detect:
            root=Path(tmp);(root/'force-state.json').write_text('{"system_region_backup_skipped_by_user":true,"cookie":"private"}')
            (root/'setup-state.json').write_text('{}')
            r=m.transaction_report(root);self.assertFalse(r['automatic_resume_supported']);self.assertFalse(r['nonstandard_records_executed'])
            for resume in (False,True):
                with self.assertRaises(ValueError):w.install(root,{'confirmed':True},resume)
            detect.assert_not_called()

    def test_entry_preflight_does_not_require_a_fake_official_journal(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(m.shared.full,'rollback') as rollback:
            root=Path(tmp);(root/'remix-backup').mkdir();(root/'remix-backup/receipt.json').write_text('{}')
            (root/'force-state.json').write_text('do not read or execute')
            d=Mock();result=m.rollback_preflight(root,d)
            self.assertTrue(result['passed']);rollback.assert_called_once_with(d,root/'remix-backup',False)
            self.assertFalse((root/'setup-state.json').exists())

    def test_boot_checksum_is_never_a_system_image_receipt(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);p=root/'bootstrap-backup/boot-before.img';p.parent.mkdir();p.write_bytes(b'\0'*1024**2)
            (p.parent/'SHA256SUMS').write_text(m.file_sha(p)+'  boot-before.img\n')
            (root/'force-state.json').write_text('{"system_region_backup_skipped_by_user":true}')
            r=m.backup_report(root,{'serial':'private','identity':'same','model_id':'0x23000004'})
            self.assertEqual(r['system_region'],'not-found');self.assertEqual(r['boot'],'local-checksum-matched-not-factory-image')
            (root/'system-backup.json').write_text('{"stage":"verified"}')
            self.assertEqual(m.backup_report(root,{})['system_region'],'present-unverified')

    def test_rollback_button_is_read_only(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect',return_value={'mode':'adb','serial':'fixture','kind':'installed'}),patch.object(w,'show_device'),patch.object(w,'phase'),patch.object(w.shared.full,'FullDevice'),patch.object(w.maintenance,'rollback_preflight',return_value={'passed':True,'reason':'ok'}) as preflight:
            root=Path(tmp);w.rollback_check(root);self.assertTrue(json.loads((root/'rollback-preflight.json').read_text())['read_only']);preflight.assert_called_once()

    @unittest.skipIf(os.name=='nt','recovery shell exercised on POSIX')
    def test_actual_recovery_hash_guard_accepts_official_rejects_other(self):
        source=(ROOT/'installer/bootstrap/run-stock.sh').read_text()
        guard=source[source.index('case "$player_md5"'):source.index('\numount /system\ntest')]
        # Exercise the actual production guard without mounts or device access.
        for md5,sha,success in [(f.ZX300_202_MD5,f.ZX300_202_SHA256,True),(f.ZX300_202_MD5,'a'*64,False),('0'*32,f.ZX300_202_SHA256,False)]:
            script='set -eu\numount() { :; }\nbb() { if [ "$1" = sha256sum ]; then echo "$FIXTURE_SHA  app"; else command "$@"; fi; }\nB=bb\n'+guard
            r=subprocess.run(['sh','-c',script],env=dict(os.environ,player_md5=md5,FIXTURE_SHA=sha),capture_output=True,text=True)
            self.assertEqual(r.returncode==0,success,r.stderr)

if __name__=='__main__':unittest.main()
