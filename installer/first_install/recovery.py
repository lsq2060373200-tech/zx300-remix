"""Resume a proven pre-write first-install failure without reflashing Wampy.

The original receipt, stage script and coordinator journal remain evidence.
No state reset, arbitrary script execution or partial-install overwrite is allowed.
"""
from pathlib import Path
import hashlib
import json
import os
import re
import shlex
import tempfile

from .archive import inspect, file_sha
from .layout import WAMPY, APPCFG, QEGLFS, QEGLFS_WAMPY_SHA256, QEGLFS_STOCK_SHA256, WAMPY_SHA256
from .transaction import script, B
from .services import stop_wampy_script
from device_text import write_lf
from remix import require

STATE = '/data/zx300-remix-first'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def remote_hash(d, path):
    rows = [r.split() for r in d.shell(B+' sha256sum '+shlex.quote(path)).splitlines() if r.strip()]
    require(len(rows)==1 and len(rows[0])==2 and rows[0][1]==path and re.fullmatch('[0-9a-f]{64}', rows[0][0]), 'Invalid device checksum response')
    return rows[0][0]


def verify_files(d, expected):
    """Ignore transport blank lines only; reject wrong, missing or duplicate paths."""
    names = list(expected)
    for offset in range(0, len(names), 16):
        batch = names[offset:offset+16]
        result = d.shell(B+' sha256sum '+' '.join(shlex.quote(p) for p in batch))
        found = {}
        for line in result.splitlines():
            if not line.strip():
                continue
            row = line.split()
            require(len(row)==2 and re.fullmatch('[0-9a-f]{64}', row[0]) and row[1] in batch and row[1] not in found, 'Invalid/duplicate recovery checksum result')
            found[row[1]] = row[0]
        require(set(found)==set(batch), 'Incomplete recovery checksum result')
        require(all(found[p]==expected[p] for p in batch), 'Recovery payload or original file changed')


def receipt_for(d, bundle, root, model):
    require(root.is_dir() and not root.is_symlink(), 'Original entry backup directory is required; keep the failed transaction')
    p = root/'receipt.json'
    require(p.is_file() and not p.is_symlink() and p.stat().st_size<16384, 'Original receipt is missing or invalid')
    r = json.loads(p.read_text(encoding='utf-8'))
    require(r.get('schema')==2 and re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9a-f]{8}', r.get('transaction','')), 'Invalid original transaction')
    require(r.get('model_id')==model and r.get('device_sha256')==sha(d.prefix[-1].encode()), 'Receipt belongs to another player')
    require(r.get('bundle_sha256')==file_sha(bundle), 'Original full bundle bytes changed; retain the original prepared ZIP')
    require(r.get('backup')=='/contents/ZX300-Remix-Backups/'+r['transaction'], 'Invalid original device backup path')
    require(isinstance(r.get('originals'),dict) and set(r['originals'])=={'wampy','appcfg','qeglfs'}, 'Invalid original backup inventory')
    for name, digest in r['originals'].items():
        require(isinstance(digest,str) and re.fullmatch('[0-9a-f]{64}',digest), 'Invalid original checksum')
        p = root/name
        require(p.is_file() and not p.is_symlink() and file_sha(p)==digest, 'Original host entry backup changed')
    require(r['originals']['wampy']==WAMPY_SHA256, 'Original Wampy is not the pinned bootstrap')
    require(r['originals']['qeglfs']==QEGLFS_WAMPY_SHA256, 'Original libqeglfs is not the Wampy bootstrap library')
    return r


def completed(d, m, r, root):
    """Recognize an acknowledged or USB-interrupted success without re-executing."""
    d.shell('test -f '+STATE+'/complete && test ! -L '+STATE+' && test ! -e '+STATE+'/rolled-back && test ! -L '+STATE+'/rolled-back')
    require(d.shell('cat '+STATE+'/backup')==r['backup'], 'Installed transaction belongs to another backup')
    expected = {'/'+p:s['sha256'] for p,s in m['files'].items()}
    expected.update({r['backup']+'/'+n:h for n,h in r['originals'].items()})
    expected[STATE+'/receipt.json'] = sha(json.dumps(r).encode())
    expected['/'+WAMPY+'.zx300-original'] = r['originals']['wampy']
    expected['/'+QEGLFS] = QEGLFS_STOCK_SHA256
    original = (root/'appcfg').read_bytes()
    # Matches BusyBox sed, including preserving the original final newline.
    expected['/'+APPCFG] = sha(b'\n'.join(b'command: ZX300NativeUI' if line==b'command: HgrmMediaPlayerApp' else line for line in original.split(b'\n')))
    verify_files(d, expected)
    d.shell('test -f /data/rockbox-zx300/enabled && test ! -L /data/rockbox-zx300/enabled')


