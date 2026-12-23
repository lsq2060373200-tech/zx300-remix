# Remix QML probe (no Wampy qeglfs)

This is the B-route replacement for the old Wampy `libqeglfs` probe. The stock
Sony `libqeglfs.so` (SHA-256 `3940ef43...`) remains installed. The Remix probe
is preloaded into `HgrmMediaPlayerApp` together with the player bridge.

## Files

- `src/tools/remix_qml_probe.cpp` — source of `libremix_qml_probe.so`.
- `src/tools/zx300_sony_cloud_entry.sh` — deployed
  `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` probe entry.
- `src/tools/zx300_sony_handoff.sh` — deployed
  `/system/vendor/rockbox-zx300/sony-handoff.sh` numeric dispatch entry.
- `src/tools/hgrm_bridge_launch_remix_probe.sh` — deployed
  `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` wrapper that preloads
  both `libzx300_player_bridge.so` and `libremix_qml_probe.so`.

## How it works

- A constructor clears `LD_PRELOAD` from the app environment after both preload
  libraries are loaded. Children must not inherit the Qt preloads: the Walkman
  app's native `StopBootAnimation` execs `/xbin/killall`, and that child cannot
  resolve the bridge's Sony symbols (or, without the Qt library path,
  `libicui18n.so.61`). Without this cleanup, the stock boot animation never ends.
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

The unstripped reference-device build for this revision is 193,852 bytes,
SHA-256 `1aae38eccbb91123916e3b9f3b57d98feee349231f963588585d298c5de1fc1b`.
The repository asset is stripped with `zig objcopy --strip-all`: 25,836 bytes,
SHA-256 `7d3499b06469a3959e9de10ccbc916645931c74f49e89f8f83d432cc954efab4`.
`installer/remix.py` also accepts the previous unstripped and stripped builds
(`e7569e98...` and `37bcc5f9...`) so older installations can update in place.

## Verification

- `/tmp/remix-qml-probe.log` showed `QCoreApplication startup`, `evaluating`,
  and `js ok result=ZX300_CLOUD_READY_<tag>`.
- The third Home icon (music note) appears and opens the NetEase music library.
- Bridge is healthy; libqeglfs is stock; no Wampy process is running.
- First evaluation takes about 10 seconds; after increasing the entry-script
  timeout to 20 seconds, one reboot produced exactly one injection.
- With the early `ctl.stop bootanimation` removed from `remix-boot.sh`, the
  boot animation stayed running during `FullLoading` and stopped by itself
  after `OpenInputContextPlugin`; the previous
  `/xbin/killall: ... libicui18n.so.61` error was gone.
- The entry script waits for the stock app's `[InitialScreen]->[MusicPlayerTop]`
  transition marker before injecting QML, so FullLoading, the boot-animation
  handoff, and the initial UpdateDB screen finish first. The old 35 s
  process-age guard remains only as a fallback when that marker or logcat is
  unavailable.

## Integration status

The running device uses the probe and stock qeglfs. The source migration now:
- preloads the probe from `ZX300NativeUI` as well as the device bridge launcher;
- ships `resources/remix-qml-probe/libremix_qml_probe.so` in the first-install
  core package;
- changes the first-install transaction to replace the Wampy qeglfs with the
  stock vendor backup, back it up, and restore it on rollback;
- makes `installer/remix.py` require stock qeglfs and the probe;
- drops the retired qeglfs-only `sony-qt-probe-patch` and `sony-probe-send`
  helpers from the first-install payload.

The bootstrap still uses Wampy as its installation vehicle and to enable ADB.
After `first_install.py verify`, the `finalize` subcommand patches the boot
initrd to a Remix-only init service, removes the Wampy payload, and restores the
Sony `*_vendor` files while leaving the standard ADB configuration in place.
The legacy `nw_remix`/bootstrap routes are not part of this migration yet.
