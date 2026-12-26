# 文件 WebDAV

索尼主页第二页下方网格新增“文件共享”入口。它位于文件夹图标正下方的最后一个空位；打开后是独立的文件共享页，默认关闭，开启后 WebDAV 根目录为虚拟根，顶层并列 `INTERNAL/`（本机存储）和 `SDCARD/`（SD 卡）。

## 入口与界面

- WebDAV 根目录为 `/tmp/zxdav-root`（只在 `zxdav` 的私有 mount namespace 中）：`INTERNAL/` bind 到 `/contents`，`SDCARD/` bind 到 `/contents_ext`，两者并列。不会出现在 Sony 媒体扫描器看到的 `/contents` 中；内部存储与 SD 卡沿用同一隐藏规则。
- 入口由 `resources/astrapod/SonyWebDavEntry.qml` 提供，使用 Sony library 覆盖层方式，不改写 Sony 原生图标顺序。默认资料页中文件夹索引为 9，入口占用其下方第 11 格。
- 这是覆盖层，不是 Sony 原生条目；长按原生图标拖动排序时不会带着它移动。用户重排后如果该格被占用，入口会暂时隐藏，避免覆盖原生图标。
- 点击入口不会打开网易云，也不打开原生网易云会话；只显示独立文件共享页，并读取本地控制 key。
- 页面自带专用 WiFi 控制：打开页面会请求连接设备已保存的 WiFi；WiFi 状态条可显示“正在连接 WiFi…/WiFi 已连接/WiFi 已关闭”，并可断开或重新连接。关闭页面会停止共享、请求断开 WiFi。
- 点状态条的“选择”进入 **WiFi 选择页**：扫描附近 SSID，按信号强度列出名称、WPA/WPA2/WPA3/WEP/开放和 dBm；点加密网络进入专用密码键盘，支持大小写、数字、符号和空格，8–63 位；开放网络直接连接。密码页有“返回列表”，选择页有“重新扫描”和“返回”。
- 整个 WiFi 选择/密码/连接流程不打开网易云，也不使用网易云会话；文件页和选择页都不显示网易云界面。
- 文件页只负责 WiFi/共享控制和地址显示；文件浏览、上传、移动、删除由电脑或手机上的 WebDAV 客户端（访达也可）完成。

## 专用 WiFi 控制

- 页面调用 WebDAV 服务的本地控制接口：`POST /<key>/wifi/on` 创建 `/tmp/zxdav-root/.ZX300_DAV_WIFI` 隐藏标志，`POST /<key>/wifi/off` 删除它，`GET /<key>/wifi` 返回 `CONNECTED` 或 `NO_WIFI`。标志文件位于 WebDAV 根下，但被隐藏目录规则排除，不会出现在 WebDAV 列表。
- 扫描/选择/连接用同一控制口：`POST /<key>/wifi/scan` 触发扫描、`GET /<key>/wifi/scan` 取扫描结果；`POST /<key>/wifi/connect` 提交百分号编码的 SSID/密码/是否加密、`GET /<key>/wifi/connect` 取 `OK/FAIL`。请求经 `/tmp/zxdav-root/.ZX300_DAV_WIFI_SCAN_REQ|SCAN_OUT` 和 `.ZX300_DAV_WIFI_CONNECT_REQ|CONNECT_OUT` 隐藏文件与 root watcher 交接；这些名字同样不会出现在 WebDAV 列表。
- `tools/webdav/wifi-watch.sh`（安装为 `/data/zx-dav2/wifi-watch.sh`）由启动脚本拉起，只在该标志存在时连接 WiFi；扫描/连接请求优先处理。自动连接使用 `wifictl.sh wifi-connect`，页面关闭、标志删除后 `wifi-disconnect`。watcher 不调用网易云应用；`nativeApp.visible` 在文件页打开期间保持 false。
- `tools/webdav/wifi-save.c` 生成的 `/data/zx-dav2/zxwifi-save` 由 watcher 复制到 `/tmp/zx-dav2/zxwifi-save` 后执行（`/data` 为 noexec）。它解码并校验 SSID/密码，写 `wpa.conf` 和 `phone`/`phone-info`；watcher 在连接前备份旧配置，失败时恢复旧配置并禁止自动重试，成功则删除备份。
- 热加载时启动脚本会先停止旧的 `wifi-watch.sh`；watcher 的 INT/TERM trap 退出并清理自己的 PID 文件，避免多实例争抢 WiFi。
- 这弥补了 launcher 在 `native.active=false` 时关闭 WiFi 的策略：launcher 在 `native` 未激活时不会主动断网，watcher 负责连接和释放。若同时存在活动的网易云会话，仍由 launcher 管理 WiFi。
- watcher 持有 `zx300_webdav_wifi` wake lock 直到标志被删除；关闭页面后会释放。
- 文件共享请求 WiFi 时（`/tmp/zxdav-root/.ZX300_DAV_WIFI` 存在），`wifictl.sh` 和 watcher 会把 `iw dev wlan0 set power_save off`，避免 ZX300 省电状态下不响应主机 ARP 导致 WebDAV 超时；普通连接或网易云连接没有该标记时仍使用 `power_save on`；关闭文件共享页、移除该标记后 watcher 也会恢复 `power_save on`。
- 设备没有已保存网络时，WiFi 选择页仍可扫描并连接新网络；自动连接在 `wpa.conf` 没有 `network=` 时跳过。

