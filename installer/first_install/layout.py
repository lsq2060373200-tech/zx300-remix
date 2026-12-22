"""Fixed ownership boundaries. Never accept arbitrary destinations from a ZIP."""
from pathlib import PurePosixPath
SYSTEM_ROOTS = ['system/vendor/rockbox-zx300', 'system/vendor/sony/fonts-zx300']
CONTENT_ROOTS = ['contents/.wiliwili-zx300', 'contents/.astrapod-zx300/fonts-r14']
SYSTEM_FILES = ['system/vendor/sony/bin/ZX300NativeUI','system/vendor/sony/bin/ZX300NativeUI.mode',
 'system/vendor/sony/lib/libzx300_display_r7.so','system/vendor/sony/lib/libzx300_pacing.so']
FINALIZED='/data/zx300-remix-first/finalized'
WAMPY='system/vendor/unknown321/bin/wampy'
APPCFG='system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg'
QEGLFS='system/vendor/sony/plugins/platforms/libqeglfs.so'
QEGLFS_VENDOR=QEGLFS+'_vendor'
QEGLFS_WAMPY_SHA256='d7aab403c763b7e90e137c4eef31087853bbe00464c0308b4aa8a8fe03cc83e6'
QEGLFS_STOCK_SHA256='3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7'
ORIGINALS=[WAMPY,APPCFG,QEGLFS]
ROOTS=SYSTEM_ROOTS+CONTENT_ROOTS
REQUIRED=['system/vendor/rockbox-zx300/'+n for n in ['launcher','supervisor','payload.tar.gz','run.sh','remix-boot.sh',
 'sony-cloud-body.js','sony-cloud-entry.sh','sony-qt-probe-patch','sony-probe-send','wiliwili-controller',
 'libremix_qml_probe.so',
 'wiliwili-network-probe','network/client','network/cloud-music','network/cloud-player','network/state',
 'network/btmw-handoff','network/networkctl.sh','network/service.sh','network/restore.sh','network/watchdog.sh',
 'network/worker.sh','network/dhcp-hook.sh','network/stream_power.sh','network/ca.pem']]+SYSTEM_FILES+[WAMPY,
 'system/vendor/sony/fonts-zx300/NotoSansCJKsc-Regular.otf',
 # Local build: the wiliwili application/runtime is intentionally not installed.
 'contents/.astrapod-zx300/fonts-r14/26-noto-sans-medium.pbf']
MODEL_IDS={'0x23000004':'NW-ZX300A','0x23000006':'NW-ZX300','0x23000007':'NW-ZX300',
 # Local W1 build: Walkman One on ZX300 hardware reports the WM1Z model id.
 '0x21000008':'NW-ZX300A (Walkman One)'}
HASHES={
 '/system/vendor/sony/lib/libBtMw.so':'4d07f1c1080135253be96868a25ae7e6ae7694d73999a0a424d45f8081e1ef2e',
 # Walkman One uses a WM1Z-based SoundServiceFw on this device.
 '/system/vendor/sony/lib/libSoundServiceFw.so':'6cfb1d17860f7657fc5e19ddf41b03f98b33b16d230e0d15e591ade15e021d83',
}
def allowed(path):
 p=PurePosixPath(path)
 if str(p)!=path or p.is_absolute() or '..' in p.parts or any(not part for part in path.split('/')):return False
 if any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._+-' for c in path):return False
 return path in SYSTEM_FILES+[WAMPY] or any(path.startswith(r+'/') for r in ROOTS)

WAMPY_SHA256='d9837960e1c17adb9b205c80f36f8513f3c402abae99f598202e3aa6ec61c22d'
RADIO_MD5={'/system/bin/mtkbt':'dace380f89f0457688be1cf2ac50fb57',
 # Walkman One's Bluetooth driver on this device exports the same mtk_bt_*
 # symbols used by the PAN client.
 '/system/lib/libbtdrv.so':'26d40a33c7b4514712f1fe2de988e536'}
