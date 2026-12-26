# 用 AI 更新当前 ZX300 Remix 配置（NW-ZX300A / Walkman One 01.10）

> **从原厂 Sony 2.02 开始？** 先看 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md)：核对原厂 2.02，下载 Wampy；想用 Walkman One 时先装 Walkman One 再装 Wampy；取得 ADB 后再进入源码首装。本页只负责已有 B 路线基线的 overlay 更新。

**这是 `lsq2060373200-tech/zx300-remix` 的当前配置 fork，不是上游官方发行版。** 本指南用于**已有当前 B 路线基线的设备**做 overlay 更新：Remix 自有 init、库存 `libqeglfs.so` + Remix 探针、Wampy-free 运行时、`PlayerService` bridge、VPT-free。原厂机、仍由 Wampy/旧 qeglfs 启动的设备、其他机型/固件或状态不明的设备必须停下；完整源码首装流程见 [源码首装](docs/FIRST_INSTALL.md)，当前配置的组件/构建说明见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。

> **需要源码首装时**：Windows/源码安装器原先固定使用的上游 `v0.4.0` core 附件已失效。当前 fork 的 [0.4.0 核心包补档](docs/CORE_PACKAGE_0.4.0.md) 提供可校验的 `zx300-remix-core-0.4.0.zip` 和 `prepare` 参数；按 [源码首装](docs/FIRST_INSTALL.md) 使用。本页的 overlay 步骤仍不适用于原厂/Wampy 首装。

## 参考设备与范围

- 设备：NW-ZX300A，Walkman One 01.10（`/proc/cmdline` 中模型 ID `0x21000008`），root ADB。
- 基线：当前 B 路线 Remix，至少有 `/init.remix.rc`、库存 `libqeglfs.so`、`/system/vendor/rockbox-zx300` 基础文件、`libremix_qml_probe.so` 和 Remix 启动脚本。bridge 库/包装器可以尚不存在，本指南会安装它们。
- 当前参考配置不构建、不安装 **wiliwili** 和 **AstraPod**；WiFi 模块属于单独的设备组件，见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- 本地 DSEE worker/R25.7 PCM 回退不在当前参考配置中；当前播放主路径只有 bridge。
- 只适用于本指南列出的文件；不修改 boot 镜像、`/init.rc`、`libqeglfs.so`、WiFi 模块或 Sony 私有库。需要切换 Wampy-free boot、qeglfs 或清掉 Wampy payload 时，应改走源码首装 + `finalize`。

## 复制给 AI

> 请从 `https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne` 的 `main` 获取当前配置源码，先完整阅读 `AGENTS.md`、本文件和 [当前配置安装资料](docs/CURRENT_INSTALL.md)。先克隆到新的干净目录，运行 `python3 -B scripts/check_install_source.py`，记录完整提交号；不要使用旧 Release、旧 tag 或缓存。
>
> 先只读核对：设备必须是 NW-ZX300A、Walkman One 01.10（模型 ID `0x21000008`）、root ADB；启动必须已是 Remix init（`/init.rc` import `init.remix.rc`，无 `/init.wampy.rc`），且 `libqeglfs.so` 为库存库。存在未完成的安装/更新事务或基线不符就停下并报告；不要刷 Wampy、不要调用 `first_install.py prepare/install/finalize`、不要清空旧事务。
>
> 按本指南构建当前 overlay 产物：launcher、cloud-music、sony-cloud-body.js、sony-db-scan、bridge 库、bridge 协议 helper（安装为 `network/cloud-player`）及当前脚本/探针。bridge 只能链接目标设备自己的 Sony 库。不要用旧版 C `cloud-player` 覆盖 bridge 协议 helper。
>
> 若用户明确要求安装主界面电量百分比，再按本指南“可选：主界面电量百分比”和 `docs/STOCK_BATTERY.md` 操作；不要默认改动 Sony app。
>
> 写入前备份所有将被替换的文件并记录 SHA-256，取得我的明确授权。只按本指南表格和 `AGENTS.md` 更新文件；`HgrmMediaPlayerApp.appcfg` 只把 `command` 改为指向 `hgrm-bridge-launch.sh`，不得破坏原文件其他字段。写入后正常重启并验证 Wampy-free 启动、探针/bridge、开机动画自然停止、PlayerService/音效路径和 WiFi（如已安装）。禁止把账号、Cookie、配对密钥、个人音乐、设备备份、`wpa.conf` 或日志复制到仓库。
>
> 最后报告源码提交号、各文件 SHA-256、备份位置、安装与验收结果、仍未验证的项目。需要实体操作、缺少工具链/设备库或遇到不兼容时再联系我。