## 服务端

源码在 `tools/webdav/`，来自用户提供的 `ZX300-WebDAV-R2.3.py` 内嵌源码，保留 `LICENSE.md`（CivetWeb 等许可）。它是 CivetWeb 上的独立 C 服务：

- 以 `/tmp/zxdav-root` 为虚拟根 chroot，根下 `INTERNAL/` 与 `SDCARD/` 分别 bind `/contents` 与 `/contents_ext`；降权到 uid 65534 / gid 3003；支持 OPTIONS、PROPFIND、GET、HEAD、PUT、MKCOL、MOVE、DELETE、LOCK、UNLOCK。
- 本地控制口 `127.0.0.1:18084`，路径含 34 字节 key；局域网共享口 `18083`，绑定 `wlan0` 地址。
- 本地控制还包括 `/wifi/on`、`/wifi/off`（POST）、`/wifi`（GET）、`/wifi/scan`（POST 请求/GET 结果）、`/wifi/connect`（POST 提交/GET 结果），供文件页驱动专用 WiFi watcher；这些接口不经过网易云。
- 屏蔽 `ZX300-Remix-Backups`、`CFW`、`NW_WM_FW.UPG`、`upgrade.log`、`FOR_MAC`、`FOR_WINDOWS`、`Help_Guide`、`MEDIAGO`、`DevLogo.fil`、`DevIcon.fil` 及隐藏目录/程序扩展名。
- WebDAV 本身没有用户认证，仅限制同网段和 Host/Origin；开启后同网段设备可读写允许的目录。请只在可信 WiFi 中使用，用完立即关闭。

## 安装文件

| 目标 | 内容 |
| --- | --- |
| `/data/zx-dav2/zxdav` | WebDAV 服务二进制，`0700` |
| `/data/zx-dav2/wifi-watch.sh` | 专用 WiFi watcher，`0700`；由启动脚本拉起，扫描/连接/断开 |
| `/data/zx-dav2/zxwifi-save` | 配置保存 helper，`0700`；运行时复制到 `/tmp/zx-dav2` |
| `/data/zx-dav2/key` | 设备本机生成的 `/` + 32 位小写十六进制 + `/`，`0644`，供 QML 读取本地控制 key；不要提交 |
| `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` | 含 WebDAV 启动块；QML 注入/开机时在后台启动服务，默认共享关闭 |
| `/system/vendor/rockbox-zx300/sony-cloud-body.js` | 含 `SonyWebDavEntry` 的 QML；当前参考哈希见 [当前配置安装资料](CURRENT_INSTALL.md) |

`/data` 是 noexec、nodev，启动块会把服务复制到 `/tmp/zx-dav2/zxdav` 后以 `setsid` 运行，key 通过标准输入传入；`/tmp/zx-dav2` 权限 700。watcher 自己把 `zxwifi-save` 复制到 `/tmp/zx-dav2` 再执行。启动块先停止旧的 `wifi-watch.sh`，再以 `sh` 启动当前脚本；watcher 用独立 PID 文件防重复，因此 script/helper 不要求 `/data` 可执行。存在 `/contents/ZX300_DAV_DISABLE` 时启动块跳过服务和 watcher。

## 构建

参考 Linux 交叉工具链：

```sh
cd tools/webdav
sh build.sh
```

`build.sh` 使用 `/opt/zx300-toolchain/bin/zx300-gcc`、生成 `ui.h`，并构建 `zxdav` 与 `zxwifi-save`，检查 ELF 与 GLIBC 版本。生成的 `ui.h`、`zxdav`、`zxwifi-save` 已被 `.gitignore` 忽略。

本机没有 `/opt` 工具链时，可使用 Zig 0.14.1（已验证可构建出可用的 ARMv7 硬浮点二进制；需先按 `build.sh` 的 Python 片段生成 `ui.h`）：

