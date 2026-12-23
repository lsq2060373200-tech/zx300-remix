"""Normal-boot ADB deltas rooted in verified portable 1.3.

No firmware updater, recovery, boot-partition write, portable receipt change,
or download. The PC archive is private and is never part of the checkout.
"""
import argparse
import json
from pathlib import Path
import re
import secrets
import subprocess
import sys
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/'installer'), str(ROOT/'tools')]
from first_install.layout import WAMPY, WAMPY_SHA256
from native_recovery import HISTORY_NATIVE
from portable_contract import APP, STOCK, CHECKS, sha, canonical, token, need, hash_guard
from portable_player import unique, basic, audit_rx
from portable_commit import installed_source
from portable_package import write_new
from portable_host import last_install, ledger
from portable_upgrade import verify_previous
from source_verify import PATHS, PAN_PATHS, PAN_CLIENTS, row_paths
import source_verify
import source_engine


def source_head():
    def git(*args):
        return subprocess.check_output(['git', *args], cwd=ROOT, text=True).strip()
    head = token(git('rev-parse', 'HEAD'), 40)
    need(git('branch', '--show-current') == 'develop' and
         git('rev-parse', 'refs/remotes/origin/develop') == head and
         not git('status', '--porcelain'), 'Use a clean, fetched develop checkout')
    return head


def original(d):
    previous = last_install(ledger(d.serial_digest))
    need(previous and verify_previous(previous)['version'] == '1.3.0', 'Expected verified portable 1.3')
    need(previous['profile']['device_sha256'] == d.serial_digest)
    return previous


def retained_history(raw,approved,link):
    """An audited roll-back adds exactly one directory and pending hash.
    Match all of its entries, then require the complete original history.
    """
    _,state,_=paths(link['id'])
    extra=[(state+'\n').encode(), b'directory\n',
           (token(link['pending'])+'  '+state+'/pending\n').encode()]
    lines=raw.splitlines(keepends=True)
    for line in extra:
        need(line in lines, 'Missing evidence of rolled-back source attempt')
        lines.remove(line)
    need(sha(b''.join(lines))==approved, 'Unexpected additional installation history')
    return sha(raw)


def source_history(raw, baseline, sources, retained):
    """Reconcile every complete snapshot in memory. Never edit device history."""
    full = sha(raw)
    for link in reversed(sources):
        need(sha(raw) == link['history'], 'Previous verified history changed')
        _, state, _ = paths(link['id'])
        lines = raw.splitlines(keepends=True)
        expected = [state, 'directory'] + [
            token(link[key])+'  '+state+'/'+key for key in ('pending','result')]
        for line in expected:
            entry = (line+'\n').encode()
            need(entry in lines, 'Missing prior source evidence')
            lines.remove(entry)
        raw = b''.join(lines)
    if retained:
        retained_history(raw,baseline,retained)
    else:
        need(sha(raw)==baseline, 'Unexpected source history')
    return full


def source_checks(sources):
    """For host preflight and the locked engine. No path from the PC archive
    is interpolated into these commands other than a validated transaction ID."""
    for link in sources:
        _, state, tx = paths(link['id'])
        checks = [(state+'/pending',link['pending']), (state+'/result',link['result']),
                  (tx+'/state',sha(b'committed\n')), (tx+'/engine-id',link['engine'])]
        checks += [(tx+'/backup/'+str(i),r['before']) for i,r in enumerate(link['rows'])]
        lines = ['test -d '+p+'\ntest ! -L '+p for p in (state,tx,tx+'/backup')]
        lines += ['test ! -e '+state+'/enabled.saved','test ! -L '+state+'/enabled.saved']
        for path, digest in checks:
            # Legacy adb rejects a 4 KiB shell request. Leave room for the
            # transport and Player.raw wrapper. Split only BETWEEN files.
            # identity() rejoins with LF, preserving pinned engine bytes.
            item = ['test -f '+path, 'test ! -L '+path, hash_guard(path,digest)]
            if len('\n'.join(lines + item).encode('ascii')) > 3600:
                yield '\n'.join(lines)
                lines = []
            lines.extend(item)
        yield '\n'.join(lines)


