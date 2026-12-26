# 构建和第三方依赖

新安装请先按 [AI 更新指南](../Agent_Install_Gudie.md) 和 [当前配置安装资料](CURRENT_INSTALL.md) 核对远程 `main` 的完整提交与当前 B 路线配置；从原厂/Wampy 基础重装时再阅读[源码首装流程](FIRST_INSTALL.md)。使用新的构建目录，仅使用同一提交的工具、补丁和本轮产物。上游依赖继续遵守仓库内的锁文件。

当前参考配置的 `libzx300_player_bridge.so` 和 `hgrm-bridge-launch.sh` 以及 Cinder WiFi 模块不在 `scripts/build_first_install_native.sh` 的核心首装载荷中；bridge 协议 helper 已由该脚本构建并纳入 core。bridge 构建见 [PlayerService bridge](../tools/native-cloud/WALKMAN_PLAYER_NOTES.md)，WiFi 所需文件和部署见 [当前配置安装资料](CURRENT_INSTALL.md)。

## 可独立复现的部分

> AstraPod 不在当前 B 路线参考配置中；下列获取/构建步骤保留为上游旧构建参考。

Python 3.10+、Git：

```sh
python3 scripts/fetch_sources.py astrapod
python3 -m unittest discover -s installer/tests -v
```

fetch 脚本只写 sources，拒绝覆盖已有目录，按 upstream.lock.json 中的提交下载；应用前检查 patch SHA256。

AstraPod 的基线是 c3b1be7，补丁包含之后引入的歌词、界面和 ZX300 适配，不依赖私人 Git 分支。发布检查实际应用到原始归档后比对了新增文件。未包含模拟器的 Sony 外壳图片；运行模拟器时使用 `--nobackground`。关于页 about_art.h 是上游程序生成的 AstraPod 标识，不是 Apple 固件素材，来源见 resources/astrapod/about-art-provenance.txt。

## ARM 工程布局

历史工具使用 Linux（已在 Docker/Colima 环境编译），并约定：

| 路径 | 内容 |
| --- | --- |
| `/opt/zx300-toolchain` | arm-linux-gnueabihf 编译器包装、glibc 2.23 兼容头/库、ALSA 1.0.19 静态库 |
| `tools/display/egl-headers` | 显示包装构建使用的 EGL/KHR 头文件 |
| `build/pan-r22` | cJSON、mbedTLS、curl 及交叉构建产物 |
| `sources/astrapod` | 已应用 consolidated patch 的源码 |

`tools/prepare_arm.sh` 需要提前准备对应 libc deb、ALSA 源码和 ARM kernel UAPI 头。`tools/build_astrapod.sh` / `build_astrapod_simulator.sh` 分别生成实机/模拟器版本。主题、完整 PBF 字库和 codec 资源要跟对应上游版本一起构建，不要用裁剪测试字库作为完整音乐库字库。

HTTPS 精确版本与下载哈希见 `tools/pan/dependencies.json`。按顺序准备依赖，执行 build_pan_https.sh、build_cloud_music.sh；native cloud 服务见 build_native_cloud.sh。`tools/build_native_cloud.sh` 不再构建 C 播放器；bridge 协议 helper 用 `tools/player-bridge/bridge_player.cpp` 单独构建，见 [PlayerService bridge](../tools/native-cloud/WALKMAN_PLAYER_NOTES.md)。

不要把宿主架构库或 Sony 驱动复制进去。

最新显示包装程序必须指向 `libzx300_display_r7.so`，不能用旧的 r3/r5 库名搭配新 controller。build-display.sh 已明确这个编译宏。

## 默认启用 Rust-Lite

`tools/build_native_cloud.sh` 和 `scripts/build_first_install_native.sh` 默认启用 [Rust 内存压力检测、缓存调度和 BPM 计算](../tools/native-cloud/rust-lite/README.md)。设置 `ZX300_RUST_LITE=0` 可显式构建 C 对照版。两套配置请分别使用空输出目录。启用时需要 Rust 的 `armv7-unknown-linux-gnueabihf` 目标及 GNU readelf。任一检查失败都要停止构建。当前参考机 launcher 使用 C 对照版（`ZX300_RUST_LITE=0`）。

Rust 策略在内存紧张时暂停后台复制，优先保留当前播放。所有音质在当前歌曲完成校验后即可预取下一首，临近结尾且缓冲充足时也可提前启动。根据可用内存和写回压力调节，详见[音质与预取规则](cloud-source-quality.md)。

