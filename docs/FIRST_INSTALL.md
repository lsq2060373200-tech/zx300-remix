# ZX300 Remix 源码首装

> **本 fork 的当前更新流程见 [AI 更新指南](../Agent_Install_Gudie.md)。** 本页保留作上游基础首装参考，不是本 fork 已验证的 overlay 更新路径。参考环境是 NW-ZX300A / Walkman One 01.10（模型 ID `0x21000008`）且已有可用 Remix 基线；原厂机、全新首装、其他固件或状态不明的设备请先停下由人工确认，不要套用本页覆盖现有 Remix 或清空旧事务。

安装入口为 [kai-wu-cortex/zx300-remix 的 main](https://github.com/kai-wu-cortex/zx300-remix/tree/main)。它已包含 1.3 的全部改动。今后的源码也以远程 `main` 为准。请先阅读[AI 调用规则](../AGENTS.md)和[源码核对步骤](../Agent_Install_Gudie.md)，不要下载旧 Remix Release。

## 先判断是否适用

本页用于 Sony 原厂系统经匹配的 Wampy 引导后**首次部署** Remix。默认保留 Sony，原厂无需刷 Walkman One。已装 Wampy 时须先核对版本和文件哈希。已装 Remix、已回退、存在旧事务或固件来源不明时，先核对原记录和兼容路径，勿执行下方首装命令。若仍显示 WALKMAN 更新条，保持接线和供电，按[只读检查](UPDATE_STALLED.md)处理。

在接触设备前核对机型、Sony 基础固件和引导支持范围。`installer/first_install/layout.py` 中模型标识只是预检的一部分。仍须逐项匹配 Sony 和蓝牙接口、Wampy 文件及启动配置。64 GB NW-ZX300 尚缺真机闭环验证。不能按容量猜测型号，也不能将另一台设备的原件作为输入。

## 1. 在电脑上构建并核对

从干净的 `main` 工作区根目录运行。准备 Python 3.10+、Git、ADB 和[构建说明](BUILD.md)所需的 Linux ARM 交叉工具链。先执行 `python3 -B scripts/check_install_source.py` 并记录完整提交号。先完成本轮的 AstraPod、wiliwili、原生程序、普通 PAN 和 PAN + A2DP 客户端构建。单独生成界面 ZIP 无法完成安装。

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

`verify` 检查安装标记、服务和 Sony 显示库。另行确认 Sony 两页首页、网易云、wiliwili、耳机输出、热点重连、锁屏唤醒和退出返回。将完整提交号、文件摘要、安装和验收结果及备份位置保存在本机。

## 4. 中断、回退和后续升级

- 失败或断线时保留电脑与播放器的全部事务、暂存和备份。恢复连接后只读核对写入阶段。`resume-install` 仅适用于它能验证的原事务，不能通过删除目录或重复 `install` 继续。
- 仅对本流程生成的匹配事务，先执行 `python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL rollback --backup-dir ../remix-backups/my-zx300` 检查回退条件。确认备份一致、播放器空闲且获得回退授权后，才可在同一命令末尾加 `--apply`。回退恢复安装 Remix 前的 Wampy 和 Sony 配置。进一步卸载 Wampy 要另按上游流程使用对应卸载材料。
- 安装已完成且存储正常挂载时，可按当前启动器支持情况用内置存储根目录的 `ZX300_REMIX_DISABLE` 标记临时禁用 Remix。更新过程中不要操作。
- 下次升级重新获取远程 `main`。保留原安装的代码、产物和回执供核验。当前提交若没有兼容该来源的升级实现，请报告缺口，勿以首装覆盖、历史 Release 或实验原型替代。
