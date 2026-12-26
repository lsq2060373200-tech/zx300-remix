import hashlib
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/'tools'), str(ROOT/'installer')]
TARGETS = ['system/vendor/rockbox-zx300/launcher',
           'contents/.astrapod-zx300/ca.pem',
           'system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg']


def sha(b): return hashlib.sha256(b).hexdigest()
def unix(p): return '/'+p.as_posix()[0].lower()+p.as_posix()[2:]


class StandaloneTransaction(unittest.TestCase):
    def setUp(self):
        path = ROOT/'tools/standalone_transaction.py'
        self.assertTrue(path.exists(), 'Standalone file transaction is missing')
        spec = importlib.util.spec_from_file_location('standalone_transaction', path)
        self.m = importlib.util.module_from_spec(spec); spec.loader.exec_module(self.m)

    def prepare(self, root):
        tx = root/'tx'; (tx/'new').mkdir(parents=True)
        system = root/'device'; system.mkdir()
        rows = []
        for i, p in enumerate(TARGETS):
            before = b'original '+str(i).encode() if i != 1 else None
            after = b'new '+str(i).encode()
            if before:
                d = system/p; d.parent.mkdir(parents=True, exist_ok=True); d.write_bytes(before)
            d = tx/'new'/p; d.parent.mkdir(parents=True, exist_ok=True); d.write_bytes(after)
            rows.append(dict(path=p, before=sha(before) if before else None,
                             after=sha(after), size=len(after), mode=0o755 if i == 0 else 0o644))
        (root/'bb').write_text('#!/bin/sh\nexec "$@"\n', newline='\n')
        return tx, system, rows

    def execute(self, root, rows, **options):
        code = self.m.script(rows, root=unix(root/'device'), transaction=unix(root/'tx'), **options)
        code = code.replace('B=/xbin/busybox', 'B="'+unix(root/'bb')+'"')
        # Git Bash has no flock. Kernel flock is exercised separately on the player.
        code = code.replace('$B flock -n 9', 'true # isolated fixture has no concurrent processes')
        p = root/'run.sh'; p.write_text(code, newline='\n')
        return subprocess.run(['C:/Program Files/Git/bin/bash.exe', p.as_posix()],
                              capture_output=True, text=True, timeout=40)

    def test_install_replay_verify_and_explicit_rollback(self):
        with tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
            root = Path(t); tx, device, rows = self.prepare(root)
            first = self.execute(root, rows)
            self.assertEqual(first.returncode, 0, first.stderr)
            self.assertEqual((tx/'state').read_text().strip(), 'committed')
            self.assertEqual((tx/'backup/0').read_bytes(), b'original 0')
            events = (tx/'events').read_bytes()
            self.assertEqual(self.execute(root, rows).returncode, 0)
            self.assertEqual((tx/'events').read_bytes(), events)
            result = self.execute(root, rows, rollback=True)
            self.assertEqual(result.returncode, 10, result.stderr)
            self.assertEqual((device/TARGETS[0]).read_bytes(), b'original 0')
            self.assertFalse((device/TARGETS[1]).exists())
            self.assertEqual((device/TARGETS[2]).read_bytes(), b'original 2')

    def test_empty_owned_placeholder_is_hashed_and_restorable(self):
        with tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
            root=Path(t);tx,device,rows=self.prepare(root)
            rows[0].update(size=0,after=sha(b''))
            try:self.m.validate(rows)
            except ValueError:self.fail('Authenticated empty payload must be accepted')
            (tx/'new'/TARGETS[0]).write_bytes(b'')
            result=self.execute(root,rows)
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertEqual((device/TARGETS[0]).read_bytes(),b'')
            result=self.execute(root,rows,rollback=True)
            self.assertEqual(result.returncode,10,result.stderr)
            self.assertEqual((device/TARGETS[0]).read_bytes(),b'original 0')

    def test_bad_payload_and_unknown_transaction_do_not_write(self):
        for fault in ('payload', 'state', 'existing-new', 'changed-original'):
            with self.subTest(fault=fault), tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
                root = Path(t); tx, device, rows = self.prepare(root)
                if fault == 'payload': (tx/'new'/TARGETS[0]).write_bytes(b'corrupt')
                if fault == 'state': (tx/'state').write_text('unrecognized\n')
                if fault == 'existing-new':
                    f=device/TARGETS[1]; f.parent.mkdir(parents=True); f.write_bytes(b'foreign')
                if fault == 'changed-original': (device/TARGETS[0]).write_bytes(b'foreign')
                original = (device/TARGETS[0]).read_bytes()
                result = self.execute(root, rows)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((device/TARGETS[0]).read_bytes(), original)
                self.assertFalse((tx/'backup').exists())

    def test_interruption_recovers_old_files_without_forward_replay(self):
        for point in ('prepared', 'write-0', 'write-1', 'write-2'):
            with self.subTest(point=point), tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
                root = Path(t); tx, device, rows = self.prepare(root)
                failed = self.execute(root, rows, checkpoint=point)
                self.assertNotEqual(failed.returncode, 0)
                result = self.execute(root, rows)
                self.assertEqual(result.returncode, 10, result.stderr)
                self.assertEqual((tx/'state').read_text().strip(), 'rolled-back')
                self.assertEqual((device/TARGETS[0]).read_bytes(), b'original 0')
                self.assertFalse((device/TARGETS[1]).exists())

    def test_corrupt_backup_blocks_rollback_before_any_write(self):
        with tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
            root = Path(t); tx, device, rows = self.prepare(root)
            self.assertNotEqual(self.execute(root, rows, checkpoint='write-0').returncode, 0)
            (tx/'backup/2').write_bytes(b'corrupt backup')
            result = self.execute(root, rows)
            self.assertNotEqual(result.returncode, 10)
            self.assertEqual((device/TARGETS[0]).read_bytes(), b'new 0')
            self.assertEqual((tx/'state').read_text().strip(), 'writing')

    def test_partial_copy_is_preserved_and_valid_backups_restore(self):
        import json
        for phase in ('writing','rolling-back'):
            with self.subTest(phase=phase),tempfile.TemporaryDirectory(prefix='rx-fixture-') as t:
                root=Path(t);tx,device,rows=self.prepare(root)
                self.assertEqual(self.execute(root,rows,checkpoint='write-0').returncode,97)
                (tx/'state').write_text(phase+'\n',newline='\n')
                suffix='.rx-'+sha(json.dumps(rows,sort_keys=True).encode())[:12]
                temporary=device/(TARGETS[0]+suffix)
                temporary.write_bytes(b'interrupted partial copy')
                result=self.execute(root,rows)
                self.assertEqual(result.returncode,10,result.stderr)
                self.assertEqual((device/TARGETS[0]).read_bytes(),b'original 0')
                self.assertFalse(temporary.exists())
                self.assertIn(b'interrupted partial copy',[p.read_bytes() for p in (tx/'interrupted').iterdir()])

    def test_rejects_unowned_or_duplicate_targets_and_real_fault_injection(self):
        row = dict(path='system/vendor/rockbox-zx300/launcher', before=None,
                   after=sha(b'x'), size=1, mode=0o755)
        for name in ['data/account', 'emmc@bootimg', 'system/../etc/config']:
            with self.assertRaises(ValueError):
                self.m.script([{**row, 'path': name}], root='/', transaction='/contents/RX'+'a'*16)
        with self.assertRaises(ValueError):
            self.m.script([row, row], root='/', transaction='/contents/RX'+'a'*16)
        with self.assertRaises(ValueError):
            self.m.script([row], root='/', transaction='/contents/RX'+'a'*16, checkpoint='write-0')


if __name__ == '__main__': unittest.main()