def check_rollback(d,prev,link):
    _,old_state,old_tx=paths(link['id'])
    need(d.digest(old_state+'/pending')==link['pending'])
    need(d.digest(old_tx+'/state')==sha(b'rolled-back\n'))
    need(d.digest(old_tx+'/engine-id')==sha((token(link['engine'])+'\n').encode()))
    d.shell('test ! -e '+old_state+'/enabled.saved\ntest ! -L '+old_state+'/enabled.saved\n'
            'test ! -e '+old_state+'/result\ntest ! -L '+old_state+'/result')
    # Retained attempts are restricted to the first (six-file) migration.
    for i,path in enumerate(PATHS):
        need(d.digest(old_tx+'/backup/'+str(i))==prev['files'][path]['sha256'])


def link_proof(d,prev,meta):
    link = meta.get('retained')
    sources = meta.get('sources',[])
    baseline = prev['profile']['history_sha256']
    if not link and not sources:
        return baseline
    ids = [meta['id'],prev['prior']['id']] + [s['id'] for s in sources]
    if link:
        ids.append(link['id'])
        check_rollback(d,prev,link)
    need(len(set(ids))==len(ids), 'Duplicate source transaction')
    for script in source_checks(sources):
        d.shell(script)
    _,state,_=paths(meta['id'])
    raw=d.raw('TX='+state+'\n'+HISTORY_NATIVE)
    return source_history(raw,baseline,sources,link)


def predecessor_files(prev, meta):
    files = dict(prev['files'])
    for source in meta.get('sources',[]):
        need(set(row_paths(source['rows'])) <= files.keys())
        for row in source['rows']:
            path = row['path']
            old = files[path]
            need((old['sha256'],old['size'],old['mode'])==
                 (row['before'],row['before_size'],row['before_mode']))
            files[path] = dict(old,sha256=token(row['after']),size=row['size'],mode=row['mode'])
    return files


def admit_before(d,prev,meta):
    if 'retained' not in meta and not meta.get('sources'):
        return installed_source(d,prev)
    facts,count=check_prior(d,prev,meta['id'],meta)
    need(d.digest('/'+CHECKS)==predecessor_files(prev,meta)[CHECKS]['sha256'])
    d.shell('cd /\n$B sha256sum -c /'+CHECKS+' >/dev/null',600)
    return dict(facts,transactions=count)


def previous_rollback(d,work):
    prev,meta=load_plan(d,work)
    need('retained' not in meta and 'sources' not in meta)
    need(readfile(work/'rollback-checked')==sha(readfile(work/'plan.json')).encode())
    engine=sha(json.dumps(meta['rows'],sort_keys=True).encode())
    return dict(id=meta['id'],pending=meta['pending'],engine=engine,
                plan=sha(readfile(work/'plan.json')))


def identity(previous, ident, rollback=False, history=None, sources=()):
    p = previous['profile']
    # Execute inside a subshell. The engine owns the two independent locks.
    # Only the current source state is excluded, never another transaction.
    lines = [
        'test "$($B cat /sys/class/power_supply/usb/online)" = 1',
        'test "$($B cat /sys/class/power_supply/battery/capacity)" -ge 50',
        'test "$(/bin/nvpflag -x fup)" = 0xFFFFFFFF',
        'test "$(/bin/nvpflag -x fur)" = 0x4C504D43',
        'test "$(/bin/nvpstr ufn)" = NW_WM_FW',
        'test ! -e /contents/NW_WM_FW.UPG && test ! -L /contents/NW_WM_FW.UPG || exit 60',
        'test -f /data/zx300-remix-first/complete',
        'test ! -e /data/zx300-remix-first/rolled-back',
        'test "$($B readlink /emmc@android)" = /dev/block/mmcblk0p19',
        '$B grep -Eq "^/emmc@android /system ext4 ro," /proc/mounts',
        '$B grep -Eq "^/emmc@contents /contents vfat rw," /proc/mounts',
        f"$B grep -Eq '(^| )icx_pm_helper[.]icx_modelid={p['model_id']}( |$)' /proc/cmdline",
        'test "$($B sed \'s/^command: ZX300NativeUI$/command: HgrmMediaPlayerApp/\' '+APP+
        ' | $B sha256sum | $B cut -d " " -f1)" = '+STOCK[APP],
        hash_guard('/'+WAMPY+'.zx300-original', WAMPY_SHA256),
        hash_guard('/data/zx300-remix-first/receipt.json', p['installed_receipt_sha256']),
        hash_guard('/emmc@recovery', p['recovery']['/emmc@recovery']),
        hash_guard('/data/zx300-remix-native/backups.sha256', previous['prior']['backups']),
        'cd /',
        '$B sha256sum -c /data/zx300-remix-native/backups.sha256 >/dev/null',
    ]
    lines.extend(hash_guard(path, value) for path, value in sorted(p['normal'].items()))
    lines.extend([f'TX=/data/zx300-remix-source-{token(ident,16)}',
                  'actual=$(\n'+HISTORY_NATIVE+' | $B sha256sum | $B cut -d " " -f1\n)',
                  'test "$actual" = '+token(history or p['history_sha256'])])
    lines.extend(source_checks(sources))
    if not rollback:
        checks = sources[-1]['rows'][-1]['after'] if sources else previous['prior']['checks']
        lines.extend([hash_guard('/'+CHECKS, checks),
                      '$B sha256sum -c /'+CHECKS+' >/dev/null'])
    return '\n'.join(lines)


