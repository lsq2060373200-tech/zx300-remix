"""Build a checked, target-bound derivative of the pinned stock bootstrap.

Build-time only. Never activates USB or writes a block device on the host.
The original upstream UPG is validated and retained separately as provenance.
"""
import hashlib
import io
import re
import tarfile
from pathlib import Path
from sony_upg import pack, unpack

SOURCE_SHA = '563184a7d667af9e90ac707b614c3c826a73f8c838179c078d092367f0181391'
SCRIPT_SHA = '3d7bdf499a199b8a46cfd3cb5c32eb8aced4e0775c089190ff59711630c34f0c'
USERDATA_CALL = 'log "$(INITRD_UNPACKED=${INITRD_UNPACKED} LOG_FILE=${LOG_FILE} /bin/sh ${USERDATA_DIR}/run.sh)"'


def sha(data): return hashlib.sha256(data).hexdigest()


def replace_once(text, old, new):
    if text.count(old) != 1: raise ValueError('Upstream template changed: ' + old[:70])
    return text.replace(old, new, 1)


def checked_userdata(text):
    return replace_once(text, USERDATA_CALL, '''INITRD_UNPACKED="$INITRD_UNPACKED" LOG_FILE="$LOG_FILE" /bin/sh "$USERDATA_DIR/run.sh" > "$LOG_FILE.userdata" 2>&1
  userdata_rc=$?
  if test "$userdata_rc" -ne 0; then
    log "userdata failed: $userdata_rc; refusing boot packing and second activation"
    exit "$userdata_rc"
  fi''')


def checked_guard(lines, name='guard'):
    # Do not put the function in an `if`/`||` condition: Bash then suppresses
    # errexit throughout its body, including a subshell's explicit `set -e`.
    return '\n'.join([name+'() (', 'set -eu', *lines, ')', name,
                      'guard_rc=$?', 'test "$guard_rc" -eq 0 || exit "$guard_rc"'])


def checked_boot_writer(source, tx, identity_checks):
    source = replace_once(source, '\noptproc_for_updater\n',
                          '\n# Boot-only Remix bootstrap: do not invoke peripheral firmware updaters.\n')
    source = replace_once(source, 'if [ "$MD5_INFO" = "" ]; then',
                          'if [ "$MD5_INFO" = "" ]; then\n        exit 51 # never erase without a checked compressed image')
    before = ['B=/xbin/busybox', 'TX='+tx, *identity_checks,
              'test -d "$TX"', 'test ! -L "$TX"',
              'test ! -e "$TX/stage2-started"',
              '(cd "$TX"; $B sha256sum -c generated.sha256)',
              '$B cmp /contents/NW_WM_FW.UPG "$TX/generated.UPG"',
              'test "$($B head -c 7168000 /emmc@bootimg | $B sha256sum | $B cut -d \' \' -f1)" = 6cefc5634e849d13b86b23d0e2ea1be2b213131fd3eb401a5c4f6f1a124e4aac',
              'test "$($B stat -c %s "$TX/steps/3.updateBootImg/boot")" -le 16777216',
              '(cd "$TX"; $B sha256sum -c boot-after.sha256)',
              '$B touch "$TX/stage2-started"', '$B sync']
    after = '''B=/xbin/busybox
TX='''+tx+'''
size=$($B stat -c %s "$TX/steps/3.updateBootImg/boot")
expected=$($B sha256sum "$TX/steps/3.updateBootImg/boot" | $B cut -d ' ' -f1)
test "$($B head -c "$size" /emmc@bootimg | $B sha256sum | $B cut -d ' ' -f1)" = "$expected" || exit 52
$B touch "$TX/stage2-committed"
$B sync
exit 0'''
    source = replace_once(source, 'exit 0', after)
    return '#!/bin/sh\n'+checked_guard(before, 'boot_guard')+'\n'+source


