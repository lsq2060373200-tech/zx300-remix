# ZX300 Remix 单向导安装研究

本页中的历史 Remix 包仅作离线测试样本。实际安装请遵循[源码安装指南](../Agent_Install_Gudie.md)。

这份原型验证从公开安装包中选取程序、按 Wampy 的应用包约定部署、核对最终文件这三步。当前只在开发电脑运行。**没有生成可刷写的 Windows 安装包。不得把测试归档放到播放器根目录。**

## 用户最终会看到什么

目标是一个 Windows 向导。用户只选一次安装，核对机型、备份、供电和内置盘。后续交接由程序负责，最终回到 Sony 首页就能看到 Remix 入口。设备仍可能自动重启多次。激活后要把这次安装的回执和实机文件对应起来，才能显示成功。

不要分发整机 Ghost 镜像。播放器的系统区域、设备标识、媒体库、个人设置、配对信息和恢复数据不适合作为另一台设备的通用输入。每台机器只在本地备份原件。公开应用包只能从已锁定的构建物产生。[WBRt 作者关于跨机备份的说明](https://github.com/unknown321/wbrt#faq)也指出同型号的不同设备仍有独立的出厂数据。

## Wampy 是怎样安装的

[Wampy 构建文件](https://github.com/unknown321/wampy/blob/v1.14.6/Makefile#L159-L176)调用作者的 [nw-installer](https://github.com/unknown321/nw-installer/tree/1020b970582bfbcf055778bc4c7cad05aabd3b1d)。Windows 版用 NSIS 实现向导。它把机型所需的更新文件和应用数据交给播放器，应用数据由设备端按照 [userdata 约定](https://github.com/unknown321/nw-installer/blob/1020b97/README.md#usage)解包并调用 run.sh。Wampy 的文档要求等候两次重启及曲库创建完成。没有要求用户先开启 ADB 才能安装 Wampy。

原本的 Windows 选择项与通用脚本不满足 Remix 的完整验收要求。

- [Windows 代码](https://github.com/unknown321/nw-installer/blob/1020b97/installer/windows/script.nsh)的默认型号是 A50。备份按钮仅打开说明，卷标也无法单独证明盘符归属。
- [设备端脚本](https://github.com/unknown321/nw-installer/blob/1020b97/installer/install.sh#L252-L268)把应用脚本的输出传给日志函数，没有单独检查应用脚本的退出码。它会清理应用包和工作目录。原厂安装还可能遇到同名旧文件。Remix 必须在修改前区分本次文件和旧事务，失败时保留证据。
- 当前原型只复用固定源码的应用解包和入口调用两行，在独立目录运行，保留失败状态并复查回执。它不执行上游固件流程、Windows 向导、清理函数、原版 Wampy 安装脚本或任何分区操作。

## 当前证据

基线为 Remix 1.3.0 提交 `8bafee34fac19231c9e223a307eefca76420bc7b`，沿用 1.3 的 NW-ZX300A 构建目标。不据此确认 64 GB NW-ZX300 兼容。离线构建目标不能替代读取实际设备型号。

| 输入 | 结果 |
| --- | --- |
| Sony 2.02 公开 system.img | 验证整个镜像 SHA-256，通过 7-Zip 只读选取 8 个程序和接口文件，逐一匹配 |
| Wampy v1.14.1 作者 Windows 包 | 存档仅用于基准核对。程序、显示库和服务定义符合 1.3 的指定值 |
| Wampy v1.14.6 作者 Windows 包 | 服务定义相同。程序与 libqeglfs.so 都变化，触发构建拒绝 |
| Remix 1.3 full.zip | 检查压缩包、清单、运行时依赖、899 个文件和独立的 898 项校验表 |
| 输出 | 899 个应用文件、原 Wampy 保留副本、派生的 Sony 启动配置和启用标志，共 902 项。另留两份原件，只有通过完整回读才发布目录 |

比较使用 [v1.14.1](https://github.com/unknown321/wampy/releases/tag/v1.14.1) 和 [v1.14.6](https://github.com/unknown321/wampy/releases/tag/v1.14.6) 固定发布文件。未执行这两个安装器。两代 Wampy 依赖的 nw-installer 提交不同，实查 `a032942` 与 `1020b97` 的 installer/install.sh 一致。本文只用后者锁定通用应用接口。前者关联的旧版 Wampy 程序只作为已知参考，不能据此建议用户降级。

1.3 包中的 sony-cloud-entry.sh 和 sony-handoff.sh 均检查同一个旧显示库哈希。直接替换新库会影响运行时。下一步需从源码适配这两个入口与实际显示接口，重新构建并测试，不能删掉哈希检查。旧资产匹配也不能证明原厂机能成功启动。

> **2026-12-23 本 fork 进展**：运行时入口已改为 Remix 自有 `libremix_qml_probe.so`，`first_install` 与 r15 更新路径的 qeglfs 基线已改为库存库。Wampy 仍用于首装阶段开启 root ADB；`first_install.py finalize` 可把 boot init 切到 Remix、移除 Wampy payload，并从 `*_vendor` 恢复 Sony 文件。下面关于 1.3 旧资产和 nw overlay 的描述保留为上游参考，不代表新的完全无 Wampy 首装流程已经真机验收。

## 离线复现

在仓库根目录使用 Python 3、Git for Windows Bash 和可读 Ext 文件系统的可信 7-Zip。所有输入均为本地路径。NW 是上述固定提交的 nw-installer 源码根目录，FULL 是已经验证的 1.3 完整应用包，WAMPY 是核对用作者原版 Windows 发布文件。SONY 为公开的 Sony 2.02 系统镜像。输出目录必须是新目录，不能指向播放器或音乐盘。

```powershell
python -B tools/nw_overlay.py check --nw-source "$NW" --wampy "$WAMPY" --bundle "$FULL"
python -B tools/nw_overlay.py build --nw-source "$NW" --wampy "$WAMPY" --bundle "$FULL" --output "$PACKAGE"
python -B tools/nw_overlay.py stage --nw-source "$NW" --wampy "$WAMPY" --bundle "$FULL" --package "$PACKAGE" --stock-image "$SONY" --reader "$SEVENZIP" --output "$WORK"
```

第一条命令在已知但不兼容时返回 2。任一命令失败即停止。build 的产物是无分区内容的普通 USTAR，附有六个脚本与清单文件。stage 的工作目录包含本机参考文件，不可打包发布。它只组合验证所需的 Wampy 程序与显示库，没有安装 Wampy 其余资源或注册运行服务。

测试环境变量 NW_SOURCE、NW_BUNDLE、NW_141、NW_146 分别指向安装器源码、应用包及两版 Wampy 原文件。执行 `python -B installer/tests/test_nw_overlay.py -v`。自动化测试会用临时系统文件和独立测试标识验证拒绝条件。真实原厂参考镜像的核验由上面的 stage 命令单独完成。

## 投入使用前的缺口

1. 保留真实机型、接口、唯一设备、恢复环境、空间、电量、备份及旧事务检查。不能只靠盘符，不得把离线报告当作实机回执。
2. 验证兼容的 Wampy 应用环境、启动与显示服务，再接入全新首装和可回退的更新事务。当前输出未处理实际启动、运行时私有状态、目标设备的权限及文件系统差异。
3. 在干净原厂样机验证两次重启、恢复失败、断开后重连、文件和服务核对、播放以及原机回退。ADB 免配置和一键升级目前都未通过实机验收。
4. 发行前核对 [nw-installer 许可](https://github.com/unknown321/nw-installer/blob/1020b97/LICENSE)、[Wampy 许可](https://github.com/unknown321/wampy/blob/v1.14.6/LICENSE) 和各自第三方组件的许可。保留署名、修改标识和对应源码。本原型不发布 Sony 镜像或第三方二进制。