## 当前配置的主要功能

- 网易云音乐：直接源（Source Direct）、歌曲/专辑搜索、DSD 扫描与本地 DSD 标签；专辑艺术家、年份、曲目总数、光盘总数写入 MP3/FLAC；双语 LRC 与实时翻译；下载音频内嵌封面；缓存/下载进度、预取开关、暂停冻结；批量缓存复用已验证流；界面操作串行排队；实时列表 240px 缩略封面；播放页底部四个按钮（歌词、封面浏览、音效、播放队列）居中排列；播放模式（顺序/循环/随机）在下一首右侧切换；主页、搜索等非播放页使用当前封面的 8×8 小图，底部导航透明并叠加浅色蒙层，和主界面一起随封面变色；本地与实时流媒体播放页用主封面的 8×8 GPU 纹理取样，并用 ShaderEffect 做底部渐隐/渐变遮罩；切歌等待新封面时临时保留一张 240/360px 旧封面兜底，不额外加载背景封面；顶栏半透明磨砂悬浮栏显示输出、WiFi、缓存和电池，点击展开灰色磨砂音量面板；退出网易云自动断开 WiFi，息屏且未播放一分钟后断开 WiFi；进入网易云或息屏断开后亮屏恢复时自动连接已保存 WiFi；离开列表页会取消未完成加载；休眠后网关不通会自动复位 WiFi 芯片并重连；播放期间 probe 向 Sony 补报 cloud 状态，禁用 AutoSleep；本地下载与播放队列显示封面（内存紧张时以 64px 受限加载）；列表分页改为上一页/可修改页码/下一页；歌曲/专辑搜索结果支持分页；搜索列表封面使用 56px 缩略图；每日推荐、我的歌单、收藏专辑及歌单详情每页 10 条，其余列表仍为 20 条；歌单封面使用独立封面缓存键；播放队列显示封面；列表分页键上移到播放栏上方；翻页后列表回到顶部；在线列表封面等待缩略图版本确认后再显示，且不会被媒体缩略图任务长期阻塞；在线播放页封面 240–360px；本地音乐播放封面使用 720px 上限；本地专辑列表与本地歌曲列表封面分别限制在 64px/96px；封面与底部背景的渐变加长并更柔和；搜索词为空时点击搜索会复位到未搜索状态；电池百分比每 10 秒读取电池 sysfs，并在界面重新显示时立即刷新；每次开机清理网易云封面（`*.jpg`）、歌词（`*.lrc`）、数字歌曲元数据（`[0-9]*.json`）和中断写入留下的孤儿临时图（`*.tmp.*`/`*.tmp`），保留 `wave-listening.json`、账号和下载音乐；Sony 蓝牙输出或蓝牙 PAN 占用期间 launcher 不自动拉起 WiFi，切换蓝牙输出/蓝牙网络时 WMT 断电，切回有线后 `wifi-connect`/`wifi-resume` 重新上电。
- 文件 WebDAV：索尼主页第二页下方“文件共享”入口（文件夹图标正下方最后格）；默认关闭，页面控制共享 `/contents`；页面内 WiFi 选择器可扫描附近网络并输入密码连接，不打开网易云；默认关闭共享，关闭页面会停止共享并断开 WiFi。设备备份、固件、CFW 等目录不显示。源码与部署见 [文件 WebDAV](docs/WEBDAV.md)。
- 播放/音效：`HgrmMediaPlayerApp` 内的 `libzx300_player_bridge.so` 接管库存 PlayerService，网易云音频由 Sony 引擎/音效链处理；音效页的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl 编辑库存 `EffectCtrlDmp`；当前参考配置为 VPT-free；旧 R25.7 本地 DSEE/PCM helper 不在当前参考配置中。
- 网络：QML 支持 WiFi 扫描、连接、忘记网络；Bluetooth PAN 代码仍在源码中。WiFi 需要单独的 Cinder NW-A50 模块/用户态部署。
- 在线曲库刷新：`sony-db-scan` 在不重启 Sony 服务框架的情况下触发 MediaStoreService 扫描。
- 其他上游功能（每日推荐、离线缓存等）仍在本 fork 源码中；AstraPod 与 wiliwili 不在当前参考配置中，仅保留上游源码和构建资料。

