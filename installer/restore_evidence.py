"""Read-only verification of a local Sony 2.02 restore record and RX receipts.

The local record must come from a previously verified restore on this PC.
Integrity and internal consistency are not authentication of an arbitrary
directory. Compare the returned hashes to the independent player evidence,
check live interfaces against the supported catalogue, and recheck backups on
the player before selecting a route. No installation or device access here.
"""
import hashlib
import json
import math
import os
from pathlib import Path
import re
import stat
import uuid

if __package__:
    from .distribution_admission import NORMAL, RECOVERY
    from .first_install.layout import MODEL_IDS
else:
    from distribution_admission import NORMAL, RECOVERY
    from first_install.layout import MODEL_IDS


OFFICIAL = 'a7be1b14505a50338caeb5c613a04aa93cdb2f219eb2b97f0243322ffb7d5a68'
SYSTEM = '7f49ad3c7740bfac35d5dc815d8dc1b529b90d682638adfc8f66111d30f832f7'
IMAGE = '6cefc5634e849d13b86b23d0e2ea1be2b213131fd3eb401a5c4f6f1a124e4aac'
# Official image followed by zeroes to the end of a 16 MiB boot partition.
BOOT = '7737764598a411c4c245356fb4a12ac2bf36711d7f00f195fe1c439bdb8deade'
BOOT_BYTES = 16777216
POLICIES = ('full', 'explicit-skip')
LINKS = {
    '/system/vendor/unknown321/lib/libjpeg.so.62': '/system/vendor/unknown321/lib/libjpeg.so.62.4.0',
    '/system/vendor/unknown321/lib/libprotobuf.so.32': '/system/vendor/unknown321/lib/libprotobuf.so.32.0.12',
}
FIRST = '/data/zx300-remix-first/'
NATIVE = '/data/zx300-remix-native/'
CHECKS = '/system/vendor/rockbox-zx300/firmware-checksums.sha256'


def _require(ok):
    if not ok:
        raise ValueError('Inconsistent restoration evidence')


def _hash(raw):
    return hashlib.sha256(raw).hexdigest()


def _hex(value, length=64):
    _require(isinstance(value, str) and re.fullmatch('[0-9a-f]{%d}' % length, value))
    return value


def _lines(raw, count):
    _require(type(raw) is bytes and len(raw) <= 1024 and raw.endswith(b'\n'))
    lines = raw[:-1].decode('ascii').split('\n')
    _require(len(lines) == count)
    return lines


def _verify_rx(ident, usb_hash, request, result, confirmed, state, policy, pending, backups, boot):
    _hex(ident, 16)
    _hex(usb_hash)
    kind, tx, nonce, mode, usb, upg = _lines(request, 6)
    _require((kind, tx, usb) == ('RX1', ident, usb_hash))
    _require(mode in POLICIES and _lines(policy, 1) == [mode])
    _require(type(state) is bytes and state == b'committed\n')
    _require(type(confirmed) is bytes and result == confirmed)
    kind, tx, challenge, status, manifest = _lines(result, 5)
    _require((kind, tx, challenge, status) == ('RXR1', ident, nonce, 'verified'))
    return _private(ident, nonce, manifest, mode, upg, pending, backups, boot)


def _private(ident, nonce, manifest, mode, upg, pending, backups, boot):
    _require(mode in POLICIES)
    kind, tx, challenge, proof, checks = _lines(pending, 5)
    _require((kind, tx, challenge, proof) == ('RXP1', ident, nonce, manifest))
    boot_hash = _hex(_lines(boot, 1)[0])
    _require(type(backups) is bytes and len(backups) <= 4194304 and backups.endswith(b'\n'))
    rows = backups[:-1].decode('ascii').split('\n')
    base = '  /contents/RX' + ident + '/'
    _require(rows[0] == boot_hash + base + 'boot-before.img')
    if mode == 'full':
        _require(len(rows) > 1 and rows[-1][64:] == base + 'system-before.img')
        _hex(rows.pop()[:64])
    # Only files with a predecessor have backup rows. Indices may have gaps.
    previous = -1
    for row in rows[1:]:
        _hex(row[:64])
        match = re.fullmatch(re.escape(base) + r'backup/(0|[1-9][0-9]{0,5})', row[64:])
        _require(match and int(match[1]) > previous)
        previous = int(match[1])
    return dict(nonce=_hex(nonce), manifest=_hex(manifest), upg=_hex(upg), checks=_hex(checks),
                backups=_hash(backups), policy=mode, boot=boot_hash)


