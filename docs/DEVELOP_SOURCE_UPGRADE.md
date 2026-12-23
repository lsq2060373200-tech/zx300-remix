# develop 的 1.3 源码增量验证

此开发入口只接受从同一台电脑核验通过的 portable 1.3.0 迁移，或在这条安装链上接续已验收的源码版本。原厂首装、缺失回执、旧事务未结束或降级的机器不能使用。正式安装仍按仓库根目录的安装指南执行。

默认通过 ADB 传送从指定提交构建的四个文件，另生成独立的启动验收脚本和完整文件摘要表。接续升级时可按下文选择同时更新两个蓝牙 PAN 客户端。保留 Sony 系统、Wampy、音乐、原 RX 及其确认记录。不使用 Sony EXE、UPG 或 recovery 刷写。升级需要正常重启一次。没有在真机上做物理断电试验。

## 构建与准入

使用干净且已同步的 develop 工作区。按 [构建说明](BUILD.md) 从同一提交构建带 Rust 的 launcher、cloud-player、cloud-music 和 sony-cloud-body.js。检查 ARM hard-float、动态库、glibc 上限、Rust 符号和 ABI 探针。不要混用其他版本的二进制。在本机构建目录保留 build.json，包含 source_commit 的 40 位 Git 提交号，以及以四个文件名为键、含 bytes 和 sha256 的构建结果。它用来发现构建后字节变化，不能独立证明代码来源。不得接受第三方自报的清单。

电脑需要上次安装的本地记录和 ADB。只连一台播放器，关闭 USB 共享，退出应用，停止播放并保持供电。在仓库外为这次事务选择不存在的私有目录。下列示例只适用于明确选择跳过完整系统区域备份的设备所有者。六个被替换文件仍在电脑和设备两侧备份。未选择跳过时停止，此开发入口不执行整区备份。

```text
python -B installer/source_upgrade.py prepare --adb <adb> --work <private-dir> --build <build-dir> --commit <commit> --skip-system-backup
python -B installer/source_upgrade.py apply --adb <adb> --work <private-dir>
python -B installer/source_upgrade.py restart --adb <adb> --work <private-dir>
python -B installer/source_upgrade.py verify --adb <adb> --work <private-dir>
```

每步只在前一步确认完成后继续。prepare 只读检查设备并在电脑创建备份。apply 取得更新锁，复核供电、接口、回执、空间、空闲和摘要，在写入前核对空闲启动器的路径、摘要和进程启动时间，正常退出启动器并暂时移开 enabled 标记。文件事务在 /system 同一文件系统内备份和原子替换，回读验证并恢复只读及启动标记。restart 检查标记和当前开机 ID 后只发送一次正常重启。等 Sony 回到首页、ADB 和内置盘就绪，再执行 verify。需要独立的 ZXS-R1 回执、原 RX、全量文件、服务和新开机 ID 一致。另看 `/proc/swaps` 确认没有启用 swap。

## 接续已验收的源码版本

为下一笔事务指定一个不存在的同级目录。上次的完整目录和更早的同级记录必须留在原位。先核对 `apply-verified.json`、`result`、旧原件和设备状态。使用最新已验收的目录作为 `--after-verified`，不能与 `--after-rollback` 并用。

```text
python -B installer/source_upgrade.py prepare --adb <adb> --work <new-private-dir> --build <build-dir> --commit <commit> --after-verified <last-verified-dir> --skip-system-backup
```

此处仍以用户明确选择跳过整区备份为例。准备成功后，对新目录依次执行上面的 apply、restart、verify。接续时只接受启用 Rust-Lite 的构建。本地重新核对每一笔源码计划、原件、新件、重启请求和回执，核对每一步的历史摘要及最初的 RX 记录。设备端持锁复查旧事务与备份，以各文件最近一次验收的内容作为回退基准。最多允许 16 笔已验收的源码前序记录。出现额外目录、未验收的升级或新的回退时停止，保留现场。

### 同时更新蓝牙 PAN 客户端

只在 `prepare --after-verified` 时可显式加上 `--with-pan`。原 1.3 清单必须含有可执行的 `network/client` 和 `network/client-audio`。从同一提交构建两个 ARM hard-float 程序，分别以 `client` 和 `client-audio` 放在构建目录顶层，在 `build.json` 中补上同名的 `bytes` 与 `sha256`。未指定此选项时，即使目录里有客户端也不会替换它们。

先正常断开热点，停止蓝牙搜索并退出应用。安装器会在准备阶段和持锁写入前检查 PAN 服务锁与两个客户端进程。若仍在运行，请等待服务正常退出，保留锁和所有配对记录。准备命令如下，仍以明确跳过整区备份为例。

```text
python -B installer/source_upgrade.py prepare --adb <adb> --work <new-private-dir> --build <build-dir> --commit <commit> --after-verified <last-verified-dir> --with-pan --skip-system-backup
```

八个文件均须通过电脑和设备两侧的备份校验。后续 `apply`、`restart`、`verify` 以及回退沿用同一个事务目录，命令不再加 `--with-pan`。后续如只更新应用，保留上次验收的两个客户端。

## 中断与回退

断线时保留所有记录，先检查设备状态和事务阶段。不要再提交、重复重启或重跑首装。电脑以 plan.json 记录增量和来源，设备对应的旧件在 `/system/vendor/rockbox-zx300/source-<id>/backup`，私有记录在 `/data/zx300-remix-source-<id>`。中断后保留 enabled.saved 时避免启动混合版本。电脑 originals 和设备 backup 的编号以每笔事务自己的计划为准，旧记录不改名。

| 编号 | 默认六件 | 同时更新 PAN 的八件 |
|---|---|---|
| 0–3 | cloud-music、cloud-player、界面脚本、启动器 | 同左 |
| 4–5 | 原验收脚本和校验表 | client、client-audio |
| 6–7 | 无 | 原验收脚本和校验表 |

如果在暂存完成后、首次写入前停止，先确认没有仍在运行的引擎。同一次开机可使用 resume-staged，参数为原 --adb 和 --work。它只读取原计划和暂存，要求系统事务目录尚未创建、启动标记仍在、全部原文件及暂存文件哈希不变、历史链一致，且重建的引擎必须逐字节匹配原请求。任何条件不符都停止。该入口不能用于重复激活。

确认没有仍在运行的写入任务后，在相同源码提交、原事务目录和同一播放器上使用 rollback。只在原件及现状可核实时恢复，拒绝未知内容，保留历史证据。确认旧文件恢复后用 restart-old 和 verify-old 完成回退验收。三个子命令均使用相同的 --adb 和 --work。若只完成电脑备份或仍在预备阶段且没有写入，先核对现有记录，无需重启。

若首笔尝试已回退且需要重新部署，先核对原目录内 rollback-checked，旧件、设备回退记录、备份和只读挂载必须都匹配。在新的私有目录执行 prepare 时增加 --after-rollback <上次私有目录>。当前支持关联一笔完整回退，要求还原后的历史与原 1.3 完全一致，且新增记录只有这一笔。所有旧文件保留原位。
