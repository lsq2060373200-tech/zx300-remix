# 用 AI 更新当前 ZX300 Remix 配置（NW-ZX300A / Walkman One 01.10）

**这是 `lsq2060373200-tech/zx300-remix` 的当前配置 fork，不是上游官方发行版。** 它基于上游 `kai-wu-cortex/zx300-remix` 在 2026-12-21 的 `main` 基线 `8166383`，记录并分享这台 NW-ZX300A 的源码与当前功能。本 fork 只提供**已有匹配基线上的更新流程**；没有经过验证的原厂机或全新首装流程。原厂机、其他机型/固件、没有现有 Remix 基线或状态不明的设备，请停下并人工确认，禁止照搬本指南的写入步骤。

## 参考设备与范围

- 设备：NW-ZX300A，Walkman One 01.10（`/proc/cmdline` 中模型 ID `0x21000008`），root ADB。
- 基线：已有可用的 ZX300 Remix 安装（至少包含 `/system/vendor/rockbox-zx300/launcher`、`network/cloud-player`、`network/cloud-music`、`sony-cloud-body.js` 和基础 `run.sh`）。
- 当前参考配置不构建、不安装 **wiliwili**。本指南的 overlay 只替换下文列出的系统文件，不删除基线中已有的其他文件，也不修改账号、音乐、缓存、队列、数据库或 `/data/zx300-remix-first` 安装事务记录。
- 本地 DSEE 功能需要目标设备自己的 Sony 音频库（`libSoundServiceFw.so`、`libc++.so`、`libcxxrt.so` 及匹配头文件）。只能从目标设备或该设备的可信备份中取得，禁止下载或借用未知来源、其他设备的私有库。

## 复制给 AI

> 请从 `https://github.com/lsq2060373200-tech/zx300-remix` 的 `main` 获取当前配置源码，并严格按照仓库根目录的 `AGENTS.md` 和本文件为我更新 ZX300。先把仓库克隆到新的干净目录，运行 `python3 -B scripts/check_install_source.py`，记录完整提交号；不要使用旧 Release、旧 tag 或缓存。
>
> 先只读核对：设备必须是 NW-ZX300A、Walkman One 01.10（模型 ID `0x21000008`）、root ADB，已有可用的 ZX300 Remix 基线，且没有未完成的更新事务。当前参考配置不包含 wiliwili。任何条件不匹配就停下并报告；不要刷机、刷 Wampy/Walkman One、清空旧事务、运行全新首装，或使用其他设备的库/备份。
>
> 写入前备份所有将被替换的文件并记录 SHA-256，取得我的明确授权。按本指南构建 launcher、cloud-player、sony-cloud-body.js、cloud-music、sony-db-scan 和 r20-worker；r20-worker 只能用目标设备自己的 Sony 库构建。设备检查、构建、哈希、路径和备份全部通过后才写入；写入后正常重启并验证。禁止把账号、Cookie、配对密钥、个人音乐、设备备份或日志复制到仓库。
>
> 最后报告源码提交号、各文件 SHA-256、备份位置、安装与验收结果、仍未验证的项目。需要实体操作、缺少工具链/设备库或遇到不兼容时再联系我。

## 当前配置的主要功能

- 网易云音乐：专辑艺术家、发行年份、专辑总曲目数、光盘总数写入 MP3/FLAC 标签；双语 LRC（`〔译〕` 行；下载 LRC 为 UTF-8 且时间戳两位小数）和实时翻译；下载音频内嵌封面，不再写独立封面 JPG；专辑元数据按专辑缓存；下载进度条与百分比；播放页工具按钮居中并调整右侧两个按钮的顺序；放大歌词翻译字号；移除 Walkman 首页入口文字和入口黑色底板（入口只保留图标）；收藏专辑、每日推荐、歌单、搜索等实时列表封面使用 240px 缩略图（修复专辑封面不显示）；「设置 → 下载与缓存」新增“预缓存下一首”开关，可在下载时关闭以避免抢占带宽；暂停播放时冻结当前流并停止自动缓存；批量缓存/缓存当前歌曲会复用已经完成并通过校验的当前/预取流或缓存目录中的完整流；界面动作串行排队，前一步未完成时后续操作不会丢失。
- 在线刷新 Sony 曲库：`sony-db-scan` 在当前服务中触发 MediaStoreService 扫描，不重启 Sony 服务框架。
- 本地音乐：只读文件夹浏览和本地 MP3/FLAC 标签、封面解析；不接收任意外部文件路径。
- 本地 DSEE R25.7：`cloud-player` 使用 Rust PCM transport，`r20-worker` 驱动设备本地 Sony 音频库中的 DSEE 路径，并支持 DN/EQ/DC/Vinyl 及音效页/状态徽标。详见 [R25.7 本地 DSEE 说明](tools/native-cloud/R25.7-LOCAL-DSEE.md)。
- 其他上游功能（网易云每日推荐、离线缓存、蓝牙 PAN、AstraPod 等）仍在本 fork 源码中；本参考配置不使用 wiliwili。

