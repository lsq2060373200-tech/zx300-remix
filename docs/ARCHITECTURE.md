# 当前模块图与状态

当前参考配置使用 **Remix 自有 init、库存 qeglfs + Remix probe、PlayerService bridge、VPT-free**。WiFi 使用单独的 Cinder NW-A50 模块；wiliwili 不在当前参考构建中。

```mermaid
flowchart TD
  Boot[Remix init / init.remix.rc] --> Launcher[项目 launcher]
  Launcher --> Sony[Sony 原生界面 + Remix QML]
  Sony --> Cloud[网易云前端]
  Cloud --> API[cloud-music 协议/登录/缓存]
  Cloud --> Helper[cloud-player bridge 协议 helper]
  Helper --> Bridge[libzx300_player_bridge.so in HgrmMediaPlayerApp]
  Bridge --> PS[库存 PlayerService / SoundService / EffectCtrlDmp]
  API --> WiFi[WiFi / wifictl.sh]
  WiFi --> WifiNet[用户 WiFi 或热点]
  API -. 回退 .-> PCM[旧 cloud-player.pcm / R25.7 worker]
  Launcher --> Astra[AstraPod hosted port]
```

## 启动与显示

- 启动链：`/init.rc` → `init.remix.rc` → `/system/vendor/rockbox-zx300/remix-boot.sh`；最终运行时没有 Wampy。源码首装阶段仍只用 Wampy 开启 root ADB，`first_install.py finalize` 之后切到 Remix init。
- `libqeglfs.so` 使用库存库；Remix `libremix_qml_probe.so` 与 `libzx300_player_bridge.so` 由 `hgrm-bridge-launch.sh` 预载到 Sony `HgrmMediaPlayerApp`。
- 探针在预载完成后清除子进程的 `LD_PRELOAD`，避免 Walkman 应用的 `/xbin/killall` 子进程加载 Qt 预载失败。开机动画由 `HagoromoApp` 在 `OpenInputContextPlugin` 阶段自然停止，启动脚本不提前 stop。

## 播放与音效

- 网易云 UI 通过 `cloud-music` 和 `cloud-player` 协议 helper 工作；`libzx300_player_bridge.so` 在原 Sony Home 进程内接管库存 PlayerService，复用库存 SoundService 的音轨和音效链。
- 音效页的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl 读写库存 `EffectCtrlDmp`；当前参考配置为 VPT-free。
- `R25.7` 本地 DSEE worker 与旧 `cloud-player.pcm` 只在 bridge 不可用时作为回退。它们可以链接目标设备自己的 Sony 库，但不属于当前主路径。

## 网络与账户

- WiFi 界面通过 `/system/vendor/rockbox-zx300/network/wifictl.sh` 和 `/data/wifi-zx300/start-wifi.sh` 工作；WiFi 内核模块/用户态由用户自己的 Cinder NW-A50 组件提供，不在本仓库分发。`/data/wifi-zx300/wpa.conf` 保存用户自己的网络配置，不提交到仓库。
- 蓝牙 PAN 代码仍保留在源码中；当前参考配置使用 WiFi。
- 账号登录、验证和 Cookie 由使用者自己完成，仓库不提供共享账号。

## 已验证范围与限制

- 已验证的是 NW-ZX300A / Walkman One 01.10 上当前 B 路线参考机，以及已有匹配基线上的 overlay 更新。
- 源码首装 + `finalize` 的基础层已实现，但完整首装到 bridge/WiFi 的单事务链尚未通过硬件闭环验证。
- WiFi 模块/用户态来自 Cinder NW-A50 组件；当前核心首装包不自动安装它们。详见 [当前配置安装资料](CURRENT_INSTALL.md)。
- 没有全局稳定 60 FPS 或所有耳机/蓝牙/功率组合的结论；具体限制见 [PLAYBACK_RUNTIME](PLAYBACK_RUNTIME.md) 和项目各功能文档。
