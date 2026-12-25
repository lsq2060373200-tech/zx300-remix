# 可选路线：已有 Walkman One → ZX300 Remix

如需将下面几个安装步骤合并到一次运行，参见 [Windows 统一安装入口（实验版）](ONE_CLICK.md)。它内置 Python/ADB，自动安装配套 Wampy 并初始化 USB ADB；仍需原厂备份，完整刷写链路尚待干净实机验证。已有 Wampy/ADB 的设备可使用 [macOS 图形化安装器](MACOS.md)完成后续安装与回退。

**原厂用户请走[默认安装流程](FIRST_INSTALL.md)，无需安装 Walkman One；从原厂 2.02 下载 Wampy、以及可选 Walkman One 的下载和顺序见 [从原厂 2.02 开始安装](INSTALL_FROM_2.02.md)。** 本页只给已经使用 Walkman One 的用户保留兼容路线：备份 → 匹配的 Wampy v1.14.1 → 开启 ADB 并重启 → Remix。

本可选路线使用 Walkman One 作为已有基础固件；当前 Remix 仍依赖 Wampy 的启动文件和特定 Qt 平台插件。因此不能把“已装 Walkman One”当成已满足 root ADB 和启动环境，也不能跳过 Wampy 直接执行写入。

## 1. 确认已有 Walkman One 并保留备份

保留安装 Walkman One 前按 [Wampy 官方备份说明](https://github.com/unknown321/wampy/blob/v1.14.1/BACKUP.md)制作的原厂分区备份和媒体副本，确认现有固件确实是适配 ZX300 的 Walkman One，并可正常启动。匹配的 StockRevert 及固件说明见 [MrWalkman ZX300 页面](https://www.mrwalkman.com/p/walkman-one-zx300series.html)。不要把当前 Walkman One 分区备份称作改动前的原厂备份。

完成后先确认 Sony 界面可正常启动和播放。如果此前是其他自定义固件，先按该固件作者规定的恢复顺序处理，不要直接混刷。

## 2. 准备配套引导及 Remix 包

从 [v0.4.2 Release](https://github.com/kai-wu-cortex/zx300-remix/releases/tag/v0.4.2)下载完整离线 tools ZIP 和 SHA256SUMS，校验并解压工具包。在工具包目录运行：

```sh
python3 installer/first_install.py prepare --base walkman-one --out prepared
```

`--base walkman-one` 选择已安装的基础固件类型，**不会自动安装 Walkman One**。命令会准备固定版本 Wampy 安装/卸载工具、所需运行库和 `prepared/zx300-remix-full.zip`。

按 [Wampy 上游安装说明](https://github.com/unknown321/wampy/blob/master/INSTALL.md)，安装 prepared 中 **v1.14.1 的 Walkman One 配套包**，不要用 stock 包或自行改用最新版。进入 Wampy 的 `Settings → Misc → Debug → Start ADB daemon (next boot)`，开启后正常重启，USB 连接且关闭大容量存储。

Wampy 提供的 Walkman One 配套 UPG 不是 MrWalkman 基础固件本身，两者不能互相替代。

## 3. 检查、备份、安装

电脑需要 Python 3.10+ 和 Android platform-tools。用 `adb devices` 确认播放器序列号，停止播放器音频：

```sh
python3 installer/first_install.py --serial YOUR_ADB_SERIAL doctor
python3 installer/first_install.py --serial YOUR_ADB_SERIAL install prepared/zx300-remix-full.zip --backup-dir backups/my-zx300
# 上一步只是检查，通过后再正式安装：
python3 installer/first_install.py --serial YOUR_ADB_SERIAL install prepared/zx300-remix-full.zip --backup-dir backups/my-zx300 --apply
```

脚本核对物理机型、厂商接口哈希、Wampy、空间和音频状态；保存电脑与机上双份入口备份，安装组件后恢复 system 只读。正常重启后使用 Sony 首页的网易云、wiliwili 等入口。

**装了 Walkman One 也不等于所有版本都兼容。** 不匹配时停止，不修改型号或哈希检查来强行放行。本路线尚未在干净原厂机器上完整走通上述全链路，不能宣称已验证任意 Walkman One 变体。

## 回退

```sh
python3 installer/first_install.py --serial YOUR_ADB_SERIAL rollback --backup-dir backups/my-zx300
python3 installer/first_install.py --serial YOUR_ADB_SERIAL rollback --backup-dir backups/my-zx300 --apply
```

这一步退回安装 Remix 前的 **Walkman One + Wampy** 环境。要进一步回到纯原厂，先用匹配的 Wampy uninstaller，再按 MrWalkman 说明使用配套 StockRevert。完整禁用、故障恢复和备份边界见 [首次安装说明](FIRST_INSTALL.md)。