## AI 调用顺序

### 1. 获取源码并固定提交

准备 Python 3.10+、Git、ADB、Linux ARM 交叉工具链、目标 Rust 工具链和当前设备的 Sony 运行时库/头文件；详见 [构建与依赖](docs/BUILD.md)。overlay 不需要构建 wiliwili 或 AstraPod，也不需要重新生成 boot 镜像。

```sh
git clone --branch main --single-branch --no-tags https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne.git zx300-remix-source
cd zx300-remix-source
python3 -B scripts/check_install_source.py
```

成功后保存完整 `source_commit`。无法核对远程、HEAD 不一致或工作区不干净时，不要改用历史包。

### 2. 只读核对设备

```sh
adb shell id -u
# 应为 0（root ADB）

adb shell 'cat /proc/cmdline'
# 应含 icx_pm_helper.icx_modelid=0x21000008

adb shell 'grep -n "import init.remix.rc" /init.rc; test -f /init.remix.rc && echo REMIX_INIT; test ! -e /init.wampy.rc && echo NO_WAMPY_INIT'
adb shell 'test -f /system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg && cat /system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg'
adb shell '/system/xbin/busybox sha256sum /system/vendor/sony/plugins/platforms/libqeglfs.so'
# 应为 3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7

adb shell 'ls -l /system/vendor/rockbox-zx300/launcher /system/vendor/rockbox-zx300/network/cloud-music /system/vendor/rockbox-zx300/sony-cloud-body.js /system/vendor/rockbox-zx300/libremix_qml_probe.so'
adb shell 'ls -la /data/zx300-remix-first 2>/dev/null'
```

- 机型/模型不符、启动仍由 Wampy 服务或 Wampy qeglfs 接管、或缺少 Remix init/probe 基线：停止，不要套用 overlay。
- `/data/zx300-remix-first` 存在但缺少 `complete`，或看到 WALKMAN 更新/安装画面：保持供电，按 [更新停滞时的只读检查](docs/UPDATE_STALLED.md) 处理后停止。
- 写入前停止播放并确认空闲；`/init.wampy.rc` 不应存在，`wampy`/`pstserver` 不应运行。
- WiFi 模块和 `start-wifi.sh` 属于单独的设备部署；不要在本 overlay 中覆盖 `/data/wifi-zx300` 或 `wpa.conf`。

### 3. 备份与授权

把将被替换的文件备份到目标电脑的新目录（不要放进仓库），记录每个文件的 SHA-256：

```text
/system/vendor/rockbox-zx300/launcher
/system/vendor/rockbox-zx300/sony-cloud-body.js
/system/vendor/rockbox-zx300/network/cloud-music
/system/vendor/rockbox-zx300/network/sony-db-scan
/system/vendor/rockbox-zx300/network/cloud-player
/system/vendor/rockbox-zx300/network/wifictl.sh
/system/vendor/rockbox-zx300/libzx300_player_bridge.so
/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh
/system/vendor/rockbox-zx300/libremix_qml_probe.so
/system/vendor/rockbox-zx300/remix-boot.sh
/system/vendor/rockbox-zx300/sony-cloud-entry.sh
/system/vendor/rockbox-zx300/sony-handoff.sh
/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg
```