## AI 调用顺序

### 1. 获取源码并固定本次提交

使用新的本机目录，不要覆盖旧工作区。按 [构建与依赖](docs/BUILD.md) 准备 ARM 工具链、Python 3.10+、Git、ADB，以及 ARM 目标 Rust 工具链（`rustup target add armv7-unknown-linux-gnueabihf`）。本 overlay 不需要构建 wiliwili 运行库。

```sh
git clone --branch main --single-branch --no-tags https://github.com/lsq2060373200-tech/zx300-remix.git zx300-remix-source
cd zx300-remix-source
python3 -B scripts/check_install_source.py
```

脚本核对本 fork 的远程 `main` 与本地 HEAD、确认工作区干净。它不连接播放器。成功后保存完整 `source_commit`。如果无法访问 GitHub、HEAD 不一致或工作区有额外改动，先解决来源问题，保留用户文件；不要改用历史包。

### 2. 只读核对设备

使用用户确认的唯一 ADB 序列号。以下检查只读，不写入设备：

```sh
adb shell id -u
# 应为 0（root ADB）

adb shell 'cat /proc/cmdline'
# 应含 icx_pm_helper.icx_modelid=0x21000008

adb shell 'for f in /system/vendor/rockbox-zx300/launcher /system/vendor/rockbox-zx300/network/cloud-player /system/vendor/rockbox-zx300/network/cloud-music /system/vendor/rockbox-zx300/sony-cloud-body.js /system/vendor/unknown321/dsee-r20/r20-worker; do test -e "$f" && echo "OK $f" || echo "MISSING $f"; done'
adb shell 'ls -la /data/zx300-remix-first 2>/dev/null'
```

- 任一必需基线文件缺失，或设备型号/固件不是上述参考环境：停止并报告；不要用 overlay 当作全新首装。
- 如果 `/data/zx300-remix-first` 存在但缺少 `complete`，或设备正处于 WALKMAN 更新/安装画面：保持供电和 USB，不要写入、重启或重刷，按 [更新停滞时的只读检查](docs/UPDATE_STALLED.md) 处理后停止。
- 播放器正在播放或待机更新时，先停止播放并关闭正在进行的操作；写入前应处于空闲状态。

### 3. 备份与授权

把所有将被替换的当前文件保存到目标电脑上一个新的备份目录（不要放进本仓库），并记录 SHA-256：

```text
/system/vendor/rockbox-zx300/launcher
/system/vendor/rockbox-zx300/sony-cloud-body.js
/system/vendor/rockbox-zx300/network/cloud-player
/system/vendor/rockbox-zx300/network/cloud-music
/system/vendor/rockbox-zx300/network/sony-db-scan
/system/vendor/unknown321/dsee-r20/r20-worker
```

`sony-db-scan` 或 `r20-worker` 若在目标设备上不存在，记录“原本不存在”，不要从其他设备补入。保留 `/data/rockbox-zx300`、`/contents/.astrapod-zx300/cloud`、账号、队列、缓存和数据库；不要上传或提交这些内容。只有在用户明确授权后才执行写入。

### 4. 构建当前 overlay

下面命令以仓库根目录为当前目录。工具链和依赖的布局见 [构建与依赖](docs/BUILD.md)；参考构建使用 `/opt/zx300-toolchain`，Rust 需要 `armv7-unknown-linux-gnueabihf` 目标。

```sh
export ZX300_NO_WILIWILI=1
export NATIVE_CLOUD_OUT="$PWD/../overlay-build"
export ZX300_POLICY_TEST=0
sh tools/build_native_cloud.sh
ZX300_RUST_LITE=0 sh tools/build_cloud_music.sh
ZX300_SONY_LIB_DIR=/path/to/device-sony-libs \
ZX300_LIBCXX_INCLUDE=/path/to/libcxx/include \
  sh tools/build_local_dsee_worker.sh

# 参考设备使用去除符号后的二进制；用目标工具链 strip，再核对大小和哈希。
/opt/zx300-toolchain/bin/zx300-strip "$NATIVE_CLOUD_OUT/launcher" \
  "$NATIVE_CLOUD_OUT/cloud-player" build/local-dsee/r20-worker
```

- `NATIVE_CLOUD_OUT` 应指向新的输出目录；`build_native_cloud.sh` 生成 `launcher`、`cloud-player`、`sony-cloud-body.js` 和 `sony-db-scan`。
- `ZX300_POLICY_TEST=0` 跳过针对构建主机的 Rust policy 测试（参考主机构建方式）；目标 ARM 代码仍会构建。
- `ZX300_RUST_LITE=0` 是参考配置使用的 cloud-music 构建方式。
- `ZX300_SONY_LIB_DIR` 必须包含目标设备的 `libSoundServiceFw.so`、`libc++.so`、`libcxxrt.so`；`ZX300_LIBCXX_INCLUDE` 指向匹配的 libc++ 头文件。使用 `tools/native-cloud/R25.7-LOCAL-DSEE.md` 的说明，只从目标设备取库；构建产物默认在 `build/local-dsee/r20-worker`。
- 任一构建失败或缺依赖时停止，不要用上次或别人的二进制补上。记录构建产物及 SHA-256。