def plan_paths(meta):
    # Unversioned plans predate the opt-in radio update. Never infer this
    # choice from extra build files, missing files or row counts.
    if 'layout' not in meta:
        return PATHS
    need(meta['layout']=='pan-v1' and meta.get('sources'),
         'PAN requires a verified source predecessor')
    return PAN_PATHS


def check_pan_idle(d):
    need(d.shell('(\n'+source_engine.PAN_IDLE+'\n) && echo idle || echo busy')=='idle',
         'Disconnect the PAN hotspot, stop scans and exit the music app before updating both clients')


def payload(previous, meta, inputs):
    ident, commit, challenge = meta['id'], meta['commit'], meta['challenge']
    targets = plan_paths(meta)
    need(len(inputs) == len(targets)-2 and all(isinstance(b, bytes) and 0 < len(b) < 12*1024**2 for b in inputs))
    for path, data in zip(targets, inputs):
        if path == PATHS[2]:
            continue
        need(data[:6] == b'\x7fELF\x01\x01' and data[18:20] == b'\x28\x00'
             and int.from_bytes(data[36:40], 'little') & 0x400, 'Require ARM hard-float binaries')
        if path in PAN_CLIENTS:
            need(b'ZX300_PAN_KEYS' in data and (b'ZX300_A2DP_PEER' in data)==(path==PAN_CLIENTS[1]),
                 'Expected the matching PAN and PAN + audio clients')
    need(b'RUST_LITE_PRESSURE' in inputs[3])
    need(b'ZX300NativeCloud.qml' in inputs[2] and b'visibleArtRows' in inputs[2])
    sources = meta.get('sources',[])
    verifier = source_verify.generate(ident, commit, previous, targets, meta['boot'], challenge, sources)
    artifacts = dict(zip(targets, [*inputs, verifier]))
    before = predecessor_files(previous,meta)
    if targets == PAN_PATHS:
        need(all(before[path]['mode']==0o755 and before[path]['size']>0 for path in PAN_CLIENTS),
             'Expected two installed executable PAN clients')
    inventory = dict(before)
    for path, data in artifacts.items():
        inventory[path] = dict(inventory[path], sha256=sha(data), size=len(data))
    checks = ''.join(row['sha256']+'  /'+key+'\n' for key,row in sorted(inventory.items())
                     if key != CHECKS).encode('ascii')
    artifacts[CHECKS] = checks
    pending = f'ZXS1\n{ident}\n{commit}\n{challenge}\n{sha(checks)}\n'.encode('ascii')
    rows = []
    for path in targets:
        old, data = before[path], artifacts[path]
        rows.append(dict(path=path, before=old['sha256'], before_mode=old['mode'],
                         before_size=old['size'], after=sha(data), size=len(data), mode=old['mode']))
    return artifacts, pending, rows


def paths(ident):
    token(ident,16)
    return ('/tmp/zx-source-'+ident, '/data/zx300-remix-source-'+ident,
            '/system/vendor/rockbox-zx300/source-'+ident)


def check_prior(d, previous, ident, meta):
    facts = basic(d)
    p = previous['profile']
    need(p['device_sha256'] == d.serial_digest and facts['model'] == p['model_id'])
    prior, count = audit_rx(d, p['usb_serial_sha256'], p['id'])
    need(prior.pop('boot') == p['normal']['/emmc@bootimg'] and prior == previous['prior'])
    linked=link_proof(d,previous,meta)
    d.shell(identity(previous, ident, rollback=True, history=linked), 600)
    return facts, count


