# v0.4.2 离线安装验证（2026-12-08）

> **历史记录**：以下验证记录中的 C PCM/cloud-player 已在 2026-12-27 移除；当前播放路径为 PlayerService bridge。

58 项安装器测试通过，新增缺失/损坏依赖禁止联网回退、路径拒绝和旧事务包字节保留测试。实际 Windows ZIP 解压后，使用空下载缓存、禁止 HTTP/socket/外部命令完成 stock、Walkman One 和 Mac 后端的准备流程；完整包逐文件校验通过（912 个文件）。Wampy Windows 安装器源码确认所需 UPG 和 SCSI 工具内嵌，不需运行时下载。

运行库 206 个二进制包对应的 158 份 Debian 源码包已按 `.dsc` SHA256 获取校验；Wampy v1.14.1 及递归子模块源码随发布提供。平台构建、实际内置 Python 测试和最终附件哈希见 Release 的 VALIDATION.json。本次不接触设备，不宣称重新验证刷机或解决播放器重启。

---

# v0.4.1 安装流程修订验证（2026-12-08）

Wampy v1.14.1 官方支持表确认 ZX300 支持 stock；本仓库原有 bootstrap.lock.json 已分别锁定 stock 的 nw-zx300.tar.gz 与 Walkman One 的 walkmanOne.tar.gz。此次不放宽机型、厂商接口、Wampy 或 CFW 保护检查。

安装器 51 项回归通过。Windows 原厂操作改为包内 Python/ADB 的分阶段流程；Walkman One 专用自动引导入口保留。Mac 仅修正前提提示。新安装器复用原 v0.4.0 core，运行程序和核心哈希不变；本次没有在设备上安装或重启。包构建、stock prepare 和平台自检详情见 Release 的 VALIDATION.json。

下列 v0.4.0 是先前运行组件的验证记录，不应表述为本次重新执行的硬件测试。

---

# v0.4.0 发布验证（2026-12-08）

- 安装器：51 项本地单元测试通过，覆盖包拒绝、备份、事务回退和独立运行环境。
- 下载/账号/缓存：8 项回归通过，含真实本地 TLS 中断响应、Range 续传及错误区间拒绝。
- C 原生回归：API、离线缓存、预取、Sony/PAN PCM、环形缓冲和重采样通过 ASan/UBSan 检查；SBC 编码头与大小检查通过。
- 网易云 QML：87 passed / 0 failed（包含 setup/cleanup），覆盖歌词、连拼、封面缓存、输出选单和触控；Linux Qt 离屏结果不等同于硬件帧率。
- 本次重新构建 launcher、cloud-player、cloud-music 和控制桥；AstraPod 应用二进制沿用上版锁定产物。
- Mac 通用包及 Windows 内置运行环境的构建、签名校验和跨平台 CI 结果以 Release 的 VALIDATION.json 为准；其中记录提交及产物来源，不包含设备隐私日志。

本次发布没有重刷开发设备，不重复中断其音频。开发阶段设备测试记录参见各功能文档。偶发 Sony UI 退出/重启尚未修复，内存压力相关性不足以证明 OOM；全链路首次刷机、4.4 mm 听音、长期稳定 60 FPS 均未在本次完成。详见 [发布说明](RELEASE_0.4.0.md)。

---

# 历史公开版本验证（2026-12-07）

| 检查 | 结果 |
| --- | --- |
| AstraPod consolidated patch | 在原始 c3b1be7 源码归档上应用成功；149 个新增/修改源码逐字节匹配开发工作树；Sony 外壳位图排除 |
| 安装器与恶意/损坏 ZIP | 15 项通过，含错误哈希、路径穿越、额外/重复条目、符号链接、错误格式、多设备拒绝、旧 ADB 返回码协议 |
| 安装事务故障注入 | 成功安装保留原文件备份；模拟一次 rename 失败后所有文件恢复；两种路径均恢复只读并释放锁 |
| Sony / 网易云 QML | Linux Qt 离屏测试 52 passed / 0 failed，含套件 setup/cleanup，不是 52 次实机操作 |
| 蓝牙扫描交接 | 生产 networkctl.sh 使用模拟无线服务验证；扫描成功/失败均恢复连接意图并保留保存的手机 |
| UI ZIP | 固定 6 个文本目标、每文件 SHA256、ZIP 条目及大小校验通过 |
| ZX300A 实机 | root、modelID、平台插件和三个运行服务 SHA256 匹配；默认 dry-run 通过，没有写入或停止播放 |
| 发布内容 | 跟踪文件路径、凭证模式和 patch SHA256 检查通过；出现的 MAC 形式字符串仅在测试模拟数据中 |

实机当时 PCM 仍被占用，本次没有为了发布而中断播放或安装相同 UI，也没有新执行整机刷机/重启/锁屏测试。事务测试运行在隔离的临时目录与模拟 BusyBox 上，不能替代真机断电测试。原始设备日志保留在私人开发目录，不上传账号、序列号和配对信息。

GitHub Actions 会再执行公开安装器测试、源码检查与 Python 语法检查。它不会连接播放器，也不会证明音频或视频达到 60 FPS。
