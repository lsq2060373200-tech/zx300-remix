# 从原厂 Sony 2.02 开始：Wampy / Walkman One / ZX300 Remix

> **适用起点**：NW-ZX300A（16 GB，原厂型号 ID `0x23000004`），系统信息显示 Sony 原厂 **2.02**，且没有安装 Walkman One、Wampy 或 Remix。  
> 本 fork 的原厂首装链尚未完成整机端到端真机验收；当前已验证的是已有 B 路线基线上的 overlay 更新。操作前先读 [源码首装](FIRST_INSTALL.md) 和 [AI 更新指南](../Agent_Install_Gudie.md)。

## 1. 先确认是“原厂 2.02”

在播放器 `设置 → 系统信息` 确认：

- 机型为 **NW-ZX300A**，容量 16 GB；
- 系统软件为 Sony **2.02**；
- 没有 Walkman One、CFW、Wampy 或 Remix 的启动画面。

标准 NW-ZX300（含 64 GB 版本）、其他机型和已改机设备不在本页范围。若当前是 Walkman One 或其他 CFW，先按该固件配套的 **StockRevert** 回到原厂，再重新核对；不要直接混刷。若不是 2.02，先用 Sony 官方更新器升到 2.02，不要使用 Remix 的 `NW_WM_FW.UPG` 当作 Sony 原厂固件。

官方 2.02 下载页：

- [Sony 中国支持页](https://service.sony.com.cn/download/firm/00002817.html)
- [Sony 国际支持页](https://www.sony.com/electronics/support/downloads/00016328)
- 直接下载： [Windows 2.02](https://walkman.update.sony.net/fw/pc/ZX300/NW-ZX300_V2_02.exe) · [macOS 2.02](https://walkman.update.sony.net/fw/pc/ZX300/NW-ZX300_V2_02.dmg)

更新前停止播放、保持供电和 USB 连接，先备份媒体。若已经是 2.02，跳过更新。

## 2. 选择基础固件路线

| 路线 | 适合谁 | 顺序 |
| --- | --- | --- |
| **A. 只装 Wampy（推荐）** | 想保留 Sony 原厂声音和界面，不需要 Walkman One | 原厂 2.02 → Wampy → ADB → Remix，`--base stock` |
| **B. Walkman One + Wampy** | 想使用 Walkman One 的声音签名/自定义设置 | 原厂 2.02 → Walkman One → Wampy（Walkman One 配套）→ ADB → Remix，`--base walkman-one` |

**两条路线都需要 Wampy 来开启 root ADB。Walkman One 不是 Wampy 的替代品，也不是 Remix 首装的必需前提。**

## 3. 下载 Wampy 或 Walkman One

### Wampy v1.14.1（路线 A 必选；路线 B 也要用）

本仓库的 `installer/first_install/bootstrap.lock.json` 固定使用 **Wampy v1.14.1**。在 Windows 上安装时，安装器会让你选择设备和基础固件：

- 路线 A：选择 **NW-ZX300**，`Walkman One = No`；
- 路线 B：先装好 Walkman One，再选择 **NW-ZX300 / Walkman One** 配套安装。

Windows 安装器（stock 和 Walkman One 通用，SHA-256 `2c7cdcf795e519fce4aa2d34b632ea408d51252394bd3b5a958800a63a348488`）：

- [下载 Wampy v1.14.1 Windows 安装器](https://github.com/unknown321/wampy/releases/download/v1.14.1/wampy.2026-01-09.af5b6ae.exe)
- [Wampy v1.14.1 发布页](https://github.com/unknown321/wampy/releases/tag/v1.14.1)

Linux 用户按 [Wampy INSTALL.md](https://github.com/unknown321/wampy/blob/v1.14.1/INSTALL.md) 使用对应的 `NW_WM_FW.UPG`；stock 对应 `nw-zx300.tar.gz`，Walkman One 对应 `walkmanOne.tar.gz`。macOS 没有 Wampy 原生安装器。

### Walkman One（仅路线 B；可选）

- 官方下载与安装说明：[MrWalkman — Walkman One for NW-ZX300 series](https://www.mrwalkman.com/p/walkman-one-zx300series.html)
- 下载 ZIP 后先读包内说明；它只从原厂 2.02 起步。若安装前设备已是其他自定义固件，按页面上的 StockRevert 说明先回原厂。
- 当前 fork 的参考环境是 **Walkman One 01.10**；其他 Walkman One 版本可能无法通过兼容性检查，不要绕过检查。
- Wampy 的 `walkmanOne.tar.gz` 只是 Wampy 的适配包，**不是** MrWalkman 的 Walkman One 固件本体。

## 4. 安装 Wampy 并打开 ADB

1. 先按 [Wampy 备份说明](https://github.com/unknown321/wampy/blob/v1.14.1/BACKUP.md)保存并验证原厂备份，电量至少 50%，停止播放。
2. 运行下载的 Wampy 安装器，选择上面路线对应的设备/固件选项，保持 USB 连接。设备会重启两次；中间不要断电、拔线或重复触发升级。
3. 等“创建数据库”完成。拨动 **HOLD** 打开 Wampy，再解除 HOLD。
4. 进入 Wampy 的 `Settings → Misc → Debug → Start ADB daemon (next boot)`，正常重启。
5. 重新连接 USB，退出/关闭大容量存储共享；在电脑上运行 `adb devices`，确认只有目标播放器。序列号不要在公开场合或仓库中发布。

路线 B 必须先安装好 Walkman One，再执行本节的 Walkman One 配套 Wampy 安装；不要把两个安装顺序颠倒。

## 5. 安装 Remix

Wampy/ADB 就绪后，按 [源码首装](FIRST_INSTALL.md) 执行，准备时选择对应基础：

```sh
# 路线 A：原厂 Sony 2.02
python3 -B installer/first_install.py prepare --base stock

# 路线 B：Walkman One
python3 -B installer/first_install.py prepare --base walkman-one
```

随后按首装文档完成 `doctor`、`install --apply`、重启后的 `verify` 和 `finalize`。需要 core 包时见 [0.4.0 核心包补档](CORE_PACKAGE_0.4.0.md)。`finalize` 之后，再按 [当前配置安装资料](CURRENT_INSTALL.md) 补齐当前 B 路线的 bridge、WiFi、启动脚本等 overlay 组件；只装 core 不等于完成本 fork 的当前配置。

## 6. 回退与边界

- **只回退 Remix 文件**：使用首次安装时生成的备份目录，按 [源码首装](FIRST_INSTALL.md) 的 rollback 前置检查执行；不要删除安装记录或重新刷 Wampy。
- **完全回原厂**：先执行匹配的 Wampy 卸载，再按 [MrWalkman 页面](https://www.mrwalkman.com/p/walkman-one-zx300series.html)使用 Walkman One 配套的 StockRevert。两种恢复不能互相替代。
- 当前 fork 的 stock / Walkman One 首装链、不同 Walkman One 版本、干净原厂机都已保留人工确认和真机验收边界；没有通过检查时停止，不要修改型号/哈希校验强行安装。
