# ZX300 Remix v0.4.0

**安装流程勘误（2026-12-08）：原厂 ZX300 可直接安装 Wampy，无需 Walkman One。请优先使用 [v0.4.1 安装器与指南](RELEASE_0.4.1.md)。本页修正文案，v0.4.0 历史附件不覆盖。**

本次为正式 GitHub Release（非 Draft、非 Prerelease），提供可下载附件，不只是 Git tag。发布日期：2026-12-08。

## 本版更新

- 网易云新增 3.5 mm、4.4 mm、Sony 蓝牙和热点＋蓝牙耳机输出切换，保留歌曲、进度及暂停状态。
- 热点＋蓝牙耳机共存客户端纳入核心包；增加 PCM 预缓冲、音频分包节奏和断线重连处理。
- 下载中断自动重试、Range 续传和播放位置恢复；无效响应、校验失败仍明确报错。
- 专辑封面本地缓存、底部迷你播放器过渡、歌词当前句定位及移动/淡入动画；修正进入歌词页时位置重复调整。
- 中文连拼、键盘上方候选词、不透明键盘背景；底部功能改用图标。
- 更新 Windows 和 macOS 安装器、核心包下载校验值与安装文档，三个工具包均内附 Agent_Install_Gudie.md。

## 选择附件

| 附件 | 用途 |
| --- | --- |
| `zx300-remix-windows-x64-0.4.0.zip` | Windows，内置 Python/ADB；原厂用户按分阶段指南操作，CMD 仅限已有 Walkman One |
| `zx300-remix-macos-universal-0.4.0.zip` | macOS 13+ 图形安装器，Apple Silicon / Intel；内置 Python/ADB |
| `zx300-remix-tools-0.4.0.zip` | 已有 Python/ADB 环境的 CLI 工具和安装文档 |
| `zx300-remix-core-0.4.0.zip` | 核心应用；GUI/Windows 引导器自动下载，CLI 使用 prepare 组装依赖 |
| `zx300-remix-corresponding-source-0.4.0.tar.gz` | 对应源码、第三方许可及 ALSA 重链接对象 |
| `SHA256SUMS`、`VALIDATION.json` | 附件完整性与发布验证记录 |

首次安装先阅读 [安装路线](FIRST_INSTALL.md) 或根目录 [Agent 安装指南](../Agent_Install_Gudie.md)。默认路线是在原厂系统安装 Wampy v1.14.1 并开启 root ADB，不要求 Walkman One；旧 Windows CMD 仅支持已有 Walkman One 的可选自动引导，原厂用户使用分阶段 CLI。Mac 也仅要求对应 Wampy/ADB，其旧版界面中的 Walkman One 必需提示有误。Mac App 为 ad-hoc 签名，尚无 Developer ID 签名与 Apple 公证。

**已安装 Remix 的设备：本版首次安装器不会覆盖已有环境，没有通用的全组件原地升级入口。** 不要删除标记或用户数据来绕过检查；旧 v0.1 UI 更新工具不能安装本版完整运行组件。回退使用同一台设备的原安装备份与回执，保留个人媒体及账号数据；回退不会自动变成可重新首次安装的干净设备。

## 验证范围和已知问题

- 开发设备已验证网易云缓存/串流、热点＋FreeBuds 5 双耳播放与歌词交互，但不同手机、耳机及长时间待机仍有兼容性风险。
- **Sony 界面仍有偶发退出并由系统拉起重启的问题。** 持久日志记录到退出前内存压力，现有证据不足以证明 OOM、定位泄漏或认定动画是根因。本次未宣称修复该问题。
- 60 FPS 是目标，局部静音动画测试不能代表联网、蓝牙共存和视频播放下全程稳定 60 FPS。
- 4.4 mm 已接入路由和自动验证，未使用平衡耳机完成听音确认。
- 干净原厂/Walkman One 设备全链路首次安装与 Windows USB 驱动兼容性尚未完成硬件验证。安装器单元测试、包校验及运行环境测试不能替代刷机实测。
- 不提供 Sony 签名整机固件，不分发歌曲、视频、账号、配对密钥、设备日志、Apple 原版素材或 Sony 驱动。

核心包记录运行组件源码提交；安装器及 Release 指向随后写入 core SHA256 的分发提交，二者仅发布元数据不同。精确提交、校验及测试记录见附件 VALIDATION.json。