def readfile(path):
    need(path.is_file() and not path.is_symlink())
    return path.read_bytes()


def verified_link(work, meta):
    """Rebuild the host proofs from the archived transaction, never mint them."""
    plan = sha(readfile(work/'plan.json'))
    need(readfile(work/'apply-checked') == plan.encode())
    request = canonical(dict(boot=meta['boot'],engine=sha(readfile(work/'apply.sh'))))
    need(readfile(work/'apply-requested') == request == readfile(work/'apply-reboot'))
    need(not list(work.glob('rollback*')), 'Preserve the previous rollback for review')
    result = readfile(work/'result')
    boot = result.splitlines()[-1].decode('ascii')
    need(str(uuid.UUID(boot))==boot and uuid.UUID(boot).int and boot!=meta['boot'])
    header = 'ZXS-R1\n{id}\n{commit}\n{challenge}\n'.format(**meta)
    need(result==(header+meta['rows'][-1]['after']+'\n'+boot+'\n').encode())
    proof = json.loads(readfile(work/'apply-verified.json'))
    history = token(proof['history'])
    need(proof==dict(phase='verified',id=meta['id'],parent=meta['parent'],
                     source_commit=meta['commit'],history=history,installed=plan,
                     system_backup=meta['system_backup']))
    engine = sha(json.dumps(meta['rows'],sort_keys=True).encode())
    return dict(folder=work.name,id=meta['id'],plan=plan,history=history,rows=meta['rows'],
                pending=meta['pending'],result=sha(result),engine=sha((engine+'\n').encode()))


def verified_parent(d,work,folder,previous,depth=0):
    need(depth<16 and isinstance(folder,str) and re.fullmatch(r'[A-Za-z0-9_-][A-Za-z0-9._-]*',folder),
         'Expected a local sibling source archive')
    directory=work.parent/folder
    need(directory.is_dir() and not directory.is_symlink() and directory.resolve()==directory
         and directory!=work)
    _,meta=load_plan(d,directory,previous,depth+1)
    return meta.get('sources',[])+[verified_link(directory,meta)],meta.get('retained')


def source_folders(d,meta):
    folders=d.shell('for x in /system/vendor/rockbox-zx300/source-* /data/zx300-remix-source-*; do '
                    'if test -e "$x" || test -L "$x"; then test ! -L "$x"; test -d "$x"; echo "$x"; fi; done')
    links=meta.get('sources',[])+([meta['retained']] if 'retained' in meta else [])
    expected={p for link in links for p in paths(link['id'])[1:]}
    need(set(folders.splitlines())==expected, 'Preserve unknown source transactions')


def prepare(d, work, build, commit, retained=None, verified=None, *, with_pan=False):
    need(not with_pan or (verified is not None and retained is None),
         '--with-pan requires --after-verified')
    need(not work.exists() and not work.is_symlink(), 'Do not overwrite a source transaction')
    need(ROOT not in work.parents, 'Keep device archives outside the repository')
    need(token(commit,40) == source_head())
    previous = original(d)
    targets = PAN_PATHS if with_pan else PATHS
    inputs = [readfile(build/Path(n).name) for n in targets[:-2]]
    proof = json.loads(readfile(build/'build.json'))
    need(proof['source_commit'] == commit)
    for n, data in zip(targets,inputs):
        need(proof[Path(n).name] == {'bytes':len(data),'sha256':sha(data)})
    ident = secrets.token_hex(8)
    meta = dict(id=ident, commit=commit, challenge=secrets.token_hex(32),
                parent=sha(canonical(previous)), system_backup='explicit-skip')
    need(retained is None or verified is None)
    if verified is not None:
        need(verified.parent==work.parent, 'Keep verified source archives side by side')
        sources, rollback = verified_parent(d,work,verified.name,previous)
        meta['sources']=sources
        if rollback:
            meta['retained']=rollback
    if retained is not None:
        meta['retained']=previous_rollback(d,retained)
    if with_pan:
        meta['layout']='pan-v1'
        check_pan_idle(d)
    source_folders(d,meta)
    facts=admit_before(d,previous,meta)
    meta['boot']=facts['boot']
    artifacts, pending, rows = payload(previous, meta, inputs)
    meta['rows'] = rows
    meta['pending'] = sha(pending)
    meta['transactions'] = facts['transactions']
    d.shell(identity(previous,ident,True,link_proof(d,previous,meta)),600)
    space = [int(n) for n in d.shell('for x in /tmp /data /system; do $B df -k "$x" | $B awk \'END{print $4}\'; done').split()]
    size = sum(r['size']+r['before_size'] for r in rows)
    need(len(space)==3 and space[0]*1024 > size+4*1024**2 and space[1]>=1024
         and space[2]*1024 > 3*size+16*1024**2, 'Not enough free space')
    work.mkdir(parents=True)
    (work/'originals').mkdir()
    (work/'new').mkdir()
    for i,row in enumerate(rows):
        path = row['path']
        dest = work/'originals'/str(i)
        d.pull('/'+path,dest)
        need(sha(readfile(dest))==row['before'] and dest.stat().st_size==row['before_size'])
        write_new(work/'new'/str(i),artifacts[path])
    write_new(work/'pending',pending)
    write_new(work/'build.json',canonical(proof))
    write_new(work/'plan.json',canonical(meta))
    print('SOURCE_PREPARED',ident,'RX',facts['transactions'],'verified originals',len(rows),flush=True)


