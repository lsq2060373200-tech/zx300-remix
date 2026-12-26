# ZX300 Remix 源码首装

> **从原厂 Sony 2.02 开始？** 先看 [从原厂 2.02 开始安装](INSTALL_FROM_2.02.md)，其中包括原厂 2.02、Wampy、可选 Walkman One 的下载和路线选择。
>
> **本 fork 的当前更新流程见 [AI 更新指南](../Agent_Install_Gudie.md)，当前运行时及 bridge/WiFi 的安装资料见 [当前配置安装资料](CURRENT_INSTALL.md)。** 本页保留作源码基础首装参考，不是本 fork 已验证的 overlay 更新路径。参考环境是 NW-ZX300A / Walkman One 01.10（模型 ID `0x21000008`）；原厂机、全新首装、其他固件或状态不明的设备请先停下由人工确认，不要套用本页覆盖现有 Remix 或清空旧事务。

安装入口为本 fork 的 [main](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/tree/main)。它已包含上游 1.3 的改动及本 fork 的当前配置源码。今后的源码也以远程 `main` 为准。请先阅读[AI 调用规则](../AGENTS.md)和[源码核对步骤](../Agent_Install_Gudie.md)，不要下载旧 Remix Release。

> 当前 B 路线不使用 AstraPod；本页保留的是源码首装/上游旧 core 参考，现有首装 core 仍可能包含旧 AstraPod 载荷，但当前参考配置不启动它们。

> **2026-12-23 core 补档**：上游 `v0.4.0` Release 的 core 附件已不可用。需要 `zx300-remix-core-0.4.0.zip` 时，可直接使用 [补档下载](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/download/v0.4.0-core.20261223/zx300-remix-core-0.4.0.zip)，SHA-256 为 `8fd661ba0c993cb82e84fa01964ec97f75a262eacf4b8fc8c0aa41df5071fb05`，详情见 [核心包补档](CORE_PACKAGE_0.4.0.md)。下载后的校验、`prepare` 参数和旧 EXE 限制见该页。若要在本机从当前 HEAD 重新打包，仍按下面的第 1 节执行。

> **本 fork 的 qeglfs/probe 与 Wampy 最终清理**：首次安装事务会把 Wampy `libqeglfs.so` 换成库存 `libqeglfs.so_vendor`，安装 `libremix_qml_probe.so`，入口脚本改用 probe 的 trigger/result 协议。Wampy 仍用于首装阶段开启 root ADB；`first_install.py verify` 通过后可执行 `finalize`，切换为 Remix 自己的 init 服务、移除 Wampy payload，并恢复 Sony `*_vendor` 文件。ADB 由标准 adbd/USB 配置保留。该完整首装链仍须真机验收。

> **当前参考配置还需 bridge 与 WiFi（基础层之后）**：本页的 `first_install` + `finalize` 生成 Remix init、库存 qeglfs 和 probe 基础层；`scripts/build_first_install_native.sh` 现在会构建无回退的 bridge 协议 helper 并纳入 core，但 bridge 库、`hgrm-bridge-launch.sh`、`appcfg` 的 bridge command、WiFi 控制/启动脚本以及 Cinder WiFi 模块尚未纳入该核心包。基础层完成后，按 [当前配置安装资料](CURRENT_INSTALL.md) 和 [AI 更新指南](../Agent_Install_Gudie.md) 补齐。参考机当前 B 路线是分段验证的 overlay，不要把本页当作已验证的一键当前配置首装。

## 先判断是否适用

本页用于 Sony 原厂系统经匹配的 Wampy 引导后**首次部署** Remix。默认保留 Sony，原厂无需刷 Walkman One。已装 Wampy 时须先核对版本和文件哈希。已装 Remix、已回退、存在旧事务或固件来源不明时，先核对原记录和兼容路径，勿执行下方首装命令。若仍显示 WALKMAN 更新条，保持接线和供电，按[只读检查](UPDATE_STALLED.md)处理。