def checked_stock_userdata(run, upstream_tar):
    """Keep the pinned upstream assets, but verify its otherwise unchecked writes."""
    run = replace_once(run, '/bin/sh ./run.sh', '''# Android init uses numeric AIDs; recovery name lookup is not authoritative.
$B sed -i 's/^user=system$/user=1000/;s/^group=system$/group=1000/;s/root:shell/0:2000/g' run.sh
/bin/sh ./run.sh''')
    targets = {
        'wampy': '/system/vendor/unknown321/bin/wampy',
        'upgtool-linux-arm5': '/system/vendor/unknown321/bin/upgtool-linux-arm5',
        'pstserver': '/system/vendor/unknown321/bin/pstserver',
        'libqeglfs.so': '/system/vendor/sony/plugins/platforms/libqeglfs.so',
        'libTunerPlayerService.so': '/system/vendor/sony/lib/libTunerPlayerService.so',
    }
    checks = []
    with tarfile.open(fileobj=io.BytesIO(upstream_tar)) as tar:
        for member in tar.getmembers():
            if member.name.startswith('lib') and member.isfile() and member.name not in targets:
                targets[member.name] = '/system/vendor/unknown321/lib/' + member.name
        for name, target in sorted(targets.items()):
            content = tar.extractfile(name).read()
            checks.append(f'test "$($B sha256sum {target} | $B cut -d \' \' -f1)" = {sha(content)}')
        for name in ('libMagick++-7.Q8HDRI.so', 'libMagickCore-7.Q8HDRI.so', 'libMagickWand-7.Q8HDRI.so', 'libjpeg.so.62.4.0'):
            checks.append(f'test "$($B stat -c %u:%g:%a /system/vendor/unknown321/lib/{name})" = 1000:1000:700')
        # Upstream VENDOR already ends in '/'; its literal symlink targets have '//'.
        for name, target in (('/system/vendor/unknown321/lib/libprotobuf.so.32', '/system/vendor/unknown321//lib/libprotobuf.so.32.0.12'),
                             ('/system/vendor/sony/lib/libprotobuf.so.32', '/system/vendor/unknown321//lib/libprotobuf.so.32.0.12'),
                             ('/system/vendor/unknown321/lib/libjpeg.so.62', '/system/vendor/unknown321//lib/libjpeg.so.62.4.0')):
            checks.append(f'test "$($B readlink {name})" = {target}')
    checks += ['test "$($B sha256sum /system/vendor/sony/plugins/platforms/libqeglfs.so_vendor | $B cut -d \' \' -f1)" = 3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7',
               '$B grep -q "^import init.wampy.rc$" "$INITRD_UNPACKED/init.rc"',
               '$B cmp init.wampy.rc "$INITRD_UNPACKED/init.wampy.rc"']
    return replace_once(run, '$B touch "$BACKUP/wampy-installed"', '\n'.join(checks) + '\n$B touch "$BACKUP/wampy-installed"')


def stock_backup_guard():
    """Run in the checked read-only stock guard, before any Wampy writes."""
    return r'''test ! -e "$TX/system-before.img"
test ! -L "$TX/system-before.img"
test ! -e "$TX/system-before.sha256"
test ! -L "$TX/system-before.sha256"
original=$($B sha256sum /emmc@android | $B cut -d ' ' -f1)
test "${#original}" = 64
case "$original" in *[!0-9a-f]*) exit 45;; esac
$B dd if=/emmc@android of="$TX/system-before.img" bs=1048576
test "$($B stat -c %s "$TX/system-before.img")" = 838860800
test "$($B sha256sum "$TX/system-before.img" | $B cut -d ' ' -f1)" = "$original"
(set -C; $B printf '%s  system-before.img\n' "$original" > "$TX/system-before.sha256")
$B sync
(cd "$TX"; $B sha256sum -c system-before.sha256)'''.splitlines()