该设备的 Sony 2.02 内核曾在释放 zram 页时出现 `zram_slot_free_notify`、`scheduling while atomic` 并导致内核崩溃。仓库已不再包含 zram 初始化或交换启用代码；不要在设备上启用 zram/swap。Rust 的内存调度和 BPM 运算可独立运行。

## 厂商依赖与首次安装

Sony 的 libMali_linux.so、音频服务、平台插件和设备接口从用户自己的兼容设备获取/调用，不由本仓库分发。原生服务地址和结构版本有严格限制，修改型号检查不能获得其他固件兼容性。

源码首装流程见 [FIRST_INSTALL.md](FIRST_INSTALL.md)。源码构建核心包使用 `scripts/build_first_install_native.sh` 与 `scripts/package_first_install.py`；首装脚本会构建无回退 bridge helper，构建前需要设置 `SONY_SYSROOT` 和 `SONY_LIBS` 指向目标 C++ 运行时库。安装器从 `runtime.lock.json` 固定的 Ubuntu 包组装库，与现有开发机运行库逐字节一致。锁定 Wampy v1.14.1，不能直接改成 latest。

历史发布流程涉及应用对应源码快照、cJSON/curl/mbedTLS 与 ALSA 源码。旧 C PCM 播放器及其 native ALSA 静态重链接对象已移除；`scripts/package_corresponding_source.py` 只打包必要源码/构建输入，不包括提取的 Apple 字体、Sony 驱动或账号数据。Ubuntu 库由 prepare 直接从 Canonical 获取，core 不再分发这些库。

仍需 Linux ARM 交叉工具链；这些构建脚本不是免配置的整机固件生成器。源码包内 README 说明重建路径；旧 C PCM 的静态 ALSA 重链接已不再提供。干净原厂设备的首次安装还没有硬件闭环验证，不能从脚本测试推断所有机型可用。

## 从当前提交构建首装核心包

`scripts/package_first_install.py` 写入的 `version` 可能仍为 `0.4.0`。本次源码修订由 `source_commit` 标识。上游 `v0.4.0` Release 的 core 附件已失效；需要现成 core 时使用 [核心包补档](CORE_PACKAGE_0.4.0.md)，不要从其他历史 Release 或旧 EXE 内置地址补取同名核心包。

先用 `scripts/build_first_install_native.sh` 重建 native，再运行 `scripts/package_first_install.py`；`--native` 指向本次 native 目录，`--build-workspace` 指向含锁定依赖和既有 AstraPod 构建产物的工作区。

本地源码安装记录 `source_commit` 和构建产物的 SHA-256。无需编辑仓库里的分发元数据或历史包摘要。

## 历史离线安装包（Windows v0.5.7，Mac / CLI v0.5.7）

> 以下仅供复核旧版发布流程。历史离线构建器会使用旧版 Remix 输入，不用于当前源码安装。

`python3 scripts/package_windows.py`、`python3 scripts/package_macos.py` 和 `python3 scripts/package_installer_tools.py` 在发布构建时调用 `scripts/offline_payload.py`，从锁定来源组装完整包；默认缓存为 `build/first-install/assembly-cache`。只有构建机需要联网。缓存中的每个输入仍校验 SHA256，预组装包必须匹配当前核心、全部文件和运行库锁。发布安装器设置 `offline-required` 标记，准备过程禁止网络回退。

解压实际安装包后运行 `python -B installer/offline_self_test.py`（Windows 用内置 `runtime/python/python.exe -I -B`）。测试阻断 HTTP、socket 和子进程，使用临时空缓存验证 stock、W1 与支持时的 Mac 准备流程，不连接 USB。CI 同时保留 Windows 中文路径、缺文件/篡改拒绝、Mac 通用构建与签名检查。

Windows 图形界面源码为 `installer/windows/ZX300Installer.cs`。Windows 构建使用系统 .NET Framework 4 编译器，7-Zip 仅用于构建时解开固定 WBRt 包；发布 ZIP 已包含提取并逐个校验的组件，用户无需安装 7-Zip。其他主机可用 Mono，或已安装 Mono 的 `ZX300_BUILD_CONTAINER` Docker 容器交叉编译。实际 Windows CI 会重新编译并运行 GUI 自检、导出截图，再测试完整离线包。备份组件对应源码用 `python scripts/package_backup_sources.py` 打包。

运行库对应源码锁见 `installer/first_install/runtime-sources.lock.json`，按 `.dsc` 的 SHA256 校验源包组件。发布时同时附带完整运行库源包、Wampy 及其递归子模块源码、应用源码和重链接材料；源包不需要用户下载安装。