在接触设备前核对机型、Sony 基础固件和引导支持范围。`installer/first_install/layout.py` 中模型标识只是预检的一部分。仍须逐项匹配 Sony 和蓝牙接口、Wampy 文件及启动配置。64 GB NW-ZX300 尚缺真机闭环验证。不能按容量猜测型号，也不能将另一台设备的原件作为输入。

## 1. 在电脑上构建并核对

从干净的 `main` 工作区根目录运行。准备 Python 3.10+、Git、ADB 和[构建说明](BUILD.md)所需的 Linux ARM 交叉工具链。先执行 `python3 -B scripts/check_install_source.py` 并记录完整提交号。当前参考配置不启动 AstraPod；现有首装 core 仍可能包含 AstraPod 旧载荷，重打这类旧 core 时继续沿用上游打包步骤。先完成本轮的 AstraPod、原生程序、普通 PAN 和 PAN + A2DP 客户端构建。单独生成界面 ZIP 无法完成安装。

首装构建前导出 `SONY_SYSROOT` 和 `SONY_LIBS`（目标 C++ 运行时库）；`scripts/build_first_install_native.sh` 会用它们构建无回退的 bridge helper。

以下为 Linux 构建示例。`BUILD_WORKSPACE` 指向本轮工作区，`NATIVE_DIR`、`PAN_CLIENT` 和 `PAN_AUDIO` 分别指向原生程序目录及本次编译的两个客户端。使用全新的输出目录，并在运行前确认实际输入。若缺少依赖或无法重建完整载荷，先停止，保留原设备状态。

```sh
python3 -B scripts/package_first_install.py \
  --build-workspace "$BUILD_WORKSPACE" --native "$NATIVE_DIR" \
  --pan-client "$PAN_CLIENT" --pan-audio "$PAN_AUDIO" \
  --out ../remix-build/core.zip
python3 -B installer/first_install.py prepare --base stock \
  --core ../remix-build/core.zip --out ../remix-build/prepared
python3 -B scripts/check_install_source.py --core ../remix-build/core.zip \
  --full ../remix-build/prepared/zx300-remix-full.zip
```

逐条执行，任一步失败立即停止。仅对原厂使用 `--base stock`。`prepare` 依据本提交的 [Wampy 锁](../installer/first_install/bootstrap.lock.json)和[运行库锁](../installer/first_install/runtime.lock.json)组装完整包。校验 `prepared/SHA256SUMS`，确认两次 `source_commit` 相同，保存核心包、完整包及摘要。写入前若 `main` 已更新，重新按新提交构建并预检。开始引导后固定本次提交，后续仅复核本轮记录和文件，不中途换包。

## 2. 备份并按上游流程准备 Wampy