def verify_rx(ident, usb_hash, request, result, confirmed, state, policy, pending, backups, boot):
    """Validate exact LF-terminated records. The caller verifies the listed file bytes."""
    try:
        return _verify_rx(ident, usb_hash, request, result, confirmed, state, policy, pending, backups, boot)
    except (ValueError, TypeError, IndexError):
        raise ValueError('RX evidence mismatch') from None


def _plain(path):
    info = path.lstat()
    _require(not stat.S_ISLNK(info.st_mode) and not getattr(info, 'st_file_attributes', 0) & 0x400)
    return info


def _stamp(info):
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns


def _read(path, limit=4194304, digest=False, size=None):
    before = _plain(path)
    _require(stat.S_ISREG(before.st_mode) and before.st_size <= limit)
    _require(size is None or before.st_size == size)
    with path.open('rb') as stream:
        _require(_stamp(os.fstat(stream.fileno())) == _stamp(before))
        if digest:
            h = hashlib.sha256()
            for block in iter(lambda: stream.read(1024 * 1024), b''):
                h.update(block)
            result = h.hexdigest()
        else:
            result = stream.read(limit + 1)
            _require(len(result) == before.st_size)
    _require(_stamp(_plain(path)) == _stamp(before))
    return result


def _unique(items):
    result = dict(items)
    _require(len(items) == len(result))
    return result


def _decode(raw):
    value = json.loads(raw.decode('utf-8'), object_pairs_hook=_unique)
    _require(isinstance(value, dict))
    return value


def _snapshot(journal, phase):
    # Reproduce the two Windows text-mode snapshots sent to the restore directory.
    state = dict(journal)
    state.pop('stock_boot')
    state['phase'] = phase
    state['events'] = state['events'][:1 + [row['phase'] for row in state['events']].index(phase)]
    if phase == 'official-prepared':
        state['activation_count'] = 0
        state.pop('prepared_sha256')
    return _hash(json.dumps(state, ensure_ascii=False, indent=2).replace('\n', '\r\n').encode())


def _metadata(j, p, v):
    _require(type(j['schema']) is int and j['schema'] == 1 and j['phase'] == 'stock-verified')
    _require(type(j['activation_count']) is int and j['activation_count'] == 1)
    _require(j['format'] is False and j['stock_first_test'] is False)
    _require(re.fullmatch('[0-9a-f]{16,32}', j['id']) and j['remote'] == '/contents/ZX300-RESTORE-' + j['id'])
    _require(j['official_upg'] == v['official_upg'] == OFFICIAL)
    _require(j['system_backup'] == v['full_system_backup'] and j['system_backup'] in POLICIES)
    _require(j['stock_boot'] == v['boot'] != j['before_boot'])
    for boot in (j['stock_boot'], j['before_boot']):
        _require(str(uuid.UUID(boot)) == boot and uuid.UUID(boot).int)
    events = j['events']
    _require(isinstance(events, list) and 9 <= len(events) <= 1024)
    times = [row['time'] for row in events]
    _require(all(type(t) in (float, int) and math.isfinite(t) for t in times) and times == sorted(times))
    phases = [row['phase'] for row in events]
    _require(phases == ['preflight-verified'] + ['backing-up'] * (len(events) - 8) + [
        'backups-verified', 'retiring-public-assets', 'staging-official',
        'official-prepared', 'official-staged', 'official-activation-requested', 'stock-verified'])
    _require(_snapshot(j, 'official-prepared') == j['prepared_sha256'])
    _require(p['history_schema'] == 2 and p['model_id'] in MODEL_IDS)
    _hex(p['device_sha256'])
    _hex(p['usb_serial_sha256'])
    _hex(p['installed_receipt_sha256'])
    _require(_hex(p['id'], 16) != _hex(j['prior'], 16))
    for key, required in (('normal', NORMAL), ('recovery', RECOVERY)):
        _require(set(p[key]) == required)
        for value in p[key].values():
            _hex(value)
    _require(p['normal']['/emmc@bootimg'] == j['boot_backup_sha256'])
    _require(v['passed'] is True and v['stock_version'] == '2.02')
    _require('NW-' + v['stock_model'] == MODEL_IDS[p['model_id']])
    _require(v['system_bytes'] == p['system_bytes'] == 838860800 and v['system_sha256'] == SYSTEM)
    _require(v['boot_image_sha256'] == IMAGE and v['boot_image_bytes'] == 7168000)
    _require(v['boot_partition_sha256'] == BOOT and v['boot_partition_bytes'] == BOOT_BYTES)
    _require(v['interfaces'] == 8 and v['sony_log'] == 'COMPLETE' and v['system_mount'] == 'read-only')
    _require(v['new_remix_installed'] is False and v['stock_first_test'] is False)
    _require(v['music_filename_size_inventory'] == 'unchanged')
    _require(v['old_transactions'] == 'retained at original paths; receipt history unchanged')
    _require(v['private_data'] == 'retained and hash verified; not privacy-erased')


