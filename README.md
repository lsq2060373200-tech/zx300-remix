# ZX300 Remix（Walkman One 当前配置 fork）

这是 `kai-wu-cortex/zx300-remix` 的 fork，记录并分享一台 NW-ZX300A 的当前源码和功能；基础是上游的 Sony 原生界面、网易云音乐和 WiFi 网络连接。**本 fork 不是上游官方发行版，也不是一键原厂机首装包。**

> 最近状态（2026-12-27）：`0.4.0` core 补档已发布；无 Wampy 安装路径已提交为 [Issue #1](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/issues/1)，目前是提案，尚未实现。当前 B 路线 overlay 更新不需要 Wampy；源码首装仍经 Wampy 临时开启 ADB，原厂未 root 设备的完整无 Wampy 首装仍需单独的 root/boot 方案。参考机已合入离开列表页取消未完成加载、休眠后 WiFi 数据路径自愈和 probe PowerSave 状态补报，以及本地下载/播放队列封面和列表底部的上一页/可修改页码/下一页分页；歌曲/专辑搜索也支持分页；索尼主页第二页下方新增“文件共享”入口，支持 WebDAV 共享，入口内可扫描附近 WiFi 并输入密码连接；WebDAV 根目录已改为并列的 `INTERNAL/` 与 `SDCARD/`，共享期间关闭 WiFi 省电，SD 卡根目录时间显示最新子项时间。当前参考机还合入 8×8 GPU 封面纹理、在线播放封面 240–360px、本地播放 720px、主界面底栏随封面联动、歌词页无接缝和内存优化；每次开机自动清理网易云封面、歌词、数字歌曲元数据和孤儿 `.tmp.*` 临时图缓存。

> **首次安装 / 原厂起点**：设备是 Sony 原厂 **2.02**，或准备从原厂重新开始，请先看 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md)。其中包含 Wampy 与可选 Walkman One 的下载入口、备份和两种安装路线；本页下方主要描述已有 B 路线基线的 overlay 更新。

## 近期更新（2026-12-27）

- **WebDAV 文件共享**：根目录改为并列的 `INTERNAL/`（本机存储）和 `SDCARD/`（SD 卡）；旧 `/MUSIC` 等路径改为 `/INTERNAL/MUSIC`。
- **共享稳定性**：共享期间保持 WiFi 省电关闭，避免设备空闲时不响应 ARP 导致电脑打不开地址；关闭共享后恢复正常省电。
- **SD 卡时间**：`SDCARD` 根目录不再显示 `1980/01/01`，显示 SD 卡内最新子项的时间；文件和子目录保留各自时间。
- **网络与网易云**：移除 WiliWili、蓝牙 PAN 和旧 portable 兼容路径；恢复共享网络熵/时钟状态服务；修复退出网易云后主页入口。
- **蓝牙与 WiFi 共存**：Sony 蓝牙输出不再关闭 WiFi，可实时在线播放；需在 Sony 中实际连接耳机 A2DP。
- **本地下载**：开机清理不再误删 `cloud/offline` 离线索引；下载索引缺少封面时会从 FLAC 内嵌封面自动生成缩略图，已恢复 6 首旧下载的显示与封面。
- **精简**：设备上的临时安装包、旧备份和废弃标志已清理，只保留一份并列根目录前的回滚备份。

## 上一轮更新（2026-12-25）

