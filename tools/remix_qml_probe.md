# Remix QML probe (no Wampy qeglfs)

This is the B-route replacement for the old Wampy `libqeglfs` probe. The stock
Sony `libqeglfs.so` (SHA-256 `3940ef43...`) remains installed. The Remix probe
is preloaded into `HgrmMediaPlayerApp` together with the player bridge.

## Files

- `src/tools/remix_qml_probe.cpp` — source of `libremix_qml_probe.so`.
- `src/tools/zx300_sony_cloud_entry_remix_probe.sh` — deployed
  `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` variant.
- `src/tools/hgrm_bridge_launch_remix_probe.sh` — deployed
  `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` variant that preloads
  both `libzx300_player_bridge.so` and `libremix_qml_probe.so`.

## How it works

- A `Q_COREAPP_STARTUP_FUNCTION` registers after Qt's application object exists.
- A detached worker thread polls the trigger file. It posts a custom `QEvent`
  to a `QObject` that lives on the Qt main thread.
- The main-thread handler obtains the stock QML window/context with
  `QGuiApplication::allWindows()` and `qmlContext()`, checks that the context
  contains `swipeItem`, evaluates `/tmp/js` with `QQmlExpression`, and writes
  the returned readiness string to the result file.
- IPC is in `/tmp/zx300-qml-ipc/`:
  - `trigger` — written by `sony-cloud-entry.sh` after `/tmp/js` is complete.
  - `result` — written by the probe with `ZX300_CLOUD_READY_<tag>` or an error.
- The entry script now waits for that result instead of logcat. No qeglfs hash
  check, qeglfs patch, or Wampy server is used.
- The entry script allows 20 seconds for the first, slow QML evaluation.

## Build

The build needs Qt 5.3.2 ARM headers and the armhf Qt/libc++ libraries from the
device. The reference build used Debian jessie `qtbase5-dev_5.3.2+dfsg-4+deb8u2_armhf.deb`
and `qtdeclarative5-dev_5.3.2-4_armhf.deb`, plus device library copies. Use any
local workspace paths for the `<qtbase>`, `<qtdeclarative>`, `<device libs>`,
`<libc++>` and `<libcxxrt>` placeholders below.

The successful command used Zig 0.14.1 as:

```sh
zig c++ -target arm-linux-gnueabihf.2.23 -shared -fPIC -std=gnu++11 -O2 \
  -Wno-enum-constexpr-conversion -Wno-gnu-inline-cpp-without-extern \
  -Wno-inconsistent-missing-override -Wno-deprecated-declarations \
  -I<qtbase>/usr/include/arm-linux-gnueabihf/qt5 \
  -I<qtbase>/usr/include/arm-linux-gnueabihf/qt5/QtCore \
  -I<qtbase>/usr/include/arm-linux-gnueabihf/qt5/QtGui \
  -I<qtdeclarative>/usr/include/arm-linux-gnueabihf/qt5 \
  -I<qtdeclarative>/usr/include/arm-linux-gnueabihf/qt5/QtQml \
  -I<qtdeclarative>/usr/include/arm-linux-gnueabihf/qt5/QtQuick \
  -DQT_CORE_LIB -DQT_GUI_LIB -DQT_QML_LIB \
  tools/remix_qml_probe.cpp \
  <device libs>/libQt5Core.so.5 <libQt5Gui.so.5 <libQt5Qml.so.5 \
  <libc++>/libc++.so.1.0 <libcxxrt>/libcxxrt.so.1 \
  -Wl,-rpath,/system/vendor/sony/lib:/system/lib:/lib \
  -o libremix_qml_probe.so
```

The unstripped reference-device build is 193,388 bytes, SHA-256
`e7569e980f2cdd038267aaa6d83710073c884b81977baa7d74e77517af57bca9`.
The repository asset is stripped with `zig objcopy --strip-all`: 25,732 bytes,
SHA-256 `37bcc5f9871e8c4439f653ec0515f4134b87dc82a1523a158db5826d7eb67356`.
`installer/remix.py` accepts both so the reference device can update without
first reinstalling the probe.

## Verification

- `/tmp/remix-qml-probe.log` showed `QCoreApplication startup`, `evaluating`,
  and `js ok result=ZX300_CLOUD_READY_<tag>`.
- The third Home icon (music note) appears and opens the NetEase music library.
- Bridge is healthy; libqeglfs is stock; no Wampy process is running.
- First evaluation takes about 10 seconds; after increasing the entry-script
  timeout to 20 seconds, one reboot produced exactly one injection.

## Integration status

The running device uses the probe and stock qeglfs. The source migration now:
- preloads the probe from `ZX300NativeUI` as well as the device bridge launcher;
- ships `resources/remix-qml-probe/libremix_qml_probe.so` in the first-install
  core package;
- changes the first-install transaction to replace the Wampy qeglfs with the
  stock vendor backup, back it up, and restore it on rollback;
- makes `installer/remix.py` require stock qeglfs and the probe.

The bootstrap still uses Wampy as its installation vehicle and to enable ADB.
After `first_install.py verify`, the `finalize` subcommand patches the boot
initrd to a Remix-only init service, removes the Wampy payload, and restores the
Sony `*_vendor` files while leaving the standard ADB configuration in place.
The legacy `nw_remix`/bootstrap routes and the on-device `sony-handoff.sh` are
not part of this migration yet.
