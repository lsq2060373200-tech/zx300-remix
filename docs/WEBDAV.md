# 文件 WebDAV

索尼主页第二页下方网格新增“文件共享”入口。它位于文件夹图标正下方的最后一个空位；打开后是独立的文件共享页，默认关闭，开启后以 WebDAV 共享 `/contents`。

## 入口与界面

- 入口由 `resources/astrapod/SonyWebDavEntry.qml` 提供，使用与 wiliwili 相同的 Sony library 覆盖层方式，不改写 Sony 原生图标顺序。默认资料页中文件夹索引为 9，入口占用其下方第 11 格。
- 这是覆盖层，不是 Sony 原生条目；长按原生图标拖动排序时不会带着它移动。用户重排后如果该格被占用，入口会暂时隐藏，避免覆盖原生图标。
- 点击入口不会打开网易云，也不打开原生网易云会话；只显示独立文件共享页，并读取本地控制 key。
- 页面自带专用 WiFi 控制：打开页面会请求连接设备**已保存**的 WiFi；WiFi 状态条可显示“正在连接 WiFi…/WiFi 已连接/WiFi 已关闭”，并可断开或重新连接。关闭页面会停止共享、请求断开 WiFi。
- 当前没有在这一页实现“扫描新 SSID + 输入密码”的选择器；只能使用设备上已经保存的网络。首次配置新网络仍需使用播放器原有 WiFi 设置。
- 文件页只负责 WiFi/共享控制和地址显示；文件浏览、上传、移动、删除由电脑或手机上的 WebDAV 客户端（访达也可）完成。

## 专用 WiFi 控制

- 页面调用 WebDAV 服务的本地控制接口：`POST /<key>/wifi/on` 创建 `/contents/.ZX300_DAV_WIFI` 隐藏标志，`POST /<key>/wifi/off` 删除它，`GET /<key>/wifi` 返回 `CONNECTED` 或 `NO_WIFI`。标志文件位于 WebDAV 根下，但被隐藏目录规则排除，不会出现在 WebDAV 列表。
- `tools/webdav/wifi-watch.sh`（安装为 `/data/zx-dav2/wifi-watch.sh`）由启动脚本拉起，只在该标志存在时连接 WiFi：用 `/system/vendor/rockbox-zx300/network/wifictl.sh` 的 `wifi-resume`/`wifi-connect` 连接已保存网络，并在页面关闭、标志删除后执行 `wifi-disconnect`。它不调用网易云应用；`nativeApp.visible` 在文件页打开期间保持 false。
- 这弥补了 launcher 在 `native.active=false` 时关闭 WiFi 的策略：launcher 在 `native` 未激活时不会主动断网，watcher 负责连接和释放。若同时存在活动的网易云会话，仍由 launcher 管理 WiFi。
- watcher 持有 `zx300_webdav_wifi` wake lock 直到标志被删除；关闭页面后会释放。
- 如果设备没有保存的 WiFi，页面会一直显示连接中；可先取消，使用播放器原有网络设置保存网络后再试。

## 服务端

源码在 `tools/webdav/`，来自用户提供的 `ZX300-WebDAV-R2.3.py` 内嵌源码，保留 `LICENSE.md`（CivetWeb 等许可）。它是 CivetWeb 上的独立 C 服务：

- 以 `/contents` 为根 chroot，降权到 uid 65534 / gid 3003；支持 OPTIONS、PROPFIND、GET、HEAD、PUT、MKCOL、MOVE、DELETE、LOCK、UNLOCK。
- 本地控制口 `127.0.0.1:18084`，路径含 34 字节 key；局域网共享口 `18083`，绑定 `wlan0` 地址。
- 本地控制还包括 `/wifi/on`、`/wifi/off`（POST）和 `/wifi`（GET），供文件页驱动专用 WiFi watcher；这些接口不经过网易云。
- 屏蔽 `ZX300-Remix-Backups`、`CFW`、`NW_WM_FW.UPG`、`upgrade.log`、`FOR_MAC`、`FOR_WINDOWS`、`Help_Guide`、`MEDIAGO`、`DevLogo.fil`、`DevIcon.fil` 及隐藏目录/程序扩展名。
- WebDAV 本身没有用户认证，仅限制同网段和 Host/Origin；开启后同网段设备可读写允许的目录。请只在可信 WiFi 中使用，用完立即关闭。

## 安装文件