- **播放页封面背景**：在线播放封面改为 240–360px 档位，本地音乐 720px、本地列表 64/96px；本地与实时播放用主封面的 8×8 GPU 纹理完成取色、底部渐隐和渐变遮罩，不再加载第二张背景封面。
- **主界面与歌词页**：主页/搜索等使用 8×8 封面小图，底部导航透明并与主界面一起随封面变色；歌词页沿用 600px 底部遮罩且不再出现接缝。
- **封面加载与分页**：每日推荐、我的歌单、收藏专辑、歌单详情每页 10 条；分页按钮上移到播放栏上方；翻页回到列表顶部；后续封面、歌单封面、队列封面和播放页加载已补齐。
- **内存**：移除本地/实时播放的额外 CPU 取色与背景封面解码，改用同一张封面的 8×8 GPU 纹理；连续切歌 RSS 保持稳定（约 192MB→189MB），不再随时间上涨。
- **切歌封面衔接**：新封面尚未 Ready 时保留上一张已加载封面及其 GPU 取色背景；Canvas 路径同样保留旧图，新图加载完成后再替换。
- **重启缓存清理**：开机 `remix-boot.sh` 会清空网易云封面、歌词、数字歌曲元数据和中断写入留下的孤儿临时图缓存（`*.jpg` / `*.lrc` / `[0-9]*.json` / `*.tmp.*` / `*.tmp`），但排除 `cloud/offline` 下的离线索引；保留 `wave-listening.json`、账号和下载音乐。下载索引缺少封面时自动从已下载 FLAC 的内嵌封面重建缩略图。
- **其他**：搜索歌曲/专辑分页、搜索封面 56px、电池每 10 秒刷新、空搜索复位、首次进入封面不闪回；WebDAV 文件共享入口、扫描附近 WiFi 与密码连接保留。

本仓库地址：`https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne`（旧的 `zx300-remix` 路径会重定向到当前仓库）。

## 当前配置与安装范围

参考设备是 **NW-ZX300A + Walkman One 01.10（模型 ID `0x21000008`）+ root ADB + 已有 ZX300 Remix 基线**。当前参考配置不包含蓝牙 PAN；QML 与 launcher 为 C-only 构建。参考机运行时使用 Remix 自己的 init 启动，最终系统不运行 Wampy；`libqeglfs.so` 使用库存库，QML 注入使用 Remix 自有 probe；网易云播放通过 `libzx300_player_bridge.so` 复用库存 PlayerService/SoundService，音效由库存 `EffectCtrlDmp` 控制，运行时为 VPT-free；WiFi 使用单独的 Cinder NW-A50 模块。Wampy 在源码首装阶段仍用于开启 root ADB，`finalize` 后不再参与运行时。

本 fork **已真机验证**的是当前 B 路线参考机及其匹配现有基线上的 overlay 更新。源码首装链（Wampy 引导开启 ADB → `first_install` → `verify` → `finalize`）已实现，但整链尚未完成真机验收；源码核心包目前还没有把 bridge 协议 helper、bridge 库、`hgrm-bridge-launch.sh`、WiFi 控制/启动脚本和 Cinder WiFi 模块纳入单次首装事务，需在基础层完成后按 [当前配置安装资料](docs/CURRENT_INSTALL.md) 补齐。原厂机、全新首装、其他机型/固件仍需人工确认，不能当作已验证的一键首装。

### 安装路径

