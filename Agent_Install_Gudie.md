# 用 AI 更新当前 ZX300 Remix 配置（NW-ZX300A / Walkman One 01.10）

**这是 `lsq2060373200-tech/zx300-remix` 的当前配置 fork，不是上游官方发行版。** 本指南用于**已有当前 B 路线基线的设备**做 overlay 更新：Remix 自有 init、库存 `libqeglfs.so` + Remix 探针、Wampy-free 运行时、`PlayerService` bridge、VPT-free。原厂机、仍由 Wampy/旧 qeglfs 启动的设备、其他机型/固件或状态不明的设备必须停下；完整源码首装流程见 [源码首装](docs/FIRST_INSTALL.md)，当前配置的组件/构建说明见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。

> **需要源码首装时**：Windows/源码安装器原先固定使用的上游 `v0.4.0` core 附件已失效。当前 fork 的 [0.4.0 核心包补档](docs/CORE_PACKAGE_0.4.0.md) 提供可校验的 `zx300-remix-core-0.4.0.zip` 和 `prepare` 参数；按 [源码首装](docs/FIRST_INSTALL.md) 使用。本页的 overlay 步骤仍不适用于原厂/Wampy 首装。

## 参考设备与范围

- 设备：NW-ZX300A，Walkman One 01.10（`/proc/cmdline` 中模型 ID `0x21000008`），root ADB。
- 基线：当前 B 路线 Remix，至少有 `/init.remix.rc`、库存 `libqeglfs.so`、`/system/vendor/rockbox-zx300` 基础文件、`libremix_qml_probe.so` 和 Remix 启动脚本。bridge 库/包装器可以尚不存在，本指南会安装它们。
- 当前参考配置不构建、不安装 **wiliwili**；WiFi 模块属于单独的设备组件，见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- 本地 DSEE worker/R25.7 PCM 仅作为 bridge 不可用时的回退，不再是主播放路径；它们不是必须安装项。
- 只适用于本指南列出的文件；不修改 boot 镜像、`/init.rc`、`libqeglfs.so`、WiFi 模块或 Sony 私有库。需要切换 Wampy-free boot、qeglfs 或清掉 Wampy payload 时，应改走源码首装 + `finalize`。

## 复制给 AI

> 请从 `https://github.com/lsq2060373200-tech/zx300-remix` 的 `main` 获取当前配置源码，先完整阅读 `AGENTS.md`、本文件和 [当前配置安装资料](docs/CURRENT_INSTALL.md)。先克隆到新的干净目录，运行 `python3 -B scripts/check_install_source.py`，记录完整提交号；不要使用旧 Release、旧 tag 或缓存。
>
> 先只读核对：设备必须是 NW-ZX300A、Walkman One 01.10（模型 ID `0x21000008`）、root ADB；启动必须已是 Remix init（`/init.rc` import `init.remix.rc`，无 `/init.wampy.rc`），且 `libqeglfs.so` 为库存库。存在未完成的安装/更新事务或基线不符就停下并报告；不要刷 Wampy、不要调用 `first_install.py prepare/install/finalize`、不要清空旧事务。
>
> 按本指南构建当前 overlay 产物：launcher、cloud-music、sony-cloud-body.js、sony-db-scan、bridge 库、bridge 协议 helper（安装为 `network/cloud-player`）、`cloud-player.pcm` 回退及当前脚本/探针。bridge 和可选本地 DSEE worker 只能链接目标设备自己的 Sony 库。不要用旧版 C `cloud-player` 覆盖 bridge 协议 helper。
>
> 写入前备份所有将被替换的文件并记录 SHA-256，取得我的明确授权。只按本指南表格和 `AGENTS.md` 更新文件；`HgrmMediaPlayerApp.appcfg` 只把 `command` 改为指向 `hgrm-bridge-launch.sh`，不得破坏原文件其他字段。写入后正常重启并验证 Wampy-free 启动、探针/bridge、开机动画自然停止、PlayerService/音效路径和 WiFi（如已安装）。禁止把账号、Cookie、配对密钥、个人音乐、设备备份、`wpa.conf` 或日志复制到仓库。
>
> 最后报告源码提交号、各文件 SHA-256、备份位置、安装与验收结果、仍未验证的项目。需要实体操作、缺少工具链/设备库或遇到不兼容时再联系我。

## 当前配置的主要功能

