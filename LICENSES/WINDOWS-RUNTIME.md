# Windows runtime notices

## Remix 1.0 for Windows

The Sony-window installer uses a single Win32 runtime on both x86 and x64
Windows. It extracts the runtime locally and leaves the system PATH unchanged.
The executable files from the following archives are unmodified. The build
checks their archive hashes against `COMPAT_RUNTIME` in
[tools/unified_windows.py](../tools/unified_windows.py).

| Archive | SHA-256 |
| --- | --- |
| [CPython 3.8.10 Windows embeddable package, 32-bit](https://www.python.org/ftp/python/3.8.10/python-3.8.10-embed-win32.zip) | `760dc79bcb434ee80b1001a30bb6f798287881851bac6d8137867894d40ef1fc` |
| [Android SDK Platform-Tools 30.0.5 for Windows](https://dl.google.com/android/repository/platform-tools_r30.0.5-windows.zip) | `549ba2bdc31f335eb8a504f005f77606a479cc216d6b64a3e8b64c780003661f` |

- The Python Software Foundation's `LICENSE.txt` and bundled dependency notices
  are included at `runtime/python/LICENSE.txt`. The installer changes only
  `python38._pth` to load its own modules and embedded standard library.
- The ADB subset includes `adb.exe`, `AdbWinApi.dll`, `AdbWinUsbApi.dll`,
  `source.properties` and the upstream notices at `runtime/adb/NOTICE.txt`.
  [ADB source](https://android.googlesource.com/platform/packages/modules/adb/)
  is available through the Android Open Source Project. Users need a compatible
  USB driver on Windows.

This community package uses Sony's original update components. Sony has not
signed the repackaged installer. The [project license](../LICENSE) and
[component notices](./) document other terms, including the

## Earlier Windows packages

The following versions belong to the older Windows packaging workflow in
`installer/windows/runtime.lock.json`. They do not describe the 1.0 EXE.

- CPython 3.14.10 Windows x64 embeddable distribution, from the Python Software
  Foundation: <https://www.python.org/downloads/release/python-31410/>.
  Its complete `LICENSE.txt`, including bundled dependency notices, is retained
  at `runtime/python/LICENSE.txt`. The only changed upstream file is
  `python314._pth`, restricting imports to the bundled standard library and this
  installer's directory. No pip, site initialization or global installation.
- Android Debug Bridge 37.0.3 from Google's platform-tools Windows archive:
  <https://developer.android.com/tools/releases/platform-tools>.
  Only `adb.exe`, `AdbWinApi.dll`, `AdbWinUsbApi.dll`, `source.properties` and the
  complete upstream `NOTICE.txt` are included in `runtime/adb`. ADB and its
  bundled open-source components retain their upstream Apache/BSD/MIT and other
  notices; see that file. No fastboot, Google APIs or Android images are included.
  The separate pinned WinUSB backup/ADB driver components are documented in
  [WINDOWS-BACKUP.md](WINDOWS-BACKUP.md).
  AOSP sources: <https://android.googlesource.com/platform/packages/modules/adb/>.

The older v0.5.0 GUI also included the backup and driver components.