只连接目标播放器，确保电量至少 50%，停止播放，备份个人文件。引导前按 [Wampy 备份说明](https://github.com/unknown321/wampy/blob/master/BACKUP.md)保存并验证本机系统备份，另存一份到本地的其他介质。后续 Remix 事务的文件备份只涵盖被替换的文件。核对用户授权后再开始设备操作。

原厂设备参照 [Wampy 上游安装说明](https://github.com/unknown321/wampy/blob/master/INSTALL.md)，使用已校验的 `prepared` 内匹配的 Wampy v1.14.1 引导和卸载材料。Windows 引导选择内置存储，按上游要求开启 USB 存储共享，核对型号和原厂状态。原厂在 Walkman One 询问处选择 **No**。这里使用的是上游 Wampy 引导工具，不要运行旧 Remix EXE。引导会改动启动环境，更新时勿断电、拔线或重复启动。

已有完全匹配的 Wampy 时跳过重复引导。等待 Sony 数据库创建完成，拨动 HOLD 打开 Wampy，再解除 HOLD。选择 **Settings → Misc → Debug → Start ADB daemon (next boot)**，正常重启。接回 USB 并关闭存储共享。在电脑用 `adb devices` 确认唯一目标。序列号只在本机使用，不贴进聊天或提交到仓库。

## 3. 先预检，再安装

将 `YOUR_ADB_SERIAL` 替换为本机确认的播放器序列号。为本次事务选一个不存在的独立备份目录。前两条命令只用于预检。

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL doctor
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL install ../remix-build/prepared/zx300-remix-full.zip --backup-dir ../remix-backups/my-zx300
```

确认文件摘要、机型、接口哈希、Wampy、挂载状态、空间、备份和事务均符合要求。停止音频并退出接管屏幕的应用，取得用户明确的安装授权后才执行写入。

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL install ../remix-build/prepared/zx300-remix-full.zip --backup-dir ../remix-backups/my-zx300 --apply
```

安装器保存本机的 Wampy 启动文件和 Sony 启动配置，并在播放器 `/contents/ZX300-Remix-Backups/<事务编号>/` 保留原件。核对安装收据、文件校验和只读挂载。仅在安装明确完成并提示重启后执行一次获授权的正常重启。回到 Sony 首页并等待服务就绪，再运行验收。

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL verify
```

`verify` 检查安装标记、服务和 Sony 显示库。另行确认 Sony 两页首页、网易云、当前网络（WiFi/热点）、耳机输出、锁屏唤醒和退出返回。bridge 与 WiFi 的当前 overlay 补齐见 [当前配置安装资料](CURRENT_INSTALL.md)。将完整提交号、文件摘要、安装和验收结果及备份位置保存在本机。

## 4. 首次验收后的最终清理

Wampy 在首装阶段承担两项临时工作：开启 root ADB，以及通过 Wampy 的启动服务调用 Remix 包装器。确认 `verify` 通过后，执行最终清理，把启动镜像切到 Remix 自己的 init 服务，并删除 Wampy payload；ADB 由系统标准 `adbd`/USB 配置保留，不再依赖 Wampy。请使用一个新的备份目录；前一条命令只预检，后一条才写入。

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL finalize --backup-dir ../remix-backups/my-zx300-finalize
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL finalize --backup-dir ../remix-backups/my-zx300-finalize --apply
```

清理会先把当前完整 boot 分区、Wampy payload 和当前 Sony 文件备份到主机及播放器的 `/contents/ZX300-Remix-Finalize/<事务编号>/`；写入新 boot 成功后，删除 `/system/vendor/unknown321/{bin,lib,usr,modules}`、`/system/usr/lib/locale`、`/contents/wampy` 和 `/system/vendor/sony/lib/libprotobuf.so.32`，并从 `libqeglfs.so_vendor`、`libAudioAnalyzerService.so_vendor`、`libTunerPlayerService.so_vendor`、`HgrmMediaPlayerApp_vendor` 恢复 Sony 原件。成功提示后正常重启；重启后重新确认 ADB、Launcher 和播放。`finalize` 不会自动重启。

**注意**：清理完成后，`first_install.py rollback` 会被明确拒绝；`finalize` 自己的主机/设备备份仍保留，用于诊断或手动恢复。清理失败在 boot 已写入时不会回滚 boot，而是保留 Remix boot 和新旧文件备份，可修正后重跑 `finalize`。`finalize` 需要已安装的 `/system/vendor/rockbox-zx300/remix-boot.sh`；旧的已安装基线缺少该文件时先更新载荷再清理。

## 5. 中断、回退和后续升级

- 失败或断线时保留电脑与播放器的全部事务、暂存和备份。恢复连接后只读核对写入阶段。`resume-install` 仅适用于它能验证的原事务，不能通过删除目录或重复 `install` 继续。
- 仅对本流程生成的匹配事务，先执行 `python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL rollback --backup-dir ../remix-backups/my-zx300` 检查回退条件。确认备份一致、播放器空闲且获得回退授权后，才可在同一命令末尾加 `--apply`。回退恢复安装 Remix 前的 Wampy 和 Sony 配置。进一步卸载 Wampy 要另按上游流程使用对应卸载材料。
- 安装已完成且存储正常挂载时，可按当前启动器支持情况用内置存储根目录的 `ZX300_REMIX_DISABLE` 标记临时禁用 Remix。更新过程中不要操作。
- 下次升级重新获取远程 `main`。保留原安装的代码、产物和回执供核验。当前提交若没有兼容该来源的升级实现，请报告缺口，勿以首装覆盖、历史 Release 或实验原型替代。