def load_plan(d,work,previous=None,depth=0):
    prev = original(d) if previous is None else previous
    meta = json.loads(readfile(work/'plan.json'))
    need(meta['parent']==sha(canonical(prev)) and meta['system_backup']=='explicit-skip')
    if 'sources' in meta:
        need(isinstance(meta['sources'],list) and 1<=len(meta['sources'])<=16)
        sources, rollback = verified_parent(d,work,meta['sources'][-1]['folder'],prev,depth)
        need(meta['sources']==sources and meta.get('retained')==rollback,
             'Verified source chain differs from the archived plans')
    targets = plan_paths(meta)
    need(row_paths(meta['rows']) == targets)
    inputs = [readfile(work/'new'/str(i)) for i in range(len(targets)-2)]
    assets, pending, rows = payload(prev, meta, inputs)
    need(meta['rows']==rows and readfile(work/'pending')==pending and sha(pending)==meta['pending'])
    for i, row in enumerate(rows):
        need(sha(readfile(work/'originals'/str(i)))==row['before'])
        need(readfile(work/'new'/str(i))==assets[row['path']])
    proof=json.loads(readfile(work/'build.json'))
    need(proof['source_commit']==meta['commit'])
    for path, data in zip(targets,inputs):
        need(proof[Path(path).name]=={'bytes':len(data),'sha256':sha(data)})
    return prev, meta


def put(d, local, remote):
    d.shell('test ! -e '+remote+'\ntest ! -L '+remote)
    d.push(local,remote)
    need(d.digest(remote) == sha(readfile(local)))


def marker(work,name,text):
    path = work/name
    if path.exists():
        need(readfile(path)==text)
    else:
        write_new(path,text)


def run_engine(d,stage,code):
    path=stage+'/engine.sh'
    # The stock adb daemon passes an open socket on fd 9. Preserve it on
    # a free descriptor in just this child, so the engine can own 9. Never
    # redirect a lock, property workspace or an unrecognized descriptor.
    command = hash_guard(path,sha(code))+'\n'+r'''ENGINE='''+path+r'''
if test -L /proc/self/fd/9; then
    case "$($B readlink /proc/self/fd/9)" in socket:\[*) ;; *) exit 51;; esac
    case "${ANDROID_PROPERTY_WORKSPACE:-}" in 5,*|9,*) exit 52;; esac
    test ! -L /proc/self/fd/5
    $B sh "$ENGINE" 5>&9 9>&-
else
    $B sh "$ENGINE"
fi'''
    return d.shell(command,900)