### 5. 写入设备（需已授权）

在写入前再次确认没有未完成的更新、没有音频播放，并已取得备份和用户授权。下面给出部署路径与权限，命令应替换为实际路径：

| 构建产物 | 设备目标 | 权限 |
| --- | --- | --- |
| `$NATIVE_CLOUD_OUT/launcher` | `/system/vendor/rockbox-zx300/launcher` | 755 |
| `$NATIVE_CLOUD_OUT/cloud-player` | `/system/vendor/rockbox-zx300/network/cloud-player` | 755 |
| `$NATIVE_CLOUD_OUT/sony-cloud-body.js` | `/system/vendor/rockbox-zx300/sony-cloud-body.js` | 644 |
| `build/pan-r22/cloud-music` | `/system/vendor/rockbox-zx300/network/cloud-music` | 755 |
| `$NATIVE_CLOUD_OUT/sony-db-scan` | `/system/vendor/rockbox-zx300/network/sony-db-scan` | 755 |
| `build/local-dsee/r20-worker` | `/system/vendor/unknown321/dsee-r20/r20-worker` | 755 |

建议先把六个产物 push 到 `/data/local/tmp/remix-overlay/`，检查设备上 `id -u` 为 0 且目标目录存在；然后在 `adb shell` 中：

```sh
B=/system/xbin/busybox
$B mount -o remount,rw /system
# 对每个目标先 cp 到 *.new，再 mv 覆盖，chmod 后 sync；
# 不要删除目录、不要动 /data、/contents 或 /data/zx300-remix-first。
$B sync
$B mount -o remount,ro /system
```

- 必须使用原子替换（先写 `.new` 再 `mv`），不要把正在使用的文件截断写入。
- 若 `/system/vendor/unknown321/dsee-r20` 不存在，停止；这说明目标不是参考 DSEE 基线，不要在未知目录中创建私有库。
- 参考 DSEE 4x 运行要求 `/contents/zx300-dsee-cloud/r257/shadow` 和 `/contents/zx300-dsee-cloud/r257/enabled` 存在；若目录或标志缺失，先停止并按 [R25.7 本地 DSEE 说明](tools/native-cloud/R25.7-LOCAL-DSEE.md) 核对，不要自行写入未知 DMP 状态。
- 写入完成后执行一次正常重启。不要在更新条/事务进行中重启；如出现异常，保留原文件和日志。

### 6. 验收与报告

重启后先只读核对设备文件哈希与备份/主机产物一致，再由用户确认：

- Walkman 首页网易云入口只有图标，无“网易云音乐”文字和入口黑色底板，且不遮挡其他入口。
- 打开网易云，检查播放页、歌词/翻译、下载页和本地音乐功能；不要自行启动播放或调整音量，除非用户授权。
- 打开「收藏的专辑」，确认能正常显示专辑缩略封面；进入「设置 → 下载与缓存」，确认“预缓存下一首”开关存在并可切换（验收时不要替用户改动其最终设置）。
- 关闭“播放时自动缓存”，播放歌曲到当前流缓存 100% 后，从界面触发“缓存当前歌曲”，确认音频下载 worker 没有重新从 0 开始（批量状态直接进入补齐封面/保存）。
- 快速连续触发两个操作（例如播放后立即按下一首，或操作未完成时切换设置/翻页），确认后一步不会静默丢失，且按先后顺序生效。
- 按 [R25.7 本地 DSEE 说明](tools/native-cloud/R25.7-LOCAL-DSEE.md) 检查 `/tmp/zx300-r257-status.json` 和设备状态；DSEE 可能需要用户播放兼容音频后才会进入 4x。
- 检查 `sony-db-scan` 已存在、权限正确。在线曲库刷新可由用户从界面触发；不要未经授权替用户执行整库扫描。
- 最后报告 `source_commit`、六个产物的 SHA-256、备份路径、实际修改的文件、验证结果和仍未验证的项目。如果任何一步没有通过，说明停在哪一步，不要声称安装完成。

## 限制与恢复

- 本指南只在本机 NW-ZX300A / Walkman One 01.10 / 现有 ZX300 Remix 基线上验证；不能据此声称支持原厂机、全新首装、其他机型、其他固件或 wiliwili。
- overlay 不走 Wampy/Remix 首装事务，只替换上表文件；回退时用第 3 步备份覆盖回原路径、恢复权限并正常重启。不要把“文件已复制”当作事务已恢复。
- 更新前保留旧源码、备份、产物和哈希；下一次更新仍从本 fork 的 `main` 核对，不要回落到历史 Release/tag。
- 上游的 `docs/FIRST_INSTALL.md` 与 `docs/BUILD.md` 仍保留作基础安装和构建参考；它们描述的是上游/首装语境，不是本 fork 的已验证 overlay 路径。需要全新首装时先停下并由人工决定方案。
