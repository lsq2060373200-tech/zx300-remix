"""Synthetic source receipts. No adb, firmware packages or player files."""
from copy import deepcopy
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'installer'), str(ROOT / 'tools')]
import portable_upgrade
from portable_contract import canonical, normal, RECOVERY, sha
import source_verify as sv

ID, OLD, COMMIT, CHALLENGE = 'b'*16, 'a'*16, 'c'*40, 'd'*64
BEFORE = '71eea3fa-3002-4048-bb11-9772496b6000'
AFTER = '71eea3fa-3002-4048-bb11-9772496b6001'
BOOT = b'boot'
TX = sv.BASE+'source-'+ID+'/'
PRIVATE = 'data/zx300-remix-native/'
STATE = 'data/zx300-remix-source-'+ID+'/'
RX = 'contents/RX'+OLD+'/'
SH = shutil.which('sh')
if not SH and Path('C:/Program Files/Git/bin/sh.exe').is_file():
    SH = 'C:/Program Files/Git/bin/sh.exe'


def checks(content):
    return ''.join(sha(content[p])+'  /'+p+'\n' for p in sorted(content) if p != sv.PATHS[-1]).encode()


class BootVerification(unittest.TestCase):
    def setUp(self):
        names = set(portable_upgrade.layout.REQUIRED+portable_upgrade.archive.RUNTIME_REQUIRED)
        self.old = {path: path.encode() for path in names.union(sv.PATHS)}
        self.old[sv.PATHS[-1]] = checks(self.old)
        files = {p: dict(mode=0o644, size=len(raw), sha256=sha(raw)) for p, raw in self.old.items()}
        profile = dict(id=OLD, device_sha256='1'*64, usb_serial_sha256='2'*64,
                       model_id='0x23000004', installed_receipt_sha256='3'*64, normal=normal(sha(BOOT)),
                       recovery=RECOVERY.copy(), history_schema=2, history_sha256='4'*64, system_bytes=838860800)
        self.backup = checks({RX+'boot-before.img': BOOT})
        prior = dict(id=OLD, nonce='5'*64, upg='6'*64, manifest='7'*64, policy='explicit-skip',
                     checks=sha(self.old[sv.PATHS[-1]]), backups=sha(self.backup))
        self.previous = dict(version='1.3.0', verified=True, profile=profile, prior=prior, files=files)
        pin = patch.object(portable_upgrade.contract, 'INVENTORY', sha(canonical(files)))
        pin.start()
        self.addCleanup(pin.stop)

    def generate(self, **changes):
        args = dict(ident=ID, commit=COMMIT, previous=self.previous, paths=list(sv.PATHS),
                    boot_before=BEFORE, challenge=CHALLENGE)
        return sv.generate(**dict(args, **changes))

    def pan_inventory(self):
        for path in sv.PAN_CLIENTS:
            self.old[path] = path.encode()
        self.old[sv.PATHS[-1]] = checks(self.old)
        self.previous['prior']['checks'] = sha(self.old[sv.PATHS[-1]])
        files = self.previous['files']
        for path in (*sv.PAN_CLIENTS, sv.PATHS[-1]):
            files[path] = dict(mode=0o755 if path in sv.PAN_CLIENTS else 0o644,
                               size=len(self.old[path]), sha256=sha(self.old[path]))
        pin = patch.object(portable_upgrade.contract, 'INVENTORY', sha(canonical(files)))
        pin.start()
        self.addCleanup(pin.stop)

    def test_legacy_verifier_is_byte_identical(self):
        self.assertEqual(sha(self.generate()), 'e68f5fd1c1e7c89858e98f7d3730316c2b57c55309b0a62ecaa4c18c003090c6')
        rows = [dict(path=p,before=sha(self.old[p]),after=sha(self.old[p]+b'prev')) for p in sv.PATHS]
        link = dict(id='8'*16,rows=rows,pending='6'*64,result='4'*64,engine='3'*64)
        self.assertEqual(sha(self.generate(sources=[link])), '27f89d5939615a58a66f439b5f819497aadf3a387b58c2fd3997c6dc3800721a')

    def test_eight_item_history_fits_legacy_adb_and_fails_closed(self):
        import source_upgrade as u
        link=dict(id='8'*16, pending='6'*64, result='4'*64, engine='3'*64,
                  rows=[dict(before=sha(p.encode())) for p in sv.PAN_PATHS])
        batches=list(u.source_checks([link]))
        self.assertGreater(len('\n'.join(batches)), 4096)
        self.assertTrue(all(len(s.encode('ascii')) <= 3600 for s in batches))
        self.assertEqual(sum(s.count('sha256sum ') for s in batches),12)
        for row in link['rows']:
            self.assertEqual('\n'.join(batches).count(row['before']),1)
        d=Mock()
        d.shell.side_effect=[None]*(len(batches)-1)+[ValueError('last backup')]
        with self.assertRaisesRegex(ValueError,'last backup'):
            u.link_proof(d,self.previous,dict(id=ID,sources=[link]))
        d.raw.assert_not_called()

    def test_pan_requires_explicit_verified_source_and_idle(self):
        import source_upgrade as u
        self.pan_inventory()
        with self.assertRaises(ValueError):
            self.generate(paths=sv.PAN_PATHS)
        with self.assertRaises(ValueError):
            u.prepare(None, None, None, COMMIT, with_pan=True)
        with self.assertRaises(ValueError):
            u.plan_paths(dict(layout='pan-v1'))
        with self.assertRaises(ValueError):
            u.plan_paths(dict(layout='arbitrary',sources=[{}]))
        device = Mock()
        device.shell.return_value = 'busy'
        with self.assertRaisesRegex(ValueError, 'Disconnect'):
            u.check_pan_idle(device)

    def test_recursive_pan_upgrade_and_later_app_only_build(self):
        import source_upgrade as u
        self.pan_inventory()
        installed = dict(self.old)
        arm = bytearray(64)
        arm[:6] = b'\x7fELF\x01\x01'
        arm[18] = 40
        arm[37] = 4
        blob = bytes(arm)
        inputs = [blob,blob,b'ZX300NativeCloud.qml visibleArtRows',
                  blob+b'RUST_LITE_PRESSURE',
                  blob+b'ZX300_PAN_KEYS',blob+b'ZX300_PAN_KEYS ZX300_A2DP_PEER']
        device = Mock()
        device.pull.side_effect = lambda name,out: out.write_bytes(installed[name[1:]])
        device.shell.side_effect = lambda cmd,*_: ('idle' if 'pan_name' in cmd else '32768 4096 500000')
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(u,'original',return_value=self.previous), \
             patch.object(u,'source_head',return_value=COMMIT), \
             patch.object(u,'source_folders'), patch.object(u,'link_proof',return_value='8'*64), \
             patch.object(u,'admit_before',return_value=dict(boot=BEFORE,transactions=21)):
            root = Path(tmp).resolve()
            build = root/'build'
            build.mkdir()
            parent = None
            for index, pan in enumerate((False, True, True, False)):
                work = root/('upgrade%d'%index)
                proof = dict(source_commit=COMMIT)
                # Extra build files alone must never enable the PAN transaction.
                for name,raw in zip(sv.PAN_PATHS, inputs):
                    data = raw+bytes([index])
                    (build/Path(name).name).write_bytes(data)
                    proof[Path(name).name] = dict(bytes=len(data),sha256=sha(data))
                (build/'build.json').write_bytes(canonical(proof))
                u.prepare(device,work,build,COMMIT,verified=parent,with_pan=pan)
                _,meta = u.load_plan(device,work)
                names = sv.PAN_PATHS if pan else sv.PATHS
                self.assertEqual(sv.row_paths(meta['rows']), names)
                for i,name in enumerate(names):
                    self.assertEqual((work/'originals'/str(i)).read_bytes(),installed[name])
                    installed[name] = (work/'new'/str(i)).read_bytes()
                self.assertEqual(installed[sv.PATHS[-1]],checks(installed))
                if pan:
                    selected = [(work/'new'/str(i)).read_bytes() for i in range(6)]
                    for bad in [selected[:-1],selected[:4]+selected[4:][::-1],
                                selected[:4]+[b'ZX300_PAN_KEYS',selected[5]]]:
                        with self.assertRaises(ValueError):
                            u.payload(self.previous,meta,bad)
                plan = sha((work/'plan.json').read_bytes())
                request = canonical(dict(boot=BEFORE,engine=sha(b'engine')))
                receipt = ('ZXS-R1\n%s\n%s\n%s\n%s\n%s\n' %
                           (meta['id'],COMMIT,meta['challenge'],sha(installed[sv.PATHS[-1]]),AFTER)).encode()
                verified = dict(phase='verified',id=meta['id'],parent=meta['parent'],source_commit=COMMIT,
                                history='7'*64,installed=plan,system_backup=meta['system_backup'])
                for name, data in {'apply.sh':b'engine','apply-requested':request,'apply-reboot':request,
                                   'apply-checked':plan.encode(),'result':receipt,
                                   'apply-verified.json':canonical(verified)}.items():
                    (work/name).write_bytes(data)
                parent = work
            for name in ('originals/4','new/5','new/6','new/7','build.json'):
                path = root/'upgrade1'/name
                good = path.read_bytes()
                path.write_bytes(good+b'x')
                with self.assertRaises(ValueError):
                    u.load_plan(device,work)
                path.write_bytes(good)

    def test_host_delta_binds_all_bytes_and_unchanged_entries(self):
        import source_upgrade as upgrade
        meta=dict(id=ID,commit=COMMIT,challenge=CHALLENGE,boot=BEFORE)
        arm=bytearray(64)
        arm[:6]=b'\x7fELF\x01\x01'
        arm[18]=40
        arm[37]=4
        blob=bytes(arm)
        inputs=[blob,blob,b'ZX300NativeCloud.qml visibleArtRows',blob+b'RUST_LITE_PRESSURE']
        data,pending,rows=upgrade.payload(self.previous,meta,inputs)
        self.assertEqual(list(data),list(sv.PATHS))
        self.assertEqual(checks(dict(self.old,**data)),data[sv.PATHS[-1]])
        self.assertEqual(pending,('ZXS1\n'+ID+'\n'+COMMIT+'\n'+CHALLENGE+'\n'+sha(data[sv.PATHS[-1]])+'\n').encode())
        for i,r in enumerate(rows):
            self.assertEqual(r['before'],sha(self.old[sv.PATHS[i]]))
            self.assertEqual(r['after'],sha(data[sv.PATHS[i]]))
        for i in range(4):
            invalid=inputs.copy()
            invalid[i]=b'wrong'
            with self.assertRaises(ValueError):
                upgrade.payload(self.previous,meta,invalid)

    def test_preserve_adb_socket_only_and_stop_if_system_transaction_exists(self):
        import source_upgrade as upgrade
        from unittest.mock import Mock
        device=Mock()
        stage,state,tx=upgrade.paths(ID)
        upgrade.run_engine(device,stage,b'original')
        command=device.shell.call_args.args[0]
        self.assertIn(sha(b'original'), command)
        self.assertIn('socket:',command)
        self.assertIn('test ! -L /proc/self/fd/5',command)
        self.assertIn('5>&9 9>&-',command)
        with tempfile.TemporaryDirectory() as tmp:
            work=Path(tmp)
            (work/'apply-requested').write_text('{"boot":"'+BEFORE+'"}')
            meta=dict(id=ID,boot=BEFORE,pending='e'*64)
            device.digest.return_value=meta['pending']
            device.shell.side_effect=ValueError('Already started')
            with patch.object(upgrade,'load_plan',return_value=(self.previous,meta)), \
                 patch.object(upgrade,'run_engine') as launch:
                with self.assertRaisesRegex(ValueError,'Already started'):
                    upgrade.resume_staged(device,work)
                self.assertIn('test ! -e '+tx, device.shell.call_args.args[0])
                launch.assert_not_called()

    def test_retained_history_requires_exact_evidence(self):
        import source_upgrade as upgrade
        _,state,_=upgrade.paths(ID)
        prefix=b'/data/original\ndirectory\n'
        link={'id':ID,'pending':sha(b'prior')}
        extra=(state+'\ndirectory\n'+link['pending']+'  '+state+'/pending\n').encode()
        raw=b''.join(sorted((prefix+extra).splitlines(keepends=True)))
        self.assertEqual(upgrade.retained_history(raw,sha(prefix),link),sha(raw))
        for bad in (prefix,raw+b'unknown\n',raw.replace(b'original',b'other'),
                    raw.replace(b'/pending',b'/extra'),raw+extra):
            with self.assertRaises(ValueError):
                upgrade.retained_history(bad,sha(prefix),link)

    def test_source_chain_requires_exact_history_across_rollback(self):
        import source_upgrade as u
        def append(raw, link):
            folder = u.paths(link['id'])[1]
            new = [folder, 'directory', link['pending']+'  '+folder+'/pending']
            if 'result' in link:
                new.append(link['result']+'  '+folder+'/result')
            return b''.join(sorted(raw.splitlines(True)+[(s+'\n').encode() for s in new]))
        baseline = b'/data/first\ndirectory\n'
        rollback = dict(id='1'*16,pending='2'*64)
        a = dict(id='3'*16,pending='4'*64,result='5'*64)
        b = dict(id='6'*16,pending='7'*64,result='8'*64)
        first = append(append(baseline,rollback),a)
        a['history'] = sha(first)
        both = append(first,b)
        b['history'] = sha(both)
        self.assertEqual(u.source_history(both,sha(baseline),[a,b],rollback),sha(both))
        for bad in ([b,a], [b], [dict(a,history='9'*64),b], [a,dict(b,result=a['result'])]):
            with self.assertRaises(ValueError):
                u.source_history(both,sha(baseline),bad,rollback)
        with self.assertRaises(ValueError):
            u.source_history(both+b'unexpected\n',sha(baseline),[a,b],rollback)

    def test_verified_source_plan_binds_backup_chain_and_commit(self):
        import source_upgrade as u
        arm=bytearray(64)
        arm[:6]=b'\x7fELF\x01\x01'
        arm[18]=40
        arm[37]=4
        blob=bytes(arm)
        inputs=[blob,blob,b'ZX300NativeCloud.qml visibleArtRows',
                blob+b'RUST_LITE_PRESSURE']
        meta=dict(id=ID,commit=COMMIT,challenge=CHALLENGE,boot=BEFORE,
                  parent=sha(canonical(self.previous)),system_backup='explicit-skip')
        assets,pending,rows=u.payload(self.previous,meta,inputs)
        meta.update(rows=rows,pending=sha(pending))
        with tempfile.TemporaryDirectory() as tmp:
            work=Path(tmp).resolve()/'prior'
            new=work.parent/'next'
            (work/'new').mkdir(parents=True)
            (work/'originals').mkdir()
            proof=dict(source_commit=COMMIT)
            for i,path in enumerate(sv.PATHS):
                (work/'new'/str(i)).write_bytes(assets[path])
                (work/'originals'/str(i)).write_bytes(self.old[path])
                if i<4:
                    proof[Path(path).name]=dict(bytes=len(inputs[i]),sha256=sha(inputs[i]))
            plan=canonical(meta)
            receipt=('ZXS-R1\n%s\n%s\n%s\n%s\n%s\n'%(ID,COMMIT,CHALLENGE,rows[-1]['after'],AFTER)).encode()
            verified=dict(phase='verified',id=ID,parent=meta['parent'],source_commit=COMMIT,
                          history='7'*64,installed=sha(plan),system_backup=meta['system_backup'])
            request=canonical(dict(boot=BEFORE,engine=sha(b'engine')))
            archive={'plan.json':plan,'build.json':canonical(proof),'pending':pending,
                     'apply.sh':b'engine','apply-requested':request,'apply-reboot':request,
                     'apply-checked':sha(plan).encode(),'apply-verified.json':canonical(verified),
                     'result':receipt}
            for name, content in archive.items():
                (work/name).write_bytes(content)
            links, rb=u.verified_parent(None,new,work.name,self.previous)
            self.assertIsNone(rb)
            args=dict(meta,id='9'*16,sources=links,boot=AFTER,challenge='a'*64)
            _,_,changes=u.payload(self.previous,args,inputs)
            for old,current in zip(rows,changes):
                self.assertEqual(current['before'],old['after'])
                self.assertEqual(current['before_size'],old['size'])
            for name in ('apply-checked','apply-reboot','apply.sh','result','originals/1','new/5'):
                path=work/name
                good=path.read_bytes()
                path.write_bytes(good+b'x')
                with self.assertRaises(ValueError):
                    u.verified_parent(None,new,work.name,self.previous)
                path.write_bytes(good)
            (work/'rollback-requested').write_bytes(request)
            with self.assertRaises(ValueError):
                u.verified_parent(None,new,work.name,self.previous)
            with self.assertRaises(ValueError):
                u.verified_parent(None,new,'../prior',self.previous)

    def test_binds_original_receipts_and_files_without_rewriting_rx(self):
        before = deepcopy(self.previous)
        script = self.generate().decode('ascii')
        self.assertEqual(self.previous, before)
        self.assertNotIn('\r', script)
        for path, raw in self.records().items():
            if path.startswith((PRIVATE, RX)) and not path.endswith('boot-before.img'):
                self.assertIn(sha(raw), script, path)
        for i, path in enumerate(sv.PATHS):
            self.assertIn('check "$TX/backup/%d" %s' % (i, sha(self.old[path])), script)
        self.assertIn('ZXS-R1\\n'+ID+'\\n'+COMMIT+'\\n'+CHALLENGE, script)
        for term in ('setprop', 'RXR1', 'reboot', 'remount', 'normal-verify.log', 'result.txt" >'):
            self.assertNotIn(term, script)
        if SH:
            subprocess.run([SH, '-n'], input=script.encode(), check=True, timeout=10)

    def test_rejects_ambiguous_input(self):
        for changes in [dict(ident='F'*16), dict(ident=OLD), dict(challenge='5'*64),
                        dict(commit='a'*39), dict(challenge='1'*63+';'),
                        dict(boot_before=BEFORE+'\n'), dict(boot_before=None),
                        dict(boot_before='00000000-0000-0000-0000-000000000000'),
                        dict(paths=list(reversed(sv.PATHS))), dict(paths=sv.PATHS[:-1]),
                        dict(paths=['../bad']+list(sv.PATHS[1:])), dict(previous=None),
                        dict(previous=dict(self.previous, verified=False))]:
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                self.generate(**changes)

    def records(self):
        prior = self.previous['prior']
        def fields(*args):
            return ('\n'.join(args)+'\n').encode()
        result = fields('RXR1', OLD, prior['nonce'], 'verified', prior['manifest'])
        return {
            PRIVATE+'pending': fields('RXP1', OLD, prior['nonce'], prior['manifest'], prior['checks']),
            PRIVATE+'boot.sha256': fields(sha(BOOT)), PRIVATE+'backups.sha256': self.backup,
            RX+'request.txt': fields('RX1', OLD, prior['nonce'], prior['policy'], '2'*64, prior['upg']),
            RX+'result.txt': result, RX+'host-confirmed.txt': result, RX+'state': b'committed\n',
            RX+'system-backup-policy': fields(prior['policy']), RX+'boot-before.img': BOOT,
        }

    @unittest.skipUnless(SH, 'requires a POSIX shell')
    def test_receipt_once_and_fail_closed(self):
        self._check_boot_receipt()

    @unittest.skipUnless(SH, 'requires a POSIX shell')
    def test_receipt_after_verified_source(self):
        ident = '7'*16
        state = 'data/zx300-remix-source-'+ident+'/'
        tx = sv.BASE+'source-'+ident+'/'
        installed = dict(self.old)
        records = {tx+'state': b'committed\n'}
        for i, path in enumerate(sv.PATHS):
            records[tx+'backup/'+str(i)] = self.old[path]
            installed[path] += b'previous-source'
        installed[sv.PATHS[-1]] = checks(installed)
        rows = [dict(path=p, before=sha(self.old[p]), after=sha(installed[p])) for p in sv.PATHS]
        fields = '\n'.join([ident, '8'*40, '9'*64, sha(installed[sv.PATHS[-1]])])+'\n'
        records[state+'pending'] = ('ZXS1\n'+fields).encode()
        records[state+'result'] = ('ZXS-R1\n'+fields+BEFORE+'\n').encode()
        records[tx+'engine-id'] = (sha(canonical(rows))+'\n').encode()
        link = dict(id=ident, rows=rows, pending=sha(records[state+'pending']),
                    result=sha(records[state+'result']), engine=sha(records[tx+'engine-id']))
        with self.assertRaises(ValueError):
            self.generate(sources=[link, link])
        bad = deepcopy(link)
        bad['rows'][0]['before'] = sha(b'wrong predecessor')
        with self.assertRaises(ValueError):
            self.generate(sources=[bad])
        self._check_boot_receipt([link], installed, records,
                                 [state+'result', tx+'backup/3', tx+'engine-id', tx+'state'])

    @unittest.skipUnless(SH, 'requires a POSIX shell')
    def test_pan_receipt_across_mixed_backups(self):
        self.pan_inventory()
        installed = dict(self.old)
        records, sources, damaged = {}, [], []
        for ident, names in [('6'*16, sv.PATHS), ('8'*16, sv.PAN_PATHS)]:
            tx = sv.BASE+'source-'+ident+'/'
            state = 'data/zx300-remix-source-'+ident+'/'
            records[tx+'state'] = b'committed\n'
            before = dict(installed)
            for i, path in enumerate(names):
                records[tx+'backup/'+str(i)] = before[path]
                installed[path] += ident.encode()
            installed[names[-1]] = checks(installed)
            rows = [dict(path=p,before=sha(before[p]),after=sha(installed[p])) for p in names]
            records[state+'pending'], records[state+'result'] = b'pending', b'result'
            records[tx+'engine-id'] = (sha(canonical(rows))+'\n').encode()
            sources.append(dict(id=ident, rows=rows, pending=sha(records[state+'pending']),
                                result=sha(records[state+'result']),engine=sha(records[tx+'engine-id'])))
            damaged.append(tx+'backup/5')  # old table vs. audio client
        self._check_boot_receipt(sources, installed, records, damaged, sv.PAN_PATHS)

    def _check_boot_receipt(self, sources=(), installed=None, records=None, damaged=(), names=sv.PATHS):
        if installed is None:
            installed = self.old
        records = records or {}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            def put(path, data):
                target = root/path
                target.parent.mkdir(exist_ok=True, parents=True)
                target.write_bytes(data)
            def run(ok=True):
                proc = subprocess.run([SH, 'run.sh'], cwd=root, capture_output=True, timeout=20)
                self.assertEqual(proc.returncode == 0, ok, proc.stderr)
            (root/RX/'backup').mkdir(parents=True)
            for path, raw in self.records().items():
                put(path, raw)
            for path, raw in records.items():
                put(path, raw)
            for i, path in enumerate(names):
                put(TX+'backup/'+str(i), installed[path])
            put(TX+'state', b'committed\n')
            put('emmc@bootimg', BOOT)
            put('tmp/zx300-launcher.pid', b'1234\n')
            put('proc/cmdline', b'icx_pm_helper.icx_modelid=0x23000004\n')
            put('proc/mounts', b'/emmc@android /system ext4 ro,nodev 0 0\n/emmc@contents /contents vfat rw,nodev 0 0\n')
            boot = 'proc/sys/kernel/random/boot_id'
            put(boot, BEFORE.encode()+b'\n')
            script = self.generate(sources=sources, paths=names)
            content = dict(installed)
            for path in names[:-2]:
                content[path] += b'updated'
            content[names[-2]] = script
            for path, raw in content.items():
                put(path, raw)
            def install_table(data):
                put(sv.PATHS[-1], data)
                put(STATE+'pending', ('ZXS1\n%s\n%s\n%s\n%s\n' % (ID, COMMIT, CHALLENGE, sha(data))).encode())
            install_table(checks(content))
            # Redirect all device paths into this fixture. SHA checks remain real.
            body = script.decode().replace('B=/system/xbin/busybox', FIXTURE).replace('/bin/nvpflag', 'nvpflag')
            for prefix in ('/proc/', '/tmp/', '/emmc@bootimg', '=/system/', '=/data/', '=/contents/',
                           'check "/system/', 'check "/data/'):
                body = body.replace(prefix, prefix.replace('/', './', 1))
            body = body.replace('do regular "$path"', 'do regular ".$path"')
            put('run.sh', body.encode())
            result = root/STATE/'result'
            run(False)
            self.assertFalse(result.exists())
            put(boot, AFTER.encode()+b'\n')
            if names == sv.PAN_PATHS:
                for i in (4, 5, 7):
                    put(TX+'backup/'+str(i), b'bad')
                    run(False)
                    self.assertFalse(result.exists())
                    put(TX+'backup/'+str(i), installed[names[i]])
            for path in damaged:
                with self.subTest(damaged=path):
                    put(path, b'bad')
                    run(False)
                    self.assertFalse(result.exists())
                    put(path, records[path])
            put(RX+'host-confirmed.txt', b'bad')
            run(False)
            put(RX+'host-confirmed.txt', self.records()[RX+'host-confirmed.txt'])
            install_table(checks({k:v for k,v in content.items() if k != names[-2]}))
            run(False)
            self.assertFalse(result.exists())
            install_table(checks(content))
            run()
            expected = ('ZXS-R1\n%s\n%s\n%s\n%s\n%s\n' %
                        (ID, COMMIT, CHALLENGE, sha(checks(content)), AFTER)).encode()
            self.assertEqual(result.read_bytes(), expected)
            put(boot, AFTER[:-1].encode()+b'2\n')
            run()
            self.assertEqual(result.read_bytes(), expected)
            put(TX+'backup/3', b'bad')
            run(False)
            self.assertEqual(result.read_bytes(), expected)
            for path, raw in self.records().items():
                self.assertEqual((root/path).read_bytes(), raw)
            for path, raw in records.items():
                self.assertEqual((root/path).read_bytes(), raw)


FIXTURE = r'''B=bb
bb() {
    case "$1" in
        id) echo 0;;
        readlink) echo /system/vendor/rockbox-zx300/launcher;;
        pidof|sync) return 0;;
        sleep) return 1;;
        sha256sum)
            if test "$2" = -c; then sed 's|  /|  ./|' "$3" | sha256sum -c -
            else sha256sum "$2"; fi;;
        *) "$@";;
    esac
}
nvpflag() { if test "$2" = fup; then echo 0xFFFFFFFF; else echo 0x4C504D43; fi; }
'''


if __name__ == '__main__':
    unittest.main()