def guards(stage, r, m):
    """Repeat the immutable-input checks under the device transaction flock."""
    paths = [stage+'/payload/'+n for n in m['files']]
    sums = ''.join(s['sha256']+'  payload/'+n+'\n' for n,s in m['files'].items()).encode()
    expected = {stage+'/payload.sha256':sha(sums), stage+'/receipt.json':sha(json.dumps(r).encode()),
                '/'+WAMPY:r['originals']['wampy'], '/'+APPCFG:r['originals']['appcfg'],
                '/'+QEGLFS:r['originals']['qeglfs']}
    text = 'test ! -L "$STATE" && test ! -L "$BACKUP" && test ! -L "$STAGE"\n'
    text += 'test -d "$STAGE/payload" && test ! -L "$STAGE/payload"\n'
    text += 'test -z "$($B find "$STAGE/payload" ! -type d ! -type f)"\n'
    # An unlisted file would otherwise be copied by cp -R even if all sums pass.
    inventory = sha((''.join(p+'\n' for p in sorted(paths))).encode())
    text += 'test "$($B find "$STAGE/payload" -type f | LC_ALL=C $B sort | $B sha256sum | $B cut -d " " -f1)" = '+inventory+'\n'
    for p,h in expected.items():
        text += 'test -f '+shlex.quote(p)+' && test ! -L '+shlex.quote(p)+'\n'
        text += 'test "$($B sha256sum '+shlex.quote(p)+' | $B cut -d " " -f1)" = '+h+'\n'
    return text


def preserve(path, data):
    if path.exists() or path.is_symlink():
        require(path.is_file() and not path.is_symlink() and path.read_bytes()==data, 'Recovery evidence already exists with different contents')
    else:
        with path.open('xb') as f:
            f.write(data); f.flush(); os.fsync(f.fileno())


def resume(d, bundle, backup_dir, apply, check, storage_ready, idle):
    m = inspect(bundle)
    model = check(d,False); storage_ready(d)
    root = Path(backup_dir).expanduser().absolute()
    r = receipt_for(d,bundle,root,model)
    state = d.shell('if test -e '+STATE+' || test -L '+STATE+'; then echo present; else echo absent; fi')
    require(state in ('present','absent'), 'Uncertain device transaction state')
    if state=='present':
        # Any partial state fails the full verification. Never reset or overwrite it.
        completed(d,m,r,root)
        print('Original transaction is already complete; every payload and entry backup verified. No install script rerun.')
        return 'complete'
    check(d,True); idle(d)
    stage = '/contents/.zx300-remix-stage-'+r['transaction']
    d.shell('test -d '+stage+' && test ! -L '+stage+' && test ! -e '+r['backup']+' && test ! -L '+r['backup'])
    current = script(stage,r['backup'],m)
    # Recognize the exact published v0.5.5/v0.5.6 pre-service-guard script too.
    # These bytes are evidence only: execution always uses the current guards.
    legacy = current.replace(stop_wampy_script()+'\n','')
    old_hash = remote_hash(d,stage+'/transaction.sh')
    candidates = {}
    for text in (current,legacy):
        original = text.encode()
        for data in (original,original.replace(b'\n',b'\r\n')):
            candidates[sha(data)] = data
    require(old_hash in candidates, 'Staged script is not the original known installer; keep evidence and stop')
    guard = guards(stage,r,m)
    # Read-only preflight. The identical guards run again under flock before writing.
    d.shell('B='+B+'\nSTAGE='+stage+'\nSTATE='+STATE+'\nBACKUP='+r['backup']+'\nset -eu\n'+guard)
    verify_files(d,{stage+'/payload/'+n:s['sha256'] for n,s in m['files'].items()})
    for mount in ('/system','/contents'):
        need = sum(s['size'] for n,s in m['files'].items() if n.startswith(mount[1:]+'/'))+64*1024*1024
        free = int(d.shell(B+' df -k '+mount+' | '+B+" awk 'END{print $4}'"))*1024
        require(free>need, 'Not enough additional space for recovery on '+mount)
    if not apply:
        print('Resume preflight passed: original player, receipt, backups, unchanged entries and full staged payload verified. No device writes.')
        return 'prewrite'
    evidence = root/'recovery-lf'
    require(not evidence.is_symlink(), 'Recovery evidence directory cannot be a symlink')
    evidence.mkdir(mode=0o700,exist_ok=True)
    preserve(evidence/'failed-transaction.sh',candidates[old_hash])
    new = script(stage,r['backup'],m,preflight=guard)
    with tempfile.TemporaryDirectory() as tmp:
        tx = Path(tmp)/'resume-install-lf.sh'; write_lf(tx,new)
        record = {'schema':1,'transaction':r['transaction'],'device_sha256':r['device_sha256'],
                  'bundle_sha256':r['bundle_sha256'],'original_script_sha256':old_hash,'resume_script_sha256':file_sha(tx)}
        preserve(evidence/'preflight.json',(json.dumps(record,indent=2)+'\n').encode())
        preserve(evidence/'resume-install-lf.sh',tx.read_bytes())
        remote = stage+'/resume-install-lf.sh'
        d.shell('test ! -L '+remote+' && { test ! -e '+remote+' || test -f '+remote+'; }')
        d.push(tx,remote)
        require(remote_hash(d,remote)==file_sha(tx), 'Uploaded LF script checksum mismatch')
        print('Resuming the original staged transaction; Wampy/boot are not reflashed. Keep USB connected.',flush=True)
        result = d.shell(B+' sh '+remote)
        require('ZXREMIX_INSTALL_COMPLETE_REBOOT_REQUIRED' in result, 'No completion response; keep all journals and retry only through resume verification')
    completed(d,m,r,root)
    preserve(evidence/'verified.json',(json.dumps(record,indent=2)+'\n').encode())
    print('Recovered installation verified. Original failure evidence and stage retained; activation is handled by the original coordinator.')
    return 'installed'