def resume_staged(d,work):
    """Only the same boot, same byte stream, before the first system write."""
    prev, meta = load_plan(d,work)
    ident=meta['id']
    stage,state,tx=paths(ident)
    need(not (work/'apply-checked').exists() and not (work/'apply-reboot').exists())
    requested=json.loads(readfile(work/'apply-requested'))
    need(requested['boot']==meta['boot'] and d.digest(state+'/pending')==meta['pending'])
    d.shell('test ! -e '+tx+'\ntest ! -L '+tx+'\ntest ! -e '+state+'/enabled.saved\n'
            'test -f /data/rockbox-zx300/enabled\ntest ! -e '+state+'/result\n'
            'test "$($B cat /proc/sys/kernel/random/boot_id)" = '+meta['boot'])
    guards=identity(prev,ident,False,link_proof(d,prev,meta),meta.get('sources',[]))+'\ntest "$($B cat /proc/sys/kernel/random/boot_id)" = '+meta['boot']
    code=source_engine.generate(ident,meta['rows'],guards,meta['pending'])
    need(code==readfile(work/'apply.sh') and sha(code)==requested['engine'])
    need(d.digest(stage+'/engine.sh')==sha(code))
    for row in meta['rows']:
        need(d.digest(stage+'/new/'+row['path'])==row['after'])
        need(d.digest('/'+row['path'])==row['before'])
    facts,count=check_prior(d,prev,ident,meta)
    need(count==meta['transactions'] and facts['boot']==meta['boot'])
    print('SOURCE_RESUME_CHECKED',ident,flush=True)
    result=run_engine(d,stage,code)
    need(result.endswith('SOURCE_COMMITTED'))
    print('SOURCE_COMMITTED',flush=True)
    activation_checks(d,work,meta,False)


def migrate(d, work, rollback):
    prev, meta = load_plan(d,work)
    targets = plan_paths(meta)
    if targets == PAN_PATHS:
        check_pan_idle(d)
    ident = meta['id']
    stage, state, tx = paths(ident)
    pending = meta['pending']
    if rollback:
        need(d.digest(state+'/pending') == pending)
        facts,count = check_prior(d,prev,ident,meta)
        need(count==meta['transactions'])
        stage += '-undo-'+secrets.token_hex(4)
    else:
        need(meta['commit']==source_head())
        source_folders(d,meta)
        facts = admit_before(d,prev,meta)
        need(facts['boot']==meta['boot'] and facts['transactions']==meta['transactions'])
        d.shell('test ! -e '+tx+'\ntest ! -L '+tx)
    if not rollback:
        need(not (work/'apply-requested').exists(), 'Transaction already requested')
    guards = identity(prev,ident,rollback,link_proof(d,prev,meta),meta.get('sources',[]))
    if not rollback:
        guards += '\ntest "$($B cat /proc/sys/kernel/random/boot_id)" = '+facts['boot']
    code = source_engine.generate(ident,meta['rows'],guards,pending,rollback=rollback)
    tag = 'rollback' if rollback else 'apply'
    script = work/(tag+'.sh')
    marker(work,script.name,code)
    print('SOURCE_CHECKED',tag,'prior-chain',meta['transactions'],flush=True)
    d.shell('umask 077\n$B mkdir '+stage)
    put(d,script,stage+'/engine.sh')
    d.shell('$B sh -n '+stage+'/engine.sh')
    if not rollback:
        d.shell('umask 077\n$B mkdir -p '+stage+'/new/system/vendor/rockbox-zx300/network')
        for i,row in enumerate(meta['rows']):
            put(d,work/'new'/str(i),stage+'/new/'+row['path'])
        d.shell('$B sh -n '+stage+'/new/'+targets[-2])
        d.shell('umask 077\n$B mkdir '+state)
        put(d,work/'pending',state+'/pending')
        d.shell('$B chmod 600 '+state+'/pending\n$B sync')
    marker(work,tag+'-requested',canonical(dict(boot=facts['boot'],engine=sha(code))))
    print('SOURCE_RUNNING',tag,flush=True)
    result = run_engine(d,stage,code)
    status = 'SOURCE_ROLLED_BACK' if rollback else 'SOURCE_COMMITTED'
    need(result.endswith(status),'Check source transaction state before any further action')
    print(status,flush=True)
    activation_checks(d,work,meta,rollback)


def activation_checks(d,work,meta,rollback):
    _, state, tx = paths(meta['id'])
    need(d.digest(state+'/pending')==meta['pending'])
    d.shell('test -f /data/rockbox-zx300/enabled\ntest ! -e '+state+'/enabled.saved\n'
            '$B grep -Eq "^/emmc@android /system ext4 ro," /proc/mounts\n'
            'cd /\n$B sha256sum -c /'+CHECKS+' >/dev/null',600)
    for i,row in enumerate(meta['rows']):
        need(d.digest('/'+row['path']) == row['before' if rollback else 'after'])
        if not rollback:
            need(d.digest(tx+'/backup/'+str(i))==row['before'])
    if not rollback:
        need(d.digest(tx+'/state') == sha(b'committed\n'))
    tag = 'rollback' if rollback else 'apply'
    marker(work,tag+'-checked',sha(readfile(work/'plan.json')).encode())