- **从原厂 Sony 2.02 开始（新设备/回原厂后）**：先按 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md) 核对机型/2.02 并下载 Wampy，或先安装可选 Walkman One 再装 Wampy；取得 root ADB 后进入 [源码首装](docs/FIRST_INSTALL.md)。
- **已有当前 B 路线基线的 overlay 更新（已真机验证）**：按 [AI 更新指南](Agent_Install_Gudie.md) 备份、只读核对并仅写入指南表格中的文件；不运行首装事务，不修改 boot/qeglfs。指南包含当前 bridge、probe、入口脚本和 `HgrmMediaPlayerApp.appcfg` 的必要更新。
- **Windows/源码首装需要的 core 包（补档）**：上游 `v0.4.0` core 附件已失效，现使用 [补档 `zx300-remix-core-0.4.0.zip`](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/download/v0.4.0-core.20261223/zx300-remix-core-0.4.0.zip)（SHA-256 `8fd661ba0c993cb82e84fa01964ec97f75a262eacf4b8fc8c0aa41df5071fb05`）。用法和旧 EXE 限制见 [核心包补档](docs/CORE_PACKAGE_0.4.0.md)。这补的是安装器所需 core，不代表整机首装已经真机验收。
- **无 Wampy 安装路径（设计提案，尚未实现）**：参考 `wlkmnstudio` 的 Python 自动获取 ADB 方式，提议先覆盖已 root 的 Remix B 路线，再研究已 root Walkman One 的无 Wampy 首装；原厂未 root 机仍不能只靠自动获取 ADB 完成首装。讨论见 [Issue #1](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/issues/1)。
- **主界面电量百分比（可选 app patch）**：使用 [库存状态栏电量补丁](docs/STOCK_BATTERY.md) 从目标设备/已校验备份的库存 `HgrmMediaPlayerApp` 生成补丁版，覆盖主 app、`HgrmMediaPlayerApp_vendor` 和 `/system/etc/.mod/HgrmMediaPlayerApp_n`。补丁保留原版电池图，左侧显示纯白 `NN%`；启动脚本需保留 `QML_XHR_ALLOW_FILE_READ=1`。它不在 core 或 B 路线 overlay 表中，不使用 Patchman。
- **近期网易云功能**：直接源、专辑搜索、DSD 扫描、本地 DSD 标签、离开页面取消加载、休眠后 WiFi 数据路径自愈和 probe 播放状态补报已包含在当前 `sony-cloud-body.js`、`cloud-music`、`launcher`、`wifictl.sh` 和 bridge/配套代码中；按 [AI 更新指南](Agent_Install_Gudie.md) 重建并覆盖对应产物即可，没有单独的安装包。
- **本地音乐在线歌词**：本地歌曲缺少同名 `.lrc` 时，播放会按标签曲名、歌手和时长在线匹配网易云歌词，显示并保存同名 `.lrc`；已有 `.lrc` 不覆盖。需要联网，匹配失败时仍显示“暂无同步歌词”；需与同一次构建的 `sony-cloud-body.js`、`launcher` 和 `cloud-music` 一起更新。详见 [网易云曲库说明](docs/NETEASE_LIBRARY.md)。
- **有声读物与逐曲续播（可选，设备侧）**：在参考机启用隐藏的 Language Study，顶部四个图标排为 `DAC → BT 接收器 → 有声读物 → 网易云`；有声读物页面内的分类图标颜色跟随 Walkman One `COL`，并为 Language Study 播放器提供逐曲续播。安装、备份、字节和回退见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)；不在 core 或 B 路线 overlay 中。
- **源码首装与最终清理（已实现，待完整真机验收）**：按 [源码首装](docs/FIRST_INSTALL.md) 先经匹配的 Wampy 引导开启 root ADB，再安装 core、`verify`，最后用 `finalize` 切换到 Remix-only boot、库存 qeglfs 和 probe 基础层并移除 Wampy payload。完成基础层后，按 [当前配置安装资料](docs/CURRENT_INSTALL.md) 补齐 bridge/WiFi 等当前参考组件。需要独立备份和明确授权；不要对已装 Remix 的机器重复首装。

使用 AI 时，请把 `https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne`、[AI 更新指南](Agent_Install_Gudie.md) 和 [当前配置安装资料](docs/CURRENT_INSTALL.md) 一起提供。AI 必须先读 [AGENTS.md](AGENTS.md) 和指南，核对提交、设备基线、备份和用户授权；没有匹配基线的设备必须停下，不要刷机或覆盖旧事务。