def build(original, run_stock, enable_adb, *, identity, device_sha256, recovery, stock, history, system_backup=False,
          restored=None, factory=None):
    from sony_models import MODEL, model_info
    model = factory['model_id'] if factory is not None else (restored['profile']['model_id'] if restored is not None else MODEL)
    model_info(model)
    if not re.fullmatch('[0-9a-f]{16}', identity) or not re.fullmatch('[0-9a-f]{64}', device_sha256):
        raise ValueError('Invalid target identity')
    if sha(original) != SOURCE_SHA: raise ValueError('Pinned upstream bootstrap mismatch')
    entries = unpack(original)
    script = entries[0].rstrip(b'\0').decode()
    if sha(script.encode()) != SCRIPT_SHA: raise ValueError('Upstream script mismatch')
    tx = '/contents/ZX300-FIRST-' + identity
    for p,h in {**recovery, **stock}.items():
        if not re.fullmatch(r'/[A-Za-z0-9_./@-]+', p) or '..' in p or not re.fullmatch('[0-9a-f]{64}', h):
            raise ValueError('Unsafe interface binding')
    required = {'/xbin/busybox', '/bin/nvpflag', '/bin/nvpstr', '/bin/fwpchk', '/emmc@recovery', '/install_update_script/icx_start_update.sh'}
    if not required <= recovery.keys(): raise ValueError('Missing recovery bindings')
    if not {'/system/vendor/sony/bin/HgrmMediaPlayerApp', '/system/vendor/sony/plugins/platforms/libqeglfs.so', '/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg'} <= stock.keys():
        raise ValueError('Missing clean-stock bindings')
    run = run_stock.decode().replace('\r\n', '\n')
    workdir = '/opt2/zx300-first-'+identity
    if factory is not None:
        from stock_contract import factory_guards, factory_workdir, STOCK, RECOVERY
        if (restored is not None or history or stock != STOCK or recovery != RECOVERY
                or identity != factory['id'] or device_sha256 != factory['device_sha256']
                or system_backup != (factory['policy']=='full')):
            raise ValueError('Unverified factory source')
        clean_checks = factory_guards(factory)
        # This changes the generated factory UPG. Ship under a new version:
        # existing transactions must be verified with their original package.
        workdir = factory_workdir(identity)
        script = replace_once(script, 'mount -o remount,rw,noatime /opt2',
                              ': # Use the verified recovery tmpfs without remounting option2.')
        script = replace_once(script, '${MKDIR} -p "${WORKDIR}"',
                              '(umask 077; ${MKDIR} "${WORKDIR}") || exit 41')
    if restored is not None:
        from stock_contract import restore_guards, STOCK, RECOVERY
        if stock != STOCK or recovery != RECOVERY or history or device_sha256 != restored['profile']['device_sha256']:
            raise ValueError('Restored source mismatch')
        # The original setup token remains evidence of the first installation.
        run = replace_once(run, 'TOKEN=/contents/.zx300-remix-setup-token', 'TOKEN='+tx+'/challenge')
    run = checked_stock_userdata(run, entries[9])
    run = replace_once(run, 'test "$($B sha256sum "$UPG" | $B cut -d \' \' -f1)" = '+SOURCE_SHA,
                       '$B cmp "$UPG" '+tx+'/bootstrap.UPG')
    script = checked_userdata(script)
    # The original script inferred local storage availability from the
    # optional Windows icon file. Check this transaction's on-volume file,
    # verified below against the mounted update image, instead.
    script = replace_once(script, 'USB_MOUNTED_FILE="/contents/DevIcon.fil"',
                          'USB_MOUNTED_FILE="'+tx+'/bootstrap.UPG"')
    script = replace_once(script, 'WORKDIR=/opt2/workdir', 'WORKDIR='+workdir)
    # run-stock expects the fixed upstream scratch location. Pass its actual
    # location explicitly, while preserving the source's boot backup behavior.
    run = run.replace('/opt2/workdir/boot', workdir+'/boot')
    userdata = io.BytesIO()
    with tarfile.open(fileobj=userdata, mode='w') as tar:
        for name, content in [('run.sh', run.encode()), ('enable-adb.sh', enable_adb.replace(b'\r\n', b'\n'))]:
            item=tarfile.TarInfo(name);item.size=len(content);item.mode=0o755;tar.addfile(item, io.BytesIO(content))
    data=userdata.getvalue()
    script = replace_once(script, 'TEMPDIR="/contents/steps"', 'TEMPDIR="'+tx+'/steps"')
    script = replace_once(script, 'LOG_FILE=/contents/upgrade.log', 'LOG_FILE='+tx+'/bootstrap.log')
    script = replace_once(script, 'USERDATA_DIR="/contents/userdata"', 'USERDATA_DIR="'+tx+'/userdata"')
    script = replace_once(script, '${RM} -r ${WORKDIR}', 'test ! -e "$WORKDIR" || exit 41')
    old='''  if test -f ${USERDATA_CONTENTS}; then
    USERDATA=${USERDATA_CONTENTS}
    log "using ${USERDATA_CONTENTS} as data source"
  else
    fwpchk -f $FWUP_FILE_PATH -9 ${USERDATA}
    ${CHMOD} 0644 ${USERDATA}
  fi'''
    new=f'''  USERDATA="{tx}/embedded-userdata.tar"
  fwpchk -f "$FWUP_FILE_PATH" -10 "$USERDATA" || exit 42
  test "$(/xbin/busybox head -c {len(data)} "$USERDATA" | /xbin/busybox sha256sum | /xbin/busybox cut -d ' ' -f1)" = {sha(data)} || exit 43'''
    script = replace_once(script, old, new)
    # No external archive selection is left in this pinned bootstrap. A
    # previous package's unused regular file must never be read or removed.
    script = replace_once(script, 'USERDATA_CONTENTS="/contents/userdata.tar.gz"', ': # embedded input only')
    if 'USERDATA_CONTENTS' in script or '/contents/userdata.tar.gz' in script:
        raise ValueError('Unexpected external bootstrap input')
    script = replace_once(script, '${RM} -r "${USERDATA_DIR}"', ': # preserve userdata evidence')
    script = replace_once(script, '${RM} -r "${USERDATA}"', ': # preserve embedded userdata')
    script = replace_once(script, '${RM} -r "${TEMPDIR}"', ': # preserve bootstrap steps and original boot')
    script = script.replace('exit 0', 'exit 42')
    identity_checks=[
            'test "$($B id -u)" = 0',
            '$B grep -Eq "(^| )icx_pm_helper.icx_modelid='+model+'( |$)" /proc/cmdline',
            'serial=$($B sed -n "s/.*androidboot.serialno=\\([^ ]*\\).*/\\1/p" /proc/cmdline)',
            'test "$($B printf %s "$serial" | $B sha256sum | $B cut -d \' \' -f1)" = '+device_sha256]
    for p,h in sorted(recovery.items()): identity_checks.append(f'test "$($B sha256sum {p} | $B cut -d \' \' -f1)" = {h}')
    guards=['B=/xbin/busybox', 'TX='+tx, *identity_checks]
    guards += ['test -d "$TX"', 'test ! -L "$TX"', 'test ! -e "$TX/bootstrap.log"',
               'test -f /contents/NW_WM_FW.UPG', 'test -f "$TX/bootstrap.UPG"',
               'test ! -L /contents/NW_WM_FW.UPG', 'test ! -L "$TX/bootstrap.UPG"',
               '$B cmp /contents/NW_WM_FW.UPG "$TX/bootstrap.UPG"',
               'test ! -e /contents/userdata', 'test ! -L /contents/userdata.tar.gz',
               'test ! -e /contents/userdata.tar.gz || test -f /contents/userdata.tar.gz', 'test ! -e /contents/steps',
               'test ! -e /opt2/stock/conf_bk',
               'test "$($B head -c 7168000 /emmc@bootimg | $B sha256sum | $B cut -d \' \' -f1)" = 6cefc5634e849d13b86b23d0e2ea1be2b213131fd3eb401a5c4f6f1a124e4aac',
               'test ! -L /system', 'test ! -L /data', '$B mkdir -p /system /data',
               '$B mount -t ext4 -o ro /emmc@android /system',
               'trap \'$B umount /data 2>/dev/null; $B umount /system\' EXIT',
               '$B mount -t ext4 -o ro /emmc@usrdata /data',
               *(clean_checks if factory is not None else
                 restore_guards(restored, identity, system_backup) if restored is not None else
                 ['test ! -e /data/zx300-remix-first', 'test ! -e /data/rockbox-zx300']),
               'test ! -e /system/vendor/rockbox-zx300', 'test ! -e /system/vendor/unknown321']
    for p,h in sorted(stock.items()): guards.append(f'test "$($B sha256sum {p} | $B cut -d \' \' -f1)" = {h}')
    for p,h in sorted(history.items()):
        if not re.fullmatch(r'ZX300-FW-[0-9a-f]{16}/[A-Za-z0-9_./-]+', p) or '..' in p or not re.fullmatch('[0-9a-f]{64}',h):
            raise ValueError('Unsafe retained history')
        guards.append(f'test "$($B sha256sum /contents/{p} | $B cut -d \' \' -f1)" = {h}')
    if system_backup:guards.extend(stock_backup_guard())
    script = '#!/bin/sh\n'+checked_guard(guards)+'\n'+script
    # Persist the generated image and container before arming the second stage.
    # Its stock writer still performs the actual compressed partition write.
    record = f'''TX={tx}
test ! -e "$TX/generated.UPG" || exit 53
/xbin/busybox cp "$FWUP_FILE_PATH" "$TX/generated.UPG" || exit 53
/xbin/busybox cmp "$FWUP_FILE_PATH" "$TX/generated.UPG" || exit 53
(cd "$TX"; /xbin/busybox sha256sum generated.UPG > generated.sha256; /xbin/busybox sha256sum steps/3.updateBootImg/boot > boot-after.sha256) || exit 53
/xbin/busybox sync
clean'''
    script=replace_once(script, '\nclean\n', '\n'+record+'\n')
    entries[8]=checked_boot_writer(entries[8].split(b'\0')[0].decode(), tx, identity_checks).encode()
    result=pack([script.encode()] + entries[1:] + [data])
    if not unpack(result)[0].startswith(script.encode()): raise ValueError('Bootstrap roundtrip mismatch')
    return result, data, script