- 网易云音乐：专辑艺术家、年份、曲目总数、光盘总数写入 MP3/FLAC；双语 LRC 与实时翻译；下载音频内嵌封面；缓存/下载进度、预取开关、暂停冻结；批量缓存复用已验证流；界面操作串行排队；实时列表 240px 缩略封面；播放页底部按钮布局和乐句定位。
- 播放/音效：`HgrmMediaPlayerApp` 内的 `libzx300_player_bridge.so` 接管库存 PlayerService，网易云音频由 Sony 引擎/音效链处理；音效页的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl 编辑库存 `EffectCtrlDmp`；当前参考配置为 VPT-free。旧 R25.7 本地 DSEE/PCM helper 只是回退。
- 网络：QML 支持 WiFi 扫描、连接、忘记网络；Bluetooth PAN 代码仍在源码中。WiFi 需要单独的 Cinder NW-A50 模块/用户态部署。
- 在线曲库刷新：`sony-db-scan` 在不重启 Sony 服务框架的情况下触发 MediaStoreService 扫描。
- 其他上游功能（每日推荐、离线缓存、AstraPod 等）仍在本 fork 源码中；当前参考配置不使用 wiliwili。

## AI 调用顺序

### 1. 获取源码并固定提交

准备 Python 3.10+、Git、ADB、Linux ARM 交叉工具链、目标 Rust 工具链和当前设备的 Sony 运行时库/头文件；详见 [构建与依赖](docs/BUILD.md)。overlay 不需要构建 wiliwili，也不需要重新生成 boot 镜像。

```sh
git clone --branch main --single-branch --no-tags https://github.com/lsq2060373200-tech/zx300-remix.git zx300-remix-source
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
/system/vendor/rockbox-zx300/network/cloud-player.pcm
/system/vendor/rockbox-zx300/network/wifictl.sh
/system/vendor/rockbox-zx300/libzx300_player_bridge.so
/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh
/system/vendor/rockbox-zx300/libremix_qml_probe.so
/system/vendor/rockbox-zx300/remix-boot.sh
/system/vendor/rockbox-zx300/sony-cloud-entry.sh
/system/vendor/rockbox-zx300/sony-handoff.sh
/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg
```

缺少的旧文件也要记录；可选的 `/system/vendor/unknown321/dsee-r20/r20-worker` 如存在则备份，但不要在本次更新中删除它。写入前取得用户明确授权；只用目标设备自己的 Sony 库/头文件，禁止使用其他设备或未知来源的库。

### 4. 构建

以仓库根目录为工作区，使用新的输出目录。先构建基础部件：

```sh
export SRC="$PWD"
export OUT="$PWD/../zx300-current-build"
export SONY_SYSROOT=/path/to/device-sysroot
export SONY_LIBS=/path/to/device-sony-libs

ZX300_NO_WILIWILI=1 NATIVE_CLOUD_OUT="$OUT" sh tools/build_native_cloud.sh
cp "$OUT/cloud-player" "$OUT/cloud-player.pcm"   # 旧 C helper，仅作回退
sh tools/build_cloud_music.sh
cp build/pan-r22/cloud-music "$OUT/cloud-music"
```

bridge 库和协议 helper 需要目标设备的 Sony 库、头文件和 ARM C++ 工具链；构建命令及依赖见 [NetEase → Walkman PlayerService 集成说明](tools/native-cloud/WALKMAN_PLAYER_NOTES.md)。关键产物是：

- `libzx300_player_bridge.so`：来自 `tools/player-bridge/zx300_player_bridge.cpp`，在 `HgrmMediaPlayerApp` 内加载。
- `cloud-player`：来自 `tools/player-bridge/bridge_player.cpp`，安装为 `network/cloud-player`，是 bridge 协议 helper。
- `cloud-player.pcm`：来自 `tools/native-cloud/player.c` 的旧 C helper，仅作 bridge 不可用时的回退。
- 探针使用仓库资产 `resources/remix-qml-probe/libremix_qml_probe.so`（当前 SHA-256 `7d3499...`），不要现场加载旧未 strip 构建。
- 只有需要本地 DSEE 回退时才构建 `r20-worker`；方法和设备 Sony 库要求见 [R25.7 本地 DSEE 说明](tools/native-cloud/R25.7-LOCAL-DSEE.md)。

### 5. 安装当前 overlay

将所有替换按“临时文件 + 校验 + rename”写入，保持权限；下表是当前参考配置的完整 overlay：