[从原厂 2.02 开始](docs/INSTALL_FROM_2.02.md) · [当前配置安装资料](docs/CURRENT_INSTALL.md) · [AI 更新指南](Agent_Install_Gudie.md) · [源码首装与最终清理](docs/FIRST_INSTALL.md) · [核心包补档](docs/CORE_PACKAGE_0.4.0.md) · [库存状态栏电量补丁](docs/STOCK_BATTERY.md) · [有声读物与逐曲续播](docs/AUDIOBOOKS.md) · [无 Wampy 提案](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/issues/1) · [构建与依赖](docs/BUILD.md) · [架构与状态](docs/ARCHITECTURE.md) · [Remix QML probe](tools/remix_qml_probe.md) · [PlayerService bridge](tools/native-cloud/WALKMAN_PLAYER_NOTES.md) · [旧本地 DSEE 回退说明](tools/native-cloud/R25.7-LOCAL-DSEE.md) · [更新停滞时的只读检查](docs/UPDATE_STALLED.md)

## 当前配置的主要功能

| 模块 | 当前内容 |
| --- | --- |
| 启动与注入 | 参考机使用 Remix 自有 init 启动（最终系统无 Wampy）；qeglfs 为库存库，QML 注入由 Remix probe 完成；bridge + probe 由 `hgrm-bridge-launch.sh` 预载；探针为子进程清除 `LD_PRELOAD`；开机动画由 Sony 应用自然停止 |
| Sony 原生界面 | 首页构建网易云入口；可选有声读物另见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)，其页面内分类图标跟随 Walkman One `COL`；入口只显示图标；播放页底部按钮居中并调整顺序；状态栏保留原版电池图标，在其左侧用纯白文字显示 `NN%` 电量（不使用 Patchman、不替换原版电池图） |
| 网易云音乐 | 每日推荐、歌曲/专辑搜索、二维码登录与会话保存、收藏、串流播放、离线缓存与清理；专辑艺术家/年份/曲目总数/光盘总数标签、双语 LRC 与实时翻译（下载 LRC 使用 UTF-8 和两位时间戳）；下载音频内嵌封面，不再写独立封面 JPG；专辑元数据缓存、下载进度、本地音乐标签读取，本地音乐浏览器支持 MP3/FLAC/WAV/AIFF/DSF/DFF/M4A/AAC/WMA，读取常见标签/时长并提取内嵌或目录封面；收藏专辑、每日推荐、歌单、搜索等实时列表封面使用 240px 缩略图；本地下载与播放队列也显示封面（内存紧张时以 64px 受限加载）；列表底部的翻页改为上一页/可修改页码/下一页；歌曲/专辑搜索结果也能按页翻看，搜索列表封面使用 56px 缩略图；每日推荐、我的歌单、收藏专辑及歌单详情每页 10 条，其余列表仍为 20 条；歌单封面使用独立封面缓存键；播放队列显示封面；列表分页键上移到播放栏上方；翻页后列表回到顶部；在线列表封面等待缩略图版本确认后再显示，且不会被媒体缩略图任务长期阻塞；在线播放页封面 240–360px；本地音乐播放封面使用 720px 上限；本地专辑列表与本地歌曲列表封面分别限制在 64px/96px；封面与底部背景的渐变加长并更柔和；搜索词为空时点击搜索会复位到未搜索状态；电池百分比每 10 秒读取电池 sysfs，界面重新显示时立即刷新；支持关闭下一首预缓存；暂停播放时冻结当前流并停止自动缓存；批量下载复用已验证的完整流；操作请求串行排队；播放页支持顺序/循环/随机模式（模式键在“下一首”右侧），底部四个按钮居中且最右为播放队列（底部中间音量按钮已移除）；主页、搜索等非播放页使用当前封面的 8×8 小图，底部导航透明并叠加浅色蒙层，和主界面一起随封面变色；本地与实时流媒体播放页用主封面的 8×8 GPU 纹理取样，并用 ShaderEffect 做底部渐隐/渐变遮罩；切歌等待新封面时临时保留一张 240/360px 旧封面兜底，不额外加载背景封面；顶栏半透明磨砂悬浮栏显示输出、WiFi、缓存环和电池百分比，点击展开灰色磨砂音量面板；退出网易云界面自动断开 WiFi，息屏且未播放一分钟后也断开 WiFi；进入网易云或息屏断开后亮屏恢复时自动连接已保存 WiFi；进入/亮屏时若已有 IP 但网关不通会自动复位 WiFi 芯片并重连；离开列表页会取消或丢弃未完成的加载和错误；播放期间 probe 向 Sony 补报 cloud 播放/暂停状态，禁用 AutoSleep |
| 文件 WebDAV | 索尼主页第二页下方新增“文件共享”图标（文件夹图标正下方最后格）；点击后进入独立文件共享页；页面内可扫描附近 WiFi、输入密码连接，不打开网易云。默认关闭，开启后 WebDAV 根目录为并列的 `INTERNAL/`（本机存储）与 `SDCARD/`（SD 卡）；隐藏设备备份、固件、CFW 等系统目录；关闭页面会停止共享并断开 WiFi。详见 [文件 WebDAV](docs/WEBDAV.md) |
| 播放 / 音效 | `libzx300_player_bridge.so` 在 `HgrmMediaPlayerApp` 内接管库存 PlayerService/SoundService；音效页使用库存 `EffectCtrlDmp` 的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl、直接源（Source Direct）；直接源计入网易云独立音效配置，开启时绕过全部 DSP，其他音效开关会关闭直接源；当前为 VPT-free。`network/cloud-player` 是 bridge 协议 helper；旧 `cloud-player.pcm`/`r20-worker` 回退不在当前参考配置中，源码仍保留可选实现 |
| 曲库刷新 | `sony-db-scan` 在线刷新 Sony MediaStore 曲库，不重启服务框架 |
| 网络 | WiFi 管理（Cinder NW-A50 模块与 `/data/wifi-zx300`，QML 可扫描/连接/忘记网络）；Cinder 模块不随本仓库分发；休眠后网关检查失败会自动复位芯片并重连已保存网络 |
| AstraPod | **不在本 fork 当前参考配置中**；AstraPod/Rockbox 的上游源码、补丁和旧构建资料仍保留，但当前 B 路线不构建、不运行、不验证 |