```sh
zig cc -target arm-linux-gnueabihf.2.23 -mcpu=cortex_a7 -mfpu=neon -mfloat-abi=hard \
  -std=gnu11 -Os -D_FILE_OFFSET_BITS=64 -DUSE_STACK_SIZE=524288 -DNO_SSL -DNO_CGI \
  -I. -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,noexecstack \
  -Wl,--strip-all -Wno-error=date-time main.c civetweb.c \
  -lpthread -ldl -lrt -lm -o zxdav
zig cc -target arm-linux-gnueabihf.2.23 -mcpu=cortex_a7 -mfpu=neon -mfloat-abi=hard \
  -std=gnu11 -Os -D_FILE_OFFSET_BITS=64 -Wno-error=date-time wifi-save.c \
  -Wl,--gc-sections -Wl,-z,noexecstack -Wl,--strip-all -o zxwifi-save
```

当前参考二进制：`zxdav` 为 `135,768` 字节，SHA-256 `70615b70c17a043676127daa2a1b66b113e75f88870139d5a518b7a0b27f7637`；`zxwifi-save` 为 `33,896` 字节，SHA-256 `27a9c7a571dd2537ee9421bb811dfcfb869c90e9b410a25f791cc89b9fb38754`；`wifi-watch.sh` 为 `4,749` 字节，SHA-256 `cb67a66b99bb7c3ca483d180f598cd91cc843bde60289c899680338836414d92`。

## 本机部署注意

1. 备份将替换的 `sony-cloud-body.js`、`sony-cloud-entry.sh`。
2. 创建 `/data/zx-dav2`（755），复制 `zxdav`（700）、`wifi-watch.sh`（700）和 `zxwifi-save`（700）；生成并复制 `key`（644）。key 不要写进仓库或日志。可在主机生成：
   ```sh
   python3 -c 'import secrets; print("/"+secrets.token_hex(16)+"/")' > key
   ```
3. 将 `tools/zx300_sony_cloud_entry.sh` 安装为 `/system/vendor/rockbox-zx300/sony-cloud-entry.sh`（755）。
4. 用 `python tools/build_sony_cloud_script.py --output ...` 重新生成 QML 并安装为 `/system/vendor/rockbox-zx300/sony-cloud-body.js`（644）。
5. 重新注入 QML 或重启，确认 `zxdav` 进程已启动且 `/tmp/zx-dav2/log` 出现 `DAV2_LOCAL_READY`，`/tmp/zx-dav2-wifi.pid` 存在，`/tmp/zx-dav2/zxwifi-save` 存在，且只有一个 `wifi-watch.sh` 进程。
6. 桌面进入 Sony 主页第二页；确认“文件共享”位于文件夹下方。打开后页面会自动连接已保存 WiFi；点“选择”扫描附近网络，选择目标 SSID，输入密码或直接连接开放网络；连接后 WiFi 状态变为已连接，再开启共享；用另一台同网段设备连接页面显示的地址并选择访客/匿名访问。整个过程中网易云会话和界面不会打开。
7. 用完按“返回”；共享和专用 WiFi 会关闭，返回 Sony 主页。

## 验证范围

- 实机已验证 Sony 主页第 2 页第 11 格定位、文件页显示、key 读取、共享开关、局域网 WebDAV PROPFIND/GET/PUT/DELETE、关闭页面后无活动共享和 WiFi 断开。
- 已实机验证文件页打开时 `nativeApp.visible=false`、没有网易云会话界面；页面通过专用 watcher 连接 WiFi，关闭页面后 watcher 断开 WiFi 并释放。
- 已实机验证：WiFi 选择页扫描出多个 SSID（含开放/加密分类和信号值），加密网络打开独立密码键盘，符号页支持 `\`、`` ` ``、`{ }`、`|` 等字符，退格/大小写/布局切换逻辑正常；使用扫描结果中的已保存网络通过该页完成密码提交和端到端连接（`OK connected`）。
- 通过 `/data/zx-dav2/key` 的本地控制 `/ls/` 验证了备份、固件、CFW 等目录被隐藏。
- 测试中修复了 `/data` noexec 导致 helper 无法执行的问题（改为复制到 `/tmp/zx-dav2`），以及旧 watcher 的 TERM trap 不退出导致多实例的问题；热加载后确认只保留一个 watcher。
- 没有用另一个新 SSID 的独立密码做额外验收，也没有做真实访达长时间传输、手机端并发写入、重启后首次启动流程的完整验收；这些仍按上述步骤人工确认。
