from pathlib import Path
import io
import json
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch, Mock
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'installer'))
import windows_backend as w


class WindowsGUI(unittest.TestCase):
    def test_firmware_evidence_not_folder_guess(self):
        self.assertEqual(w.classify(), 'unknown')
        self.assertEqual(w.classify(revision='1.02'), 'unknown')
        self.assertEqual(w.classify(revision='2.02'), 'stock-candidate')
        self.assertEqual(w.classify(cfw=True, revision='2.02'), 'walkman-one-markers')
        self.assertEqual(w.classify(player_md5=next(iter(w.W1_PLAYER))), 'walkman-one')
        self.assertEqual(w.classify(stock_marker=True, player_md5='609961954aed9d7e9fbbd9924be8018c'), 'walkman-one')
        self.assertEqual(w.classify(player_md5='609961954aed9d7e9fbbd9924be8018c',wampy=True), 'wampy-ready')
        self.assertEqual(w.classify(remix=True,stock_marker=True),'installed')

    def test_candidate_requires_confirmation_and_w1_cannot_override(self):
        for kind in ('unknown','walkman-one','walkman-one-markers','installed','disconnected'):
            with self.assertRaises(ValueError):w.ensure_stock({'kind':kind},True)
        with self.assertRaises(ValueError):w.ensure_stock({'kind':'stock-candidate'},False)
        w.ensure_stock({'kind':'stock-candidate'},True)
        w.ensure_stock({'kind':'stock'},False)

    def test_manual_stock_override_is_limited_to_identified_storage(self):
        d={'kind':'unknown','mode':'storage','identity':'fixture','model_id':'0x23000004'}
        with patch.object(w,'event'):
            w.ensure_stock(d,True,True)
        for changed in [dict(d,mode='adb'),dict(d,model_id='0x21000001'),dict(d,identity=''),dict(d,kind='walkman-one'),dict(d,kind='walkman-one-markers'),dict(d,kind='installed')]:
            with self.assertRaises(ValueError):w.ensure_stock(changed,True,True)
        with self.assertRaises(ValueError):w.ensure_stock(d,False,True)
        with self.assertRaises(ValueError):w.ensure_stock(d,True,False)

    def test_usb_revision_parser_keeps_transport_version_separate(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'tool',return_value='scsi'),patch.object(w.shared,'model',return_value='0x23000004'),patch.object(w.shared,'usb_serial',return_value='fixture'):
            for raw,expected,kind in [('Product revision: \r\nProduct sub revision: 0100\r\n','','unknown'),('  Product revision: 0100\r\n','0100','unknown'),('\x1b[32mProduct revision: 2.02\x1b[0m\r\n','2.02','stock-candidate')]:
                with patch.object(w,'cmd',return_value=raw):
                    d=w.read_volume(Path(tmp));self.assertEqual(d['revision'],expected);self.assertEqual(d['kind'],kind)
            with patch.object(w,'cmd',side_effect=ValueError('unsupported inquiry')):
                d=w.read_volume(Path(tmp));self.assertEqual(d['kind'],'unknown');self.assertEqual(d['identity'],'fixture')

    def test_skip_requires_explicit_ack_before_device_access(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect') as detect:
            with self.assertRaises(ValueError):w.install(Path(tmp),{'confirmed':True,'skip_system_backup':True})
            detect.assert_not_called()
        self.assertFalse(w.backup_policy({}))
        self.assertTrue(w.backup_policy({'skip_system_backup':True,'skip_backup_ack':True}))

    def test_skip_and_manual_override_do_not_create_fake_backup(self):
        d={'kind':'unknown','mode':'storage','identity':'fixture','model_id':'0x23000004','drive':'E:'}
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect',return_value=d),patch.object(w,'show_device'),patch.object(w,'phase'),patch.object(w,'event'),patch.object(w,'backup') as backup,patch.object(w,'validate_backup') as validate,patch.object(w,'prepare_adb_driver') as driver,patch.object(w.shared,'run') as run:
            root=Path(tmp)
            w.install(root,{'confirmed':True,'stock_confirmed':True,'force_stock':True,'skip_system_backup':True,'skip_backup_ack':True})
            backup.assert_not_called();validate.assert_not_called();driver.assert_called_once()
            a=run.call_args.args[0];self.assertIsNone(a.stock_backup);self.assertTrue(a.skip_system_backup);self.assertTrue(a.manual_stock_override);self.assertEqual(a.base,'stock')
            self.assertFalse((root/'system-backup.json').exists())

    def test_event_protocol_preserves_firmware_class(self):
        stream=io.StringIO()
        with patch.object(w,'STREAM',stream):w.show_device({'kind':'stock','model':'ZX300'})
        d=json.loads(stream.getvalue());self.assertEqual(d['kind'],'device');self.assertEqual(d['firmware'],'stock')

    def test_events_survive_windows_non_utf8_console(self):
        raw=io.BytesIO();stream=io.TextIOWrapper(raw,encoding='cp1252')
        with patch.object(w,'STREAM',stream):w.phase('已识别 ZX300',.2,'检查已有安装')
        message=json.loads(raw.getvalue().decode('ascii'))
        self.assertEqual(message['title'],'已识别 ZX300');self.assertEqual(message['detail'],'检查已有安装')

    def test_multiple_adb_devices_never_read_or_write(self):
        with patch.object(w,'cmd',return_value='List of devices attached\na\tdevice\nb\tdevice\n'),patch.object(w,'volumes') as volumes,patch.object(w,'read_adb') as adb:
            with self.assertRaises(ValueError):w.detect()
            volumes.assert_not_called();adb.assert_not_called()

    def test_dual_mode_uses_validated_adb_without_touching_storage(self):
        d={'mode':'adb','kind':'installed','model_id':'0x23000004','identity':'fixture','serial':'fixture'}
        with patch.object(w,'cmd',return_value='List of devices attached\na\tdevice\n'),patch.object(w,'volumes',return_value=[Path('E:'),Path('F:')]),patch.object(w,'read_adb',return_value=d) as adb,patch.object(w,'read_volume') as storage:
            got=w.detect();self.assertEqual(got['mode'],'adb');self.assertTrue(got['storage_volumes_present'])
            adb.assert_called_once_with('a');storage.assert_not_called()
            self.assertNotIn('drive',got)

    def test_wrong_adb_model_is_not_silently_replaced_by_storage(self):
        with patch.object(w,'cmd',return_value='a\tdevice\n'),patch.object(w,'read_adb',side_effect=ValueError('wrong model')),patch.object(w,'read_volume') as volume:
            with self.assertRaises(ValueError):w.detect()
            volume.assert_not_called()

    def test_unavailable_adb_can_detect_verified_storage(self):
        d={'mode':'storage','kind':'unknown','identity':'fixture','model_id':'0x23000004'}
        for response in ('List of devices attached\na\toffline\n',OSError('adb failed')):
            options={'side_effect':response} if isinstance(response,Exception) else {'return_value':response}
            with patch.object(w,'cmd',**options),patch.object(w,'volumes',return_value=[Path('E:')]),patch.object(w,'read_volume',return_value=dict(d)):
                got=w.detect();self.assertEqual(got['mode'],'storage');self.assertTrue(got['connection_note'])

    def test_unrelated_music_folder_not_counted_as_zx300(self):
        d={'mode':'storage','kind':'unknown','identity':'fixture','model_id':'0x23000004'}
        with patch.object(w,'cmd',return_value='List of devices attached\n'),patch.object(w,'volumes',return_value=[Path('E:'),Path('F:')]),patch.object(w,'read_volume',side_effect=[ValueError('not Sony'),d]):
            self.assertEqual(w.detect()['identity'],'fixture')
        with patch.object(w,'cmd',return_value='List of devices attached\n'),patch.object(w,'volumes',return_value=[Path('E:'),Path('F:')]),patch.object(w,'read_volume',return_value=d):
            with self.assertRaises(ValueError):w.detect()

    def test_legacy_and_partial_remix_are_never_stock(self):
        for markers,state in [('/system/vendor/rockbox-zx300','legacy'),('/data/zx300-remix-first','incomplete'),('/data/zx300-remix-first\n/data/zx300-remix-first/complete','managed'),('/data/zx300-remix-first\n/data/zx300-remix-first/rolled-back','rolled-back')]:
            dev=Mock();dev.shell.side_effect=['icx_pm_helper.icx_modelid=0x23000004','0',markers,'609961954aed9d7e9fbbd9924be8018c'+' app']
            with patch.object(w.shared.full,'FullDevice',return_value=dev):
                got=w.read_adb('fixture');self.assertEqual(got['kind'],'installed');self.assertEqual(got['install_state'],state)

    def test_existing_inspection_needs_no_receipt_and_is_read_only(self):
        d={'mode':'adb','kind':'installed','serial':'fixture','model':'ZX300','model_id':'0x23000004','identity':'fixture','install_state':'legacy','base_firmware':'stock'}
        dev=Mock();dev.shell.return_value='/tmp/zx300-launcher.pid'
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect',return_value=d),patch.object(w,'show_device'),patch.object(w.shared.full,'FullDevice',return_value=dev),patch.object(w.shared.full,'check'),patch.object(w.shared,'wait_activation') as wait,patch.object(w.maintenance,'bundled_manifest',return_value=({'files':{}},'a'*64)),patch.object(w.maintenance,'compare_payload',return_value={'complete':True,'matched':912,'expected':912}),patch.object(w.maintenance,'backup_report',return_value={'system_region':'verified-current-device'}),patch.object(w.maintenance,'rollback_preflight',return_value={'passed':True,'reason':'ok'}),patch.object(w.maintenance,'file_digest',return_value=None),patch.object(w.maintenance,'space_report',return_value={}):
            root=Path(tmp);w.check_existing(root)
            report=json.loads((root/'existing-remix-check.json').read_text(encoding='utf-8'));self.assertTrue(report['read_only']);self.assertEqual(report['findings'],[])
            self.assertEqual(report['install_state'],'legacy');wait.assert_not_called();dev.push.assert_not_called()
            self.assertIn('本次未安装、修复、回退或重启播放器。',(root/'existing-remix-check.txt').read_text(encoding='utf-8-sig'))
            for call in dev.shell.call_args_list:
                for mutation in ('reboot','rm ','cp ','kill -9','mount '):self.assertNotIn(mutation,call.args[0])

    def test_storage_export_blocks_adb_writes(self):
        for config,mounts in [('msc','/dev/block/x /contents vfat rw 0 0'),('adb,msc','/dev/block/x /contents vfat rw 0 0'),('adb',''),('adb','tmpfs /contents tmpfs rw 0 0'),('adb','/dev/block/x /contents vfat ro 0 0')]:
            dev=Mock();dev.shell.side_effect=[config,mounts]
            with self.assertRaises(ValueError):w.shared.full.storage_ready(dev)
        dev=Mock();dev.shell.side_effect=['adb','/dev/block/x /contents vfat rw,nosuid 0 0']
        w.shared.full.storage_ready(dev)

    def test_exported_storage_stops_install_and_rollback_before_writes(self):
        for action in ('install','rollback'):
            dev=Mock();dev.shell.side_effect=['msc']
            with tempfile.TemporaryDirectory() as tmp,patch.object(w.shared.full,'inspect',return_value={}),patch.object(w.shared.full,'check',return_value='0x23000004'),patch.object(w.shared.full,'space') as space:
                root=Path(tmp)/'new-backup'
                with self.assertRaises(ValueError):
                    if action=='install':w.shared.full.install(dev,Path('fixture.zip'),root,True)
                    else:w.shared.full.rollback(dev,root,True)
                self.assertFalse(root.exists());space.assert_not_called();dev.push.assert_not_called();dev.pull.assert_not_called()

    def test_backup_command_only_reads(self):
        args=w.backup_command({'flash_tool.exe':Path('flash_tool.exe'),'DA.bin':Path('DA.bin')},Path('中文 & backup.bin'))
        self.assertIn('-D',args);self.assertNotIn('-F',args);self.assertEqual(args[-1],'中文 & backup.bin')
        self.assertEqual(args[args.index('-l')+1],str(w.BACKUP_BYTES))

    def test_backup_receipt_binds_identity_length_and_digest(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'phase'):
            root=Path(tmp);p=root/'image';p.write_bytes(b'fixture')
            d={'identity':'same','model_id':'0x23000004'}
            r={'stage':'verified','device':d,'path':str(p),'sha256':w.file_sha(p)};w.save(root/'system-backup.json',r)
            with patch.object(w,'BACKUP_BYTES',7):
                self.assertEqual(w.validate_backup(root,d),root)
                with self.assertRaises(ValueError):w.validate_backup(root,dict(d,identity='other'))
                p.write_bytes(b'changed')
                with self.assertRaises(ValueError):w.validate_backup(root,d)
            with self.assertRaises(ValueError):w.validate_backup(root,d)

    def test_backup_failure_prevents_any_bootstrap_write(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'detect',return_value={'kind':'stock'}),patch.object(w,'show_device'),patch.object(w,'backup',side_effect=ValueError('failed')),patch.object(w.shared,'run') as run:
            with self.assertRaises(ValueError):w.install(Path(tmp),{'confirmed':True,'driver_consent':True})
            run.assert_not_called()

    def test_completed_backup_reconnect_does_not_read_again(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'phase'),patch.object(w,'BACKUP_BYTES',7),patch.object(w,'backup_tools') as tools:
            root=Path(tmp);p=root/'image';p.write_bytes(b'fixture')
            d={'kind':'stock','identity':'same','model_id':'0x23000004'}
            w.save(root/'system-backup.json',{'stage':'awaiting-device','device':d,'path':str(p),'sha256':w.file_sha(p)})
            self.assertEqual(w.backup(root,d,True),d)
            tools.assert_not_called();self.assertEqual(w.backup_receipt(root)['stage'],'verified')

    def test_adb_driver_targets_only_adb_id(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w,'phase'),patch.object(w,'backup_tools',return_value={'wdi-simple.exe':Path('wdi.exe')}),patch.object(w,'cmd',return_value=''),patch.object(w.subprocess,'run') as run:
            run.return_value.returncode=0
            w.prepare_adb_driver(Path(tmp))
            args=run.call_args.args[0]
            self.assertEqual(args[args.index('--vid')+1],'0x054C')
            self.assertEqual(args[args.index('--pid')+1],'0x0B8B')
            self.assertNotIn('--iid',args)

    def test_old_w1_transaction_cannot_be_reused_for_stock(self):
        with tempfile.TemporaryDirectory() as tmp,patch.object(w.shared,'run') as run:
            root=Path(tmp);w.save(root/'setup-state.json',{'schema':1,'stage':'waiting-adb','token':'a'*64,'model':'0x23000004'})
            with self.assertRaises(ValueError):w.install(root,{'confirmed':True},True)
            run.assert_not_called()

    def test_stock_overlay_uses_stock_guard_and_pinned_upg(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'userdata.tar.gz';w.shared.overlay(p,'stock')
            with tarfile.open(p) as t:
                script=t.extractfile('run.sh').read().decode()
                self.assertIn('test ! -f /opt2/stock/conf_bk',script)
                self.assertIn(w.shared.STOCK_UPG_SHA,script)
                self.assertNotIn(w.shared.UPG_SHA,script)
                self.assertLess(script.index('player_md5='),script.index('/bin/sh ./run.sh'))
                for digest in w.STOCK_PLAYER:self.assertEqual(len(digest),32);self.assertIn(digest,script)

    def test_driver_assets_locked_and_manifest_requires_admin(self):
        lock=json.loads((ROOT/'installer/windows/backup.lock.json').read_text())
        self.assertEqual(set(lock['members']),{'flash_tool.exe','DA.bin','wdi-simple.exe'})
        self.assertEqual(lock['scope_bytes'],w.BACKUP_BYTES)
        self.assertIn('requireAdministrator',(ROOT/'installer/windows/ZX300Installer.manifest').read_text())

if __name__=='__main__':unittest.main()