在网易云的「音乐」页，点「收藏与发现」下的「每日推荐」。连接 WiFi 或手机热点并登录后，播放器会直接从网易云获取当天为你推荐的歌曲。点歌名播放，也可用「播放全部」或「封面浏览」。推荐超过 20 首时，按现有播放队列容量分页，点「播放本页」播放当前页，在列表底部用上一页/可修改页码/下一页翻页。重新打开「每日推荐」会重新获取列表。

每日推荐的接口与列表结构参考了 [HyPlayer 的 NeteaseCloudMusicAPI](https://github.com/HyPlayer/NeteaseCloudMusicAPI/blob/main/NeteaseCloudMusicApi/CloudMusicApiProviders.cs) 和 [mygo-music-netease](https://github.com/sogud/mygo-music-netease/blob/main/index.js)。播放器复用本机已保存的网易云登录状态，无需部署这两个项目。项目地址也可在「设置 → 关于作者 → 开源致谢」查看。

网易云右上角的输出快捷菜单支持 3.5 mm、4.4 mm 平衡和 Sony 蓝牙；切换会保留当前歌曲和进度并自动续播，暂停状态也会保留。验证范围见 [音频输出说明](docs/AUDIO_OUTPUT.md)。

网易云播放页点“歌词”或轻点专辑封面，会立即定位当前播放句；换句采用渐变与平滑移动。手动翻看歌词后，停止滚动约 3.2 秒恢复跟随；点歌词可跳转到该句。长按封面仍可查看全屏封面。

当前源码在网易云「设置 → 关于作者」提供项目地址与第三方项目二维码。在线播放和预加载完成并校验通过后，歌曲保存到「设置 → 下载与缓存 → 下载文件夹」所选的位置：默认本机 `MUSIC/NetEase/`，也可以选择 SD 卡 `MUSIC` 或其子目录；SD 卡发布通过目标目录内的临时文件复制并改名，不依赖跨文件系统 `rename`。在 Sony 端更新音乐库后，可按文件夹查看。「设置 → 下载与缓存」可单独关闭“预缓存下一首”，避免预取下一首和手动下载/批量缓存争抢带宽；收藏专辑、每日推荐、歌单、搜索等实时列表的封面改用 240px 缩略图。批量缓存/缓存当前歌曲会复用已经完成并通过校验的当前流、预取流或缓存目录中的完整流（要求音质一致时），不会从 0 重新下载；界面操作会串行排队，前一步未完成时后续操作不再直接丢失。清理临时缓存会停止播放并保留完整歌曲。详见[保存规则与验证方法](docs/NETEASE_LIBRARY.md)。

更多功能见 [Sony 蓝牙耳机输出与锁屏播放](docs/BLUETOOTH_AUDIO.md)、[下载重试与进度恢复](docs/DOWNLOAD_RECOVERY.md)、[封面缓存](docs/COVER_ART_CACHE.md)和[连拼输入与歌词动画](docs/CHINESE_INPUT_AND_LYRICS.md)。文件共享见 [文件 WebDAV](docs/WEBDAV.md)。

60 FPS 是优化目标，并非全界面保证。蓝牙吞吐、视频软解码和图片加载仍会影响帧时间。PCM 所有收发组合、不同耳机/蓝牙设备以及长时间待机并未全部验证。手机扫描可能发现不了当前不可发现的设备；已保存设备可直接重连。

## 给开发者

以下命令是上游完整构建/首装开发参考，不是本 fork 指南中的 overlay 更新步骤。完整部署还需要构建 ARM 程序和校验首装包。

- `patches/astrapod-zx300.patch`：上游旧 AstraPod 适配；当前参考配置不使用，仅保留作上游开发参考。
- `resources/`：原创 Sony 注入界面与网易云 QML、字体和拼音数据；`resources/remix-qml-probe/libremix_qml_probe.so` 是去掉调试信息的探针发布资产（源码 `tools/remix_qml_probe.cpp`，构建见 [Remix QML probe](tools/remix_qml_probe.md)）。
- `tools/`：C/C++ 桥接、音频、显示接管、测帧与构建工具；`tools/remix_boot_image.py` 负责把 Wampy boot initrd 切到 Remix init。
- `tests/`：手势、缓存、音频、账号协议与 QML 回归。
- `installer/`：完整首次安装/回退，以及旧版增量更新入口。

```sh
# AstraPod 不在当前参考配置中；以下为 AstraPod 上游旧构建参考
python3 scripts/fetch_sources.py astrapod
python3 -m unittest discover -s installer/tests -v
```

完整 ARM 编译仍需要建立交叉工具链、匹配的依赖和用户自己设备的厂商运行库；历史构建脚本保留了 `/opt/zx300-toolchain` 等布局。它们不是一键固件生成器。见 [构建与依赖](docs/BUILD.md)、[模块与验证状态](docs/ARCHITECTURE.md)。

## 许可与分发

遵循 [LICENSE](LICENSE) 和各组件上游许可。

不提供 Sony 签名的整机恢复镜像；引导组件的来源与范围见对应安装说明。发布附件不含个人设备备份、账号、Cookie、配对密钥、个人媒体或私人设备日志。旧本地 DSEE worker（不在当前参考配置中）如构建时，只链接目标设备自带的 Sony 库；仓库不包含这些私有库。Apple 原版图标/字体/固件不随包分发，设备厂商驱动使用匹配设备上的版本。nano 风格保留程序绘制的后备界面，原版素材需要使用者自行提供；外观可能与私人开发版不同。本项目与 Sony、Apple、网易和哔哩哔哩无隶属关系。