| 源 / 产物 | 设备目标 |
| --- | --- |
| `$OUT/launcher` | `/system/vendor/rockbox-zx300/launcher` |
| `$OUT/sony-cloud-body.js` | `/system/vendor/rockbox-zx300/sony-cloud-body.js` |
| `$OUT/cloud-music` | `/system/vendor/rockbox-zx300/network/cloud-music` |
| `$OUT/sony-db-scan` | `/system/vendor/rockbox-zx300/network/sony-db-scan` |
| `$OUT/cloud-player`（bridge helper） | `/system/vendor/rockbox-zx300/network/cloud-player` |
| `$OUT/cloud-player.pcm`（回退） | `/system/vendor/rockbox-zx300/network/cloud-player.pcm` |
| `$OUT/libzx300_player_bridge.so` | `/system/vendor/rockbox-zx300/libzx300_player_bridge.so` |
| `tools/hgrm_bridge_launch_remix_probe.sh` | `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` |
| `resources/remix-qml-probe/libremix_qml_probe.so` | `/system/vendor/rockbox-zx300/libremix_qml_probe.so` |
| `tools/remix_boot.sh` | `/system/vendor/rockbox-zx300/remix-boot.sh` |
| `tools/zx300_sony_cloud_entry.sh` | `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` |
| `tools/zx300_sony_handoff.sh` | `/system/vendor/rockbox-zx300/sony-handoff.sh` |
| `tools/pan/wifictl.sh` | `/system/vendor/rockbox-zx300/network/wifictl.sh` |

- 可执行文件使用 `0755`，共享库/JS/配置使用 `0644`；属主按原文件。
- 最后将 `/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg` 的 `command` 行从当前值改为
  `command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`；保留 `name`、`type`、`hidden` 等字段，并保留备份。
- 不替换 `/system/vendor/sony/plugins/platforms/libqeglfs.so`、`/init.rc` 或 boot 镜像。缺少 Wampy-free init/stock qeglfs/probe 基线时，本表格不适用；先走 [源码首装](docs/FIRST_INSTALL.md)。
- 若设备还没有 bridge 所需的 Sony 私有库或设备库不匹配，停止并报告；不要从其他设备借用。

### 6. 重启与验证

写入成功后确认 `/system` 恢复只读、文件哈希正确，再按用户授权正常重启。重启后至少检查：

- `/init.remix.rc` 生效、无 Wampy/pstserver；`libqeglfs.so` 仍为库存 hash。
- `HgrmMediaPlayerApp` 运行，映射了 `libzx300_player_bridge.so` 和 `libremix_qml_probe.so`；`appcfg` 的 command 指向 `hgrm-bridge-launch.sh`。
- `/data/player-bridge-guard/healthy` 存在，`/tmp/zx300-walkman-player.sock` 存在；读取 `/r256-status` 确认 bridge 状态。
- 开机动画在 `FullLoading` 后仍显示，并在 `OpenInputContextPlugin` 后自然停止；logcat 中没有 `/xbin/killall` 共享库加载错误。`remix-boot.sh` 不应有提前的 `ctl.stop bootanimation`。
- 网易云播放走库存 PlayerService；音效页读取/修改库存 EffectCtrlDmp，VPT-free；本地 R25.7 worker 不应被当作当前主路径。
- WiFi 已部署时检查扫描/连接；未部署时不得把缺少 Cinder 模块误报为 Remix 故障。
- 完成后再报告 `source_commit`、各文件 SHA-256、备份路径、修改文件、验证结果和未验证项目。

## 限制与恢复

- 本指南只在本机 NW-ZX300A / Walkman One 01.10 / 当前 B 路线基线上验证；不能据此声称支持原厂机、全新首装、其他机型/固件或 wiliwili。
- 本指南不修改 boot/init/qeglfs，也不自动处理 WiFi 模块。完整当前配置的组件来源、WiFi 部署和首装基础见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- 源码首装+`finalize` 仍须整链真机验收；当前参考机的 bridge/WiFi 是分段 overlay，不是原厂一键首装包的一部分。
- overlay 回退时使用本次备份覆盖原文件、恢复权限并正常重启；不要删除 `/data/zx300-remix-first` 或旧事务记录。
- 更新前保留旧源码、备份、产物和哈希；下一次更新仍从本 fork 的 `main` 核对，不要回落到历史 Release/tag。
- 禁止复制账号、Cookie、配对密钥、个人音乐、`wpa.conf`、设备备份或日志到仓库或公开位置。
