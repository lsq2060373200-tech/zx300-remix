# ZX300 Remix · 当前配置 fork 的 AI 辅助更新规则

本仓库是 `lsq2060373200-tech/zx300-remix`，基于上游 `kai-wu-cortex/zx300-remix` 的 `main` 提交 `8166383`，用于分享当前一台 NW-ZX300A 的源码和功能。修改文档、提交代码、构建和打包本身不授权写入播放器。

## 适用范围

- 已验证/参考环境：NW-ZX300A、Walkman One 01.10（模型 ID `0x21000008`）、root ADB，且已经安装可用的当前 B 路线 ZX300 Remix 基线（Remix init、库存 `libqeglfs.so` + Remix probe、PlayerService bridge、VPT-free；WiFi 模块按当前配置文档）。当前参考配置不构建、不安装 wiliwili。
- 本 fork 的 AI 操作入口是 [Agent_Install_Gudie.md](Agent_Install_Gudie.md) 和 [当前配置安装资料](docs/CURRENT_INSTALL.md)：先完整阅读它们，再开始只读检查。它们描述的是当前 B 路线基线上的 overlay 更新，**不是原厂机/全新首装指南**；完整源码首装+finalize 仍须人工确认和真机验收。
- 没有匹配基线、原厂 Sony、其他机型/固件、状态不明的设备，或安装/更新事务未完成时：只做只读检查，停止并报告。禁止刷机、刷 Wampy/Walkman One、套用全新首装、清空旧事务，或使用其他设备的备份、Sony 私有库和历史安装包。
- 来源只使用本 fork 的远程 `main`。从新的干净克隆运行 `python3 -B scripts/check_install_source.py`，记录完整提交号；远程不可核实时报告阻塞，不能把旧副本宣称为最新。

## 写入安全

1. 先只读核对机型/模型 ID、root ADB、基线文件、事务状态和音频状态；任何不符都先停下。
2. 写入前备份所有将被替换的文件并记录 SHA-256，取得用户明确授权。账号、Cookie、配对密钥、个人音乐、设备备份和设备日志只留在本机，禁止复制到仓库或公开位置。
3. 只使用指南列出的 overlay 路径；不运行原厂首装脚本，不把 `scripts/check_install_source.py --core/--full` 的安装流程套到本更新路径上，不清理 `/data/zx300-remix-first` 或 `/contents` 旧记录。
4. bridge 库、r20-worker 等组件只能链接目标设备自己的 Sony 库；缺少匹配库、头文件或工具链时报告，不能用其他设备/未知来源的文件补齐。
5. 写入前停止播放并确认没有未完成事务；写入后核对文件哈希，再按指南正常重启。重启和书面验收结果只有在用户授权后才执行或宣称。
6. 若失败或操作中断，保留原文件、事务、备份和日志；按备份恢复，不要反复重刷、删除事务或掩盖失败。最后报告提交号、各文件 SHA-256、备份路径、验证结果和未验证项目。