def restart(d,work,rollback):
    prev,meta = load_plan(d,work)
    tag = 'rollback' if rollback else 'apply'
    requested = json.loads(readfile(work/(tag+'-requested')))
    need(not (work/(tag+'-reboot')).exists(),'Activation already requested')
    need(d.shell('cat /proc/sys/kernel/random/boot_id')==requested['boot'])
    activation_checks(d,work,meta,rollback)
    facts = basic(d)
    need(facts['model']==prev['profile']['model_id'] and facts['boot']==requested['boot'])
    d.shell('test "$($B cat /sys/class/power_supply/usb/online)" = 1')
    write_new(work/(tag+'-reboot'),canonical(requested))
    d.reboot()
    print('SOURCE_NORMAL_REBOOT_REQUESTED',flush=True)


def finish(d,work,rollback):
    prev,meta=load_plan(d,work)
    tag = 'rollback' if rollback else 'apply'
    requested = json.loads(readfile(work/(tag+'-requested')))
    _,state,tx = paths(meta['id'])
    boot = d.shell('cat /proc/sys/kernel/random/boot_id')
    need(str(uuid.UUID(boot))==boot and boot!=requested['boot'])
    if not rollback:
        header = 'ZXS-R1\n{id}\n{commit}\n{challenge}\n'.format(**meta)+meta['rows'][-1]['after']+'\n'
        receipt = d.files([state+'/result'])[0]
        need(receipt.startswith(header.encode()) and d.digest(state+'/result')==sha(receipt))
        verified_boot = receipt[len(header):].decode('ascii').strip()
        need(str(uuid.UUID(verified_boot))==verified_boot and verified_boot!=meta['boot'])
        need(receipt==(header+verified_boot+'\n').encode())
        if not (work/'result').exists():
            need(verified_boot==boot)
        marker(work,'result',receipt)
    activation_checks(d,work,meta,rollback)
    facts,count = check_prior(d,prev,meta['id'],meta)
    need(count==meta['transactions'] and facts['boot']==boot)
    d.shell('''test -n "$($B pidof HgrmMediaPlayerApp)"
pid=$($B cat /tmp/zx300-launcher.pid)
test "$($B readlink /proc/$pid/exe)" = /system/vendor/rockbox-zx300/launcher
test "$($B sha256sum /proc/$pid/exe | $B cut -d " " -f1)" = '''+meta['rows'][3]['before' if rollback else 'after'])
    history=sha(d.raw('TX=/none\n'+HISTORY_NATIVE))
    proof=dict(phase='rolled-back' if rollback else 'verified',id=meta['id'],
               parent=meta['parent'],source_commit=meta['commit'],history=history,
               installed=sha(readfile(work/'plan.json')),system_backup=meta['system_backup'])
    marker(work,tag+'-verified.json',canonical(proof))
    print('SOURCE_FINAL',proof['phase'],'checked',len(prev['files']),'RX',count,flush=True)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action',choices=['prepare','apply','resume-staged','restart','verify','rollback','restart-old','verify-old'])
    ap.add_argument('--adb',type=Path,required=True)
    ap.add_argument('--work',type=Path,required=True)
    ap.add_argument('--build',type=Path)
    ap.add_argument('--commit')
    parent=ap.add_mutually_exclusive_group()
    parent.add_argument('--after-rollback',type=Path)
    parent.add_argument('--after-verified',type=Path)
    ap.add_argument('--with-pan',action='store_true',help='Also replace the two PAN clients on a verified source installation')
    ap.add_argument('--skip-system-backup',action='store_true')
    args=ap.parse_args()
    if args.with_pan and (args.action!='prepare' or not args.after_verified):
        ap.error('--with-pan is only valid for prepare with --after-verified')
    d=unique(args.adb.absolute())
    work=args.work.resolve()
    if args.action=='prepare':
        need(args.build and args.commit and args.skip_system_backup,'Explicit backup policy required')
        prepare(d,work,args.build.resolve(),args.commit,args.after_rollback,
                args.after_verified.resolve() if args.after_verified else None,with_pan=args.with_pan)
    elif args.action=='resume-staged':
        resume_staged(d,work)
    elif args.action in ('apply','rollback'):
        migrate(d,work,args.action=='rollback')
    elif args.action.startswith('restart'):
        restart(d,work,args.action=='restart-old')
    else:
        finish(d,work,args.action=='verify-old')


if __name__=='__main__':
    main()