| 目标 | 内容 |
| --- | --- |
| `/data/zx-dav2/zxdav` | WebDAV 服务二进制，`0700` |
| `/data/zx-dav2/wifi-watch.sh` | 专用 WiFi 连接器，`0700`；由启动脚本拉起 |
| `/data/zx-dav2/key` | 设备本机生成的 `/` + 32 位小写十六进制 + `/`，`0644`，供 QML 读取本地控制 key；不要提交 |
| `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` | 含 WebDAV 启动块；QML 注入/开机时在后台启动服务，默认共享关闭 |
| `/system/vendor/rockbox-zx300/sony-cloud-body.js` | 含 `SonyWebDavEntry` 的 QML；当前参考哈希见 [当前配置安装资料](CURRENT_INSTALL.md) |

`/data` 是 noexec、nodev，启动块会把服务复制到 `/tmp/zx-dav2/zxdav` 后以 `setsid` 运行，key 通过标准输入传入；`/tmp/zx-dav2` 权限 700。启动块还会以 `sh` 启动 `wifi-watch.sh`（使用独立 PID 文件防重复），因此 script 不要求 `/data` 可执行。存在 `/contents/ZX300_DAV_DISABLE` 时启动块跳过服务和 watcher。

## 构建

参考 Linux 交叉工具链：

```sh
cd tools/webdav
sh build.sh
```

`build.sh` 使用 `/opt/zx300-toolchain/bin/zx300-gcc`、生成 `ui.h`，并检查 ELF 与 GLIBC 版本。生成的 `ui.h`、`zxdav` 已被 `.gitignore` 忽略。

本机没有 `/opt` 工具链时，可使用 Zig 0.14.1（已验证可构建出可用的 ARMv7 硬浮点二进制；需先按 `build.sh` 的 Python 片段生成 `ui.h`）：

```sh
zig cc -target arm-linux-gnueabihf.2.23 -mcpu=cortex_a7 -mfpu=neon -mfloat-abi=hard \
  -std=gnu11 -Os -D_FILE_OFFSET_BITS=64 -DUSE_STACK_SIZE=524288 -DNO_SSL -DNO_CGI \
  -I. -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,noexecstack \
  -Wl,--strip-all -Wno-error=date-time main.c civetweb.c \
  -lpthread -ldl -lrt -lm -o zxdav
```

当前参考二进制为 `133,320` 字节，SHA-256 `a32d317d6be39f7db853f713c6bff52a7ce6ffdebeabcd1c1d0224b7de3d753a`。

## 本机部署注意

1. 备份将替换的 `sony-cloud-body.js`、`sony-cloud-entry.sh`。
2. 创建 `/data/zx-dav2`（755），复制 `zxdav`（700）和 `wifi-watch.sh`（700）；生成并复制 `key`（644）。key 不要写进仓库或日志。可在主机生成：
   ```sh
   python3 -c 'import secrets; print("/"+secrets.token_hex(16)+"/")' > key
   ```
3. 将 `tools/zx300_sony_cloud_entry.sh` 安装为 `/system/vendor/rockbox-zx300/sony-cloud-entry.sh`（755）。
4. 用 `python tools/build_sony_cloud_script.py --no-wili --output ...` 重新生成 QML 并安装为 `/system/vendor/rockbox-zx300/sony-cloud-body.js`（644）。
5. 重新注入 QML 或重启，确认 `zxdav` 进程已启动且 `/tmp/zx-dav2/log` 出现 `DAV2_LOCAL_READY`，`/tmp/zx-dav2-wifi.pid` 存在。
6. 桌面进入 Sony 主页第二页；确认“文件共享”位于文件夹下方。打开后页面会自动连接已保存 WiFi，WiFi 状态变为已连接后开启共享；用另一台同网段设备连接页面显示的地址并选择访客/匿名访问。整个过程中网易云会话和界面不会打开。
7. 用完按“返回”；共享和专用 WiFi 会关闭，返回 Sony 主页。

## 验证范围

- 实机已验证 Sony 主页第 2 页第 11 格定位、文件页显示、key 读取、共享开关、局域网 WebDAV PROPFIND/GET/PUT/DELETE、关闭页面后无活动共享和 WiFi 断开。
- 已实机验证文件页打开时 `nativeApp.visible=false`、没有网易云会话界面；页面通过专用 watcher 连接已保存 WiFi，关闭页面后 watcher 断开 WiFi 并释放。`WiFi 由本页连接已保存的网络，不会打开网易云` 的状态和按钮可用。
- 通过 `/data/zx-dav2/key` 的本地控制 `/ls/` 验证了备份、固件、CFW 等目录被隐藏。
- 没有做真实访达长时间传输、手机端并发写入、重启后首次启动流程的完整验收；这些仍按上述步骤人工确认。