缺少的旧文件也要记录；旧 R25.7 本地 DSEE/PCM 回退不在当前参考配置中，不需要备份、构建或安装。写入前取得用户明确授权；只用目标设备自己的 Sony 库/头文件，禁止使用其他设备或未知来源的库。

### 4. 构建

以仓库根目录为工作区，使用新的输出目录。先构建基础部件：

```sh
export SRC="$PWD"
export OUT="$PWD/../zx300-current-build"
export SONY_SYSROOT=/path/to/device-sysroot
export SONY_LIBS=/path/to/device-sony-libs

ZX300_NO_WILIWILI=1 ZX300_RUST_LITE=0 NATIVE_CLOUD_OUT="$OUT" sh tools/build_native_cloud.sh
sh tools/build_cloud_music.sh
cp build/pan-r22/cloud-music "$OUT/cloud-music"
sh tools/webdav/build.sh
cp tools/webdav/zxdav "$OUT/zxdav"
```

bridge 库和协议 helper 需要目标设备的 Sony 库、头文件和 ARM C++ 工具链；构建命令及依赖见 [NetEase → Walkman PlayerService 集成说明](tools/native-cloud/WALKMAN_PLAYER_NOTES.md)。关键产物是：

- `libzx300_player_bridge.so`：来自 `tools/player-bridge/zx300_player_bridge.cpp`，在 `HgrmMediaPlayerApp` 内加载。
- `cloud-player`：来自 `tools/player-bridge/bridge_player.cpp`，安装为 `network/cloud-player`，是 bridge 协议 helper。
- 探针使用仓库资产 `resources/remix-qml-probe/libremix_qml_probe.so`（当前 SHA-256 `77f124...`），不要现场加载旧未 strip 构建。
- 当前参考 launcher 使用 C-only、no-wili 构建（SHA-256 `ec1c0264...`，2,044,676 字节）；`sony-cloud-body.js` 由当前 QML 以 `--no-wili` 生成（505,326 字节，SHA-256 `43a92cdd...`）。构建命令中的 `ZX300_RUST_LITE=0` 和 `ZX300_NO_WILIWILI=1` 不要省略；仓库仍保留 wiliwili 源码供可选构建。`cloud-music`（Rust-lite）为 1,204,580 字节、SHA-256 `6c6420b8...`。WebDAV `zxdav` 为 134,504 字节、SHA-256 `33b7f38e5...`；`zxwifi-save` 为 33,912 字节、SHA-256 `0b330f7ab...`；`wifi-watch.sh` 为 4,265 字节、SHA-256 `3c2d9f5f0...`；`sony-cloud-entry.sh` 为 2,802 字节、SHA-256 `2a8436be7...`；`remix-boot.sh` 为 2,175 字节、SHA-256 `b79fd89ab...`。
- 旧的 `cloud-player.pcm` 与本地 DSEE `r20-worker` 不在当前参考配置中；不要为了 overlay 更新重新构建它们。

### 5. 安装当前 overlay

将所有替换按“临时文件 + 校验 + rename”写入，保持权限；下表是当前参考配置的完整 overlay：