def _history(raw, prior_id):
    _require(raw.endswith(b'\n'))
    rows = raw[:-1].decode('ascii').split('\n')
    _require(rows == sorted(rows))
    roots, markers, types = set(), {}, 0
    for row in rows:
        if row in ('directory', 'regular file', 'regular empty file'):
            types += 1
        elif row.startswith('/'):
            _require(re.fullmatch(r'/(?:data|contents)/[A-Za-z0-9._+-]+', row) and row not in roots)
            roots.add(row)
        else:
            digest, path = row.split('  ', 1)
            _require(re.fullmatch(r'/(?:data|contents)/[A-Za-z0-9._+/-]+', path))
            _require(not {'', '.', '..'}.intersection(path.split('/')[1:]))
            _require(path not in markers and '/'.join(path.split('/')[:3]) in roots)
            markers[path] = _hex(digest)
    _require(types == len(roots))
    packages = set()
    saved = set()
    requests = set()
    for root in roots:
        if root.startswith('/contents/RX'):
            packages.add(_hex(root[len('/contents/RX'):], 16))
            _require(markers[root + '/state'] == _hash(b'committed\n'))
            _require(root + '/result.txt' in markers)
        if root.startswith('/data/zx300-remix-verified-'):
            saved.add(_hex(root[len('/data/zx300-remix-verified-'):], 16))
            _require(root + '/pending' in markers)
        if root.startswith('/contents/ZX300-Remix.request.'):
            requests.add(_hex(root[len('/contents/ZX300-Remix.request.'):], 16))
            _require(root in markers)
        if root.startswith('/contents/ZX300-FIRST-'):
            _hex(root[len('/contents/ZX300-FIRST-'):], 16)
            _require(root + '/stage2-started' in markers and root + '/stage2-committed' in markers)
    # HISTORY_NATIVE omits the original unsuffixed request and the current
    # native state directory. Every successor has its own named request.
    _require(prior_id in packages and saved == packages - {prior_id})
    _require(requests <= packages and len(packages - requests) <= 1)
    if len(packages) > 1:
        _require(prior_id in requests)
    return markers


def _inventory(root, inventory, symlinks, j, v):
    _require(0 < len(inventory) == j['backup_files'] <= 100000)
    _require(len({name.casefold() for name in inventory}) == len(inventory))
    _require(set(symlinks) == set(LINKS))
    for alias, target in LINKS.items():
        _require(symlinks[alias].replace('//', '/') == target and target in inventory and alias not in inventory)
    retired = j['retired_public_assets']
    _require(isinstance(retired, dict))
    for path, digest in retired.items():
        _require(path.startswith('contents/.astrapod-zx300/fonts-r14/'))
        _require(inventory['/' + path] == digest)
    count = sum(k.startswith(('/data/', '/contents/')) and k[1:] not in retired for k in inventory)
    _require(v['private_files'] == count)
    # Only open entries found in the checked directory tree. Never resolve a
    # user-controlled manifest path as a local path or follow a reparse point.
    seen = set()

    def walk(folder, prefix, depth):
        _require(depth < 64 and stat.S_ISDIR(_plain(folder).st_mode))
        with os.scandir(folder) as entries:
            for entry in entries:
                path = Path(entry.path)
                name = prefix + '/' + entry.name
                if stat.S_ISDIR(_plain(path).st_mode):
                    walk(path, name, depth + 1)
                else:
                    _require(name in inventory and name not in seen)
                    _require(_read(path, 2**32, digest=True) == inventory[name])
                    seen.add(name)

    walk(root, '', 0)
    _require(seen == inventory.keys())


