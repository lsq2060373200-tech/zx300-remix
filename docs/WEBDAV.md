# 文件 WebDAV

索尼主页第二页下方网格新增“文件”入口。它位于文件夹图标正下方的最后一个空位；打开后是独立的文件共享页，默认关闭，开启后以 WebDAV 共享 `/contents`。

## 入口与界面

- 入口由 `resources/astrapod/SonyWebDavEntry.qml` 提供，使用与 wiliwili 相同的 Sony library 覆盖层方式，不改写 Sony 原生图标顺序。默认资料页中文件夹索引为 9，入口占用其下方第 11 格。
- 这是覆盖层，不是 Sony 原生条目；长按原生图标拖动排序时不会带着它移动。用户重排后如果该格被占用，入口会暂时隐藏，避免覆盖原生图标。
- 点击入口会先打开原生网易云会话以维持 WiFi（文件页覆盖在会话之上），随后读取本地控制 key 并显示共享状态。这样不需要修改 launcher 的 WiFi 策略。
- 关闭文件页会停止共享，并关闭会话、断开 WiFi，返回 Sony 主页。
- 文件页只负责共享控制和地址显示；文件浏览、上传、移动、删除由电脑或手机上的 WebDAV 客户端（访达也可）完成。

## 服务端

源码在 `tools/webdav/`，来自用户提供的 `ZX300-WebDAV-R2.3.py` 内嵌源码，保留 `LICENSE.md`（CivetWeb 等许可）。它是 CivetWeb 上的独立 C 服务：

- 以 `/contents` 为根 chroot，降权到 uid 65534 / gid 3003；支持 OPTIONS、PROPFIND、GET、HEAD、PUT、MKCOL、MOVE、DELETE、LOCK、UNLOCK。
- 本地控制口 `127.0.0.1:18084`，路径含 34 字节 key；局域网共享口 `18083`，绑定 `wlan0` 地址。
- 屏蔽 `ZX300-Remix-Backups`、`CFW`、`NW_WM_FW.UPG`、`upgrade.log`、`FOR_MAC`、`FOR_WINDOWS`、`Help_Guide`、`MEDIAGO`、`DevLogo.fil`、`DevIcon.fil` 及隐藏目录/程序扩展名。
- WebDAV 本身没有用户认证，仅限制同网段和 Host/Origin；开启后同网段设备可读写允许的目录。请只在可信 WiFi 中使用，用完立即关闭。

## 安装文件

| 目标 | 内容 |
| --- | --- |
| `/data/zx-dav2/zxdav` | WebDAV 服务二进制，`0700` |
| `/data/zx-dav2/key` | 设备本机生成的 `/` + 32 位小写十六进制 + `/`，`0644`，供 QML 读取本地控制 key；不要提交 |
| `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` | 含 WebDAV 启动块；QML 注入/开机时在后台启动服务，默认共享关闭 |
| `/system/vendor/rockbox-zx300/sony-cloud-body.js` | 含 `SonyWebDavEntry` 的 QML；当前参考哈希见 [当前配置安装资料](CURRENT_INSTALL.md) |

`/data` 是 noexec、nodev，启动块会把服务复制到 `/tmp/zx-dav2/zxdav` 后以 `setsid` 运行，key 通过标准输入传入；`/tmp/zx-dav2` 权限 700。存在 `/contents/ZX300_DAV_DISABLE` 时启动块跳过服务。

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

当前参考二进制为 `133,016` 字节，SHA-256 `80a9160db81a6cdb1dd9d0d070e06bba53b835679afc91e01add4049d34f020b`。

## 本机部署注意

1. 备份将替换的 `sony-cloud-body.js`、`sony-cloud-entry.sh`。
2. 创建 `/data/zx-dav2`（755），复制 `zxdav`（700）；生成并复制 `key`（644）。key 不要写进仓库或日志。可在主机生成：
   ```sh
   python3 -c 'import secrets; print("/"+secrets.token_hex(16)+"/")' > key
   ```
3. 将 `tools/zx300_sony_cloud_entry.sh` 安装为 `/system/vendor/rockbox-zx300/sony-cloud-entry.sh`（755）。
4. 用 `python tools/build_sony_cloud_script.py --no-wili --output ...` 重新生成 QML 并安装为 `/system/vendor/rockbox-zx300/sony-cloud-body.js`（644）。
5. 重新注入 QML 或重启，确认 `zxdav` 进程已启动且 `/tmp/zx-dav2/log` 出现 `DAV2_LOCAL_READY`。
6. 桌面进入 Sony 主页第二页；确认“文件”位于文件夹下方。打开后连接 WiFi、开启共享，用另一台同网段设备连接页面显示的地址并选择访客/匿名访问。
7. 用完按“返回”；共享、原生会话和 WiFi 会一并关闭。

## 验证范围

- 实机已验证 Sony 主页第 2 页第 11 格定位、文件页显示、key 读取、共享开关、局域网 WebDAV PROPFIND/GET/PUT/DELETE、关闭页面后服务 OFF 和 WiFi 断开。
- 通过 `/data/zx-dav2/key` 的本地控制 `/ls/` 验证了备份、固件、CFW 等目录被隐藏。
- 没有做真实访达长时间传输、手机端并发写入、重启后首次启动流程的完整验收；这些仍按上述步骤人工确认。