| 源 / 产物 | 设备目标 |
| --- | --- |
| `$OUT/launcher` | `/system/vendor/rockbox-zx300/launcher` |
| `$OUT/sony-cloud-body.js` | `/system/vendor/rockbox-zx300/sony-cloud-body.js` |
| `$OUT/cloud-music` | `/system/vendor/rockbox-zx300/network/cloud-music` |
| `$OUT/sony-db-scan` | `/system/vendor/rockbox-zx300/network/sony-db-scan` |
| `$OUT/cloud-player`（bridge helper） | `/system/vendor/rockbox-zx300/network/cloud-player` |
| `$OUT/libzx300_player_bridge.so` | `/system/vendor/rockbox-zx300/libzx300_player_bridge.so` |
| `tools/hgrm_bridge_launch_remix_probe.sh` | `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` |
| `resources/remix-qml-probe/libremix_qml_probe.so` | `/system/vendor/rockbox-zx300/libremix_qml_probe.so` |
| `tools/remix_boot.sh` | `/system/vendor/rockbox-zx300/remix-boot.sh` |
| `tools/zx300_sony_cloud_entry.sh` | `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` |
| `tools/zx300_sony_handoff.sh` | `/system/vendor/rockbox-zx300/sony-handoff.sh` |
| `tools/pan/wifictl.sh` | `/system/vendor/rockbox-zx300/network/wifictl.sh` |
| `$OUT/zxdav` | `/data/zx-dav2/zxdav`（0700） |
| `tools/webdav/wifi-watch.sh` | `/data/zx-dav2/wifi-watch.sh`（0700） |
| `tools/webdav/wifi-save.c` 生成的 `zxwifi-save` | `/data/zx-dav2/zxwifi-save`（0700；运行时复制到 `/tmp/zx-dav2`） |
| 目标机生成的 34 字节 key | `/data/zx-dav2/key`（0644，不提交） |

- 可执行文件使用 `0755`，共享库/JS/配置使用 `0644`；属主按原文件。WebDAV 的 `/data/zx-dav2` 目录用 `0755`，`zxdav` 用 `0700`，key 用 `0644`（QML 以 uid 100 读取）；`/data` 为 noexec，启动脚本会复制到 `/tmp/zx-dav2` 运行。key 格式为 `/`+32 位小写十六进制+`/`。
- 最后将 `/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg` 的 `command` 行从当前值改为
  `command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`；保留 `name`、`type`、`hidden` 等字段，并保留备份。
- 不替换 `/system/vendor/sony/plugins/platforms/libqeglfs.so`、`/init.rc` 或 boot 镜像。缺少 Wampy-free init/stock qeglfs/probe 基线时，本表格不适用；先走 [源码首装](docs/FIRST_INSTALL.md)。
- 若设备还没有 bridge 所需的 Sony 私有库或设备库不匹配，停止并报告；不要从其他设备借用。
- 近期网易云功能（直接源、歌曲/专辑搜索、DSD 扫描、本地 DSD 标签、本地音乐在线歌词）由同一次构建的 `sony-cloud-body.js`、`cloud-music`、`launcher` 和 bridge/配套代码提供；按本节成组覆盖即可，没有单独的安装器。本地歌词依赖同一批 QML、launcher 和 `cloud-music`，只替换其中一件时会缺少 `lyricPending` 状态或本地歌词任务。播放模式切换（顺序/循环/随机）同样要求同一次构建的 `sony-cloud-body.js` 与 `launcher` 配套安装；顶栏半透明磨砂悬浮栏与音量面板、底部四图标布局、实时流媒体封面/背景（本地与实时流媒体用同一封面 GPU 纹理取色）在 QML 中，进入自动连接、退出与息屏空闲自动断网、休眠后 WiFi 数据路径自愈逻辑在 `launcher` 和 `wifictl.sh` 中，页面加载取消在 QML 中，播放时 probe 补报状态，需要分别使用同一次构建的文件。文件 WebDAV 还依赖 `sony-cloud-entry.sh` 中的启动块与 `/data/zx-dav2`。开机清理网易云封面/歌词/数字元数据/孤儿临时图缓存由 `remix-boot.sh` 完成，需要和当前安装脚本一起更新。

### 可选：主界面电量百分比

当前参考机已安装，但该补丁**不在 core 或上面的 overlay 表内**，也不使用 Patchman：