def _prior(files, j, p, inv, markers):
    prior = p['release']['prior']
    ident = j['prior']
    _require(prior['id'] == ident and prior['upg'] == j['prior_upg'])
    _require(prior['checks'] == inv[CHECKS])
    _require(inv[FIRST + 'receipt.json'] == markers[FIRST + 'receipt.json'] == p['installed_receipt_sha256'])
    _require(inv[FIRST + 'complete'] == markers[FIRST + 'complete'] == _hash(b''))
    _require(FIRST + 'rolled-back' not in inv and FIRST + 'rolled-back' not in markers)
    for path, digest in p['normal'].items():
        if path in inv:
            _require(inv[path] == digest)
    receipt = _decode(_read(files / 'data/zx300-remix-first/receipt.json', 16384))
    _require(receipt['schema'] == 2 and receipt['device_sha256'] == p['device_sha256'])
    _require(receipt['model_id'] == p['model_id'])
    _require(re.fullmatch('[0-9]{8}-[0-9]{6}-[0-9a-f]{8}', receipt['transaction']))
    _require(receipt['backup'] == '/contents/ZX300-Remix-Backups/' + receipt['transaction'])
    _require(_read(files / 'data/zx300-remix-first/backup', 256).decode('ascii').strip() == receipt['backup'])
    mode = prior['policy']
    request = 'RX1\n{id}\n{nonce}\n{policy}\n{usb}\n{upg}\n'.format(usb=p['usb_serial_sha256'], **prior).encode()
    result = 'RXR1\n{id}\n{nonce}\nverified\n{manifest}\n'.format(**prior).encode()
    tx = '/contents/RX' + ident
    _require(markers[tx + '/result.txt'] == _hash(result) and markers[tx + '/state'] == _hash(b'committed\n'))
    request_name = '/contents/ZX300-Remix.request.' + ident
    if request_name in markers:
        _require(markers[request_name] == _hash(request))
    # The restore record has digests of the predecessor and copies of its
    # private state. Live request/confirmation and backup bytes are separate
    # inputs to verify_rx and the device-side checks, never inferred here.
    saved = files / 'data/zx300-remix-native'
    values = _private(ident, prior['nonce'], prior['manifest'], mode, prior['upg'],
                      _read(saved / 'pending', 217), _read(saved / 'backups.sha256'),
                      _read(saved / 'boot.sha256', 65))
    _require(values.pop('boot') == j['boot_backup_sha256'] and dict(values, id=ident) == prior)


def _load(directory):
    root = Path(os.path.abspath(directory))
    _require(not str(root).startswith(('\\\\', '//')))
    if os.name == 'nt':
        import ctypes
        _require(ctypes.windll.kernel32.GetDriveTypeW(root.anchor) in (2, 3))
    for folder in reversed((root,) + tuple(root.parents)):
        _require(stat.S_ISDIR(_plain(folder).st_mode))
    raw_j = _read(root / 'journal.json')
    raw_p = _read(root / 'profile.json', 65536)
    raw_v = _read(root / 'stock-verification.json', 65536)
    j, p, v = map(_decode, (raw_j, raw_p, raw_v))
    _metadata(j, p, v)
    raw_h = _read(root / 'history-before.txt')
    _require(_hash(raw_h) == p['history_sha256'] == j['history_sha256'])
    markers = _history(raw_h, j['prior'])
    inventory = _read(root / 'backup-inventory.json', 32 * 1024**2)
    links = _read(root / 'backup-symlinks.json', 65536)
    _require(_hash(inventory) == j['backup_inventory_sha256'] and _hash(links) == j['symlinks_sha256'])
    _require(_read(root / 'boot-before.img', BOOT_BYTES, True, BOOT_BYTES) == j['boot_backup_sha256'])
    _require(_read(root / 'prior-remix.UPG', 2**30, True) == j['prior_upg'])
    _require(_read(root / 'music-before.txt', 64 * 1024**2, True) == j['music_catalog_sha256'])
    log = _read(root / 'sony-update.log')
    _require(log != _read(root / 'sony-update-before.log'))
    latest = log.rpartition(b'------ START FW UPDATE ------')
    _require(latest[1] and b'PARTITION=android ORDER=6' in latest[2])
    _require(b'MD5_INFO=838860800 d147aabde49e1b4de3dc34ff0c54d3cb system.img' in latest[2])
    _require(b'------ UPDATED!! ------' in latest[2] and latest[2].rfind(b'COMPLETE') > latest[2].rfind(b'FAIL'))
    inv = _decode(inventory)
    _inventory(root / 'files', inv, _decode(links), j, v)
    _prior(root / 'files', j, p, inv, markers)
    _require(raw_j == _read(root / 'journal.json') and raw_p == _read(root / 'profile.json', 65536)
             and raw_v == _read(root / 'stock-verification.json', 65536))
    return dict(profile=p, journal=j, verification=v, verification_sha256=_hash(raw_v),
                history_sha256=_hash(raw_h), profile_sha256=_hash(raw_p),
                prepared_sha256=j['prepared_sha256'], activation_sha256=_snapshot(j, 'official-activation-requested'))


def load_restore(directory):
    """Return validated local evidence only. Never print backup names or identifiers."""
    try:
        return _load(directory)
    except (OSError, ValueError, TypeError, AttributeError, KeyError, IndexError, RecursionError, OverflowError):
        raise ValueError('Local restore evidence could not be verified') from None