- 源文件与步骤见 [库存状态栏电量补丁](docs/STOCK_BATTERY.md)；它保留原版电池图，只在左侧显示纯白 `NN%`。
- 需要目标设备自己的已校验库存 `HgrmMediaPlayerApp`（SHA-256 `f515f75e...49124`）生成补丁版；没有库存 app 或不能确认来源时不要打补丁，不要用其他设备的 app 代替。
- 三个目标副本都要安装并先备份：
  - `/system/vendor/sony/bin/HgrmMediaPlayerApp`
  - `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
  - `/system/etc/.mod/HgrmMediaPlayerApp_n`
- 应用补丁后保持 `hgrm-bridge-launch.sh` 中的 `QML_XHR_ALLOW_FILE_READ=1`，重启后核对电量文字与 bridge 状态。`_np` 变体当前不参与参考配置。

### 可选：有声读物与逐曲续播

- 当前参考机已安装并在设备侧验证；见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)。该功能**不在 core 或上面的 overlay 表内**。
- 它会启用隐藏的 Language Study，顶部增加有声读物入口，并把顶部四个图标排为 `DAC → BT 接收器 → 有声读物 → 网易云`；逐曲续播仅作用于 Language Study 播放器，不影响普通音乐。
- 不要直接刷上游项目的 UPG；上游针对原厂 2.02 并会校验整文件哈希。备份、3.02 字节、qm、resume 库和回退步骤见文档。
- 有声读物页内的分类图标颜色跟随 Walkman One 的 `COL`（`/contents/CFW/settings.txt`）；当前 `COL=2` 对应 `#FF6757`。顶部入口图标保持默认白色。修改后重启，并保留 `QML_XHR_ALLOW_FILE_READ=1`。
- 如安装 resume 模块，检查 `/contents/audiobook-resume/log.txt` 的 `module version 2 started`、`healthy` 和实际续播日志。

### 6. 重启与验证

写入成功后确认 `/system` 恢复只读、文件哈希正确，再按用户授权正常重启。重启后至少检查：

- `/init.remix.rc` 生效、无 Wampy/pstserver；`libqeglfs.so` 仍为库存 hash。
- `HgrmMediaPlayerApp` 运行，映射了 `libzx300_player_bridge.so` 和 `libremix_qml_probe.so`；`appcfg` 的 command 指向 `hgrm-bridge-launch.sh`。
- `/data/player-bridge-guard/healthy` 存在，`/tmp/zx300-walkman-player.sock` 存在；读取 `/r256-status` 确认 bridge 状态。
- 开机动画在 `FullLoading` 后仍显示，并在 `OpenInputContextPlugin` 后自然停止；logcat 中没有 `/xbin/killall` 共享库加载错误。`remix-boot.sh` 不应有提前的 `ctl.stop bootanimation`。
- 网易云播放走库存 PlayerService；音效页读取/修改库存 EffectCtrlDmp，VPT-free；旧 R25.7 worker/PCM 回退不在当前参考配置中。
- 播放没有同名 `.lrc` 的本地曲目，确认歌词页先显示“正在在线获取歌词…”，随后出现同步歌词且同目录生成 `.lrc`；已有 `.lrc` 不得被覆盖。
- 如安装状态栏电量补丁，确认原版电池图仍在、左侧 `NN%` 与 `capacity` 一致，三处 `HgrmMediaPlayerApp` 副本为相同补丁文件。
- WiFi 已部署时检查扫描/连接；未部署时不得把缺少 Cinder 模块误报为 Remix 故障。
- 完成后再报告 `source_commit`、各文件 SHA-256、备份路径、修改文件、验证结果和未验证项目。

## 限制与恢复

- 本指南只在本机 NW-ZX300A / Walkman One 01.10 / 当前 B 路线基线上验证；不能据此声称支持原厂机、全新首装、其他机型/固件或 wiliwili/AstraPod。
- 本指南不修改 boot/init/qeglfs，也不自动处理 WiFi 模块。完整当前配置的组件来源、WiFi 部署和首装基础见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- 源码首装+`finalize` 仍须整链真机验收；当前参考机的 bridge/WiFi 是分段 overlay，不是原厂一键首装包的一部分。
- overlay 回退时使用本次备份覆盖原文件、恢复权限并正常重启；不要删除 `/data/zx300-remix-first` 或旧事务记录。
- 更新前保留旧源码、备份、产物和哈希；下一次更新仍从本 fork 的 `main` 核对，不要回落到历史 Release/tag。
- 禁止复制账号、Cookie、配对密钥、个人音乐、`wpa.conf`、设备备份或日志到仓库或公开位置。
