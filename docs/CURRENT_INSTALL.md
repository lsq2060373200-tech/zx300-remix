# 当前 ZX300 Remix 配置安装资料

> 适用环境：**NW-ZX300A + Walkman One 01.10（模型 ID `0x21000008`）+ root ADB**。
>
> 设备仍是原厂 Sony 2.02、或准备从原厂开始？先走 [从原厂 2.02 开始安装](INSTALL_FROM_2.02.md)；本页是已有 Remix 基础层和当前配置 overlay 的安装资料。
> 本页描述 2026-12-24 的 B 路线参考配置；不是原厂一键首装包，也不适用于其他机型、其他固件或状态不明的设备。

## 当前参考配置

| 层次 | 当前配置 |
| --- | --- |
| 启动 | `/init.rc` import `init.remix.rc`，由 `remix-boot.sh` 启动 Remix；最终系统不运行 Wampy。Sony 蓝牙输出或蓝牙 PAN 占用时 launcher 不自动连接 WiFi；切到该输出会通过 `wifictl.sh wifi-off` 给 WMT 断电，切回有线后重新上电。 |
| 显示 / QML | 库存 `libqeglfs.so`（SHA-256 `3940ef43...`）+ Remix `libremix_qml_probe.so`（SHA-256 `77f124c5...`，含网易云播放/暂停状态补报）+ no-wili C-only launcher（SHA-256 `ec1c0264...`，含 SD 卡跨文件系统下载发布修复及蓝牙音频/蓝牙 PAN 时禁止自动连接 WiFi/WMT 断电修复）；`hgrm-bridge-launch.sh` 同时预载 bridge 和 probe。 |
| 播放 | 网易云的 `network/cloud-player` 是 bridge 协议 helper；`libzx300_player_bridge.so` 在 Sony `HgrmMediaPlayerApp` 内接管库存 PlayerService/SoundService；播放时 probe 向 Sony 补报 cloud 状态，禁用 AutoSleep。 |
| 音效 | 主路径使用库存 `EffectCtrlDmp`；VPT-free。旧 R25.7 本地 DSEE/PCM 回退不在当前参考配置中。 |
| 状态栏电量 | 保留原版电池图，在左侧用纯白文字显示 `NN%`；通过库存 `HgrmMediaPlayerApp` 的补丁安装，见 [库存状态栏电量补丁](STOCK_BATTERY.md)。 |
| 网络 | WiFi（Cinder NW-A50 模块；`/data/wifi-zx300`）及蓝牙 PAN 代码；当前参考机使用 WiFi；休眠后网关检查失败会自动复位 `/dev/wmtWifi` 并重连已保存网络。 |
| AstraPod / wiliwili | 均不在当前参考配置中；当前参考 QML/launcher 按 no-wili 构建，仅保留上游源码、补丁和旧构建资料。 |

关键不变量：

- `/init.remix.rc` 存在，`/init.wampy.rc` 不存在，`wampy`/`pstserver` 不运行。
- `/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg` 的 `command` 为
  `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`。
- `hgrm-bridge-launch.sh` 预载 `libzx300_player_bridge.so` 和
  `libremix_qml_probe.so`。probe 在预载加载完成后清除子进程的 `LD_PRELOAD`；
  否则 Walkman 应用的 `/xbin/killall` 子进程会因 Qt 预载依赖失败。
- `remix-boot.sh` **不再**提前执行 `ctl.stop bootanimation`。开机动画由
  `HagoromoApp` 在 `OpenInputContextPlugin` 阶段通过
  `libeaselcore::StopBootAnimation` 自行停止；参考机重启验证正常。

## 支持的起点

1. **已有当前 B 路线基线的设备**：按 [AI 更新指南](../Agent_Install_Gudie.md) 做 overlay 更新；这是当前参考机上已验证的路径。
2. **Walkman One / Wampy 基础设备**：先按 [源码首装](FIRST_INSTALL.md) 使用 Wampy 开启 root ADB、`first_install`、`verify`、`finalize`，得到 Remix init + 库存 qeglfs + probe 基础层（可使用的 core 包见 [核心包补档](CORE_PACKAGE_0.4.0.md)）；之后按本页和 [AI 更新指南](../Agent_Install_Gudie.md) 安装 bridge、当前脚本和 WiFi 组件。
3. 其他机型、其他固件、没有匹配基线或存在未完成事务的设备：停止，不要套用本页。

源码首装 + finalize 解决的是启动/probe 基础层；**当前源码核心包尚未自动包含 bridge 协议 helper、bridge 库、`hgrm-bridge-launch.sh`、WiFi 控制/启动脚本和 Cinder WiFi 模块**。当前参考机是分段验证后手动合并的；从原厂一路到 bridge/WiFi 的单事务首装尚未完成真机验收。

## 安装材料去向

| 目标路径 | 来源 / 构建 |
| --- | --- |
| `/system/vendor/rockbox-zx300/launcher` | `tools/build_native_cloud.sh`（当前参考 `ZX300_NO_WILIWILI=1`，no-wili） |
| `/system/vendor/rockbox-zx300/sony-cloud-body.js` | `tools/build_native_cloud.sh` 生成（当前参考 `ZX300_NO_WILIWILI=1`，no-wili） |
| `/system/vendor/rockbox-zx300/network/cloud-music` | `tools/build_cloud_music.sh` |
| `/system/vendor/rockbox-zx300/network/sony-db-scan` | `tools/build_native_cloud.sh` |
| `/system/vendor/rockbox-zx300/network/cloud-player` | `tools/player-bridge/bridge_player.cpp`，bridge 协议 helper |
| `/system/vendor/rockbox-zx300/libzx300_player_bridge.so` | `tools/player-bridge/zx300_player_bridge.cpp`，需要目标设备 Sony 库 |
| `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` | `tools/hgrm_bridge_launch_remix_probe.sh` |
| `/system/vendor/rockbox-zx300/libremix_qml_probe.so` | `resources/remix-qml-probe/libremix_qml_probe.so` |
| `/system/vendor/rockbox-zx300/remix-boot.sh` | `tools/remix_boot.sh`（含开机清理网易云封面/歌词/数字元数据/孤儿临时图缓存） |
| `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` | `tools/zx300_sony_cloud_entry.sh` |
| `/system/vendor/rockbox-zx300/sony-handoff.sh` | `tools/zx300_sony_handoff.sh` |
| `/system/vendor/rockbox-zx300/network/wifictl.sh` | `tools/pan/wifictl.sh` |
| `/data/wifi-zx300/start-wifi.sh` | `tools/pan/start-wifi.sh` |
| `/data/zx-dav2/zxdav` | `tools/webdav/build.sh` 生成的 ARM WebDAV 服务（0700） |
| `/data/zx-dav2/wifi-watch.sh` | `tools/webdav/wifi-watch.sh`（0700）；按 WebDAV 请求扫描 WiFi、连接选择网络、断开 |
| `/data/zx-dav2/zxwifi-save` | `tools/webdav/wifi-save.c` 构建的配置保存 helper（0700；运行时复制到 `/tmp/zx-dav2`） |
| `/data/zx-dav2/key` | 目标机生成，`/`+32 位小写十六进制+`/`（0644；不提交） |
| `/system/vendor/sony/bin/HgrmMediaPlayerApp` 及 `_vendor`、`.mod/_n` 副本 | [库存状态栏电量补丁](STOCK_BATTERY.md)；用目标设备的库存 app 生成，不随 core 分发 |

当前参考 overlay 使用 `ZX300_NO_WILIWILI=1`（no-wili）构建 launcher 与 QML，不包含 wiliwili 入口；仓库仍保留 wiliwili 上游源码、补丁和旧构建资料。

桥接库和协议 helper 的设备 Sony 库路径、链接参数见 [NetEase → Walkman PlayerService 集成说明](../tools/native-cloud/WALKMAN_PLAYER_NOTES.md)。仓库不包含 Sony 私有库；不能从其他设备或未知来源借用。

近期网易云功能（直接源、歌曲/专辑搜索、DSD 扫描、本地 DSD 标签、本地音乐在线歌词、播放页底部四图标布局、实时流媒体封面背景的 8×8 GPU 纹理取样；本地和实时流媒体由同一张封面纹理取色）已经包含在当前 `sony-cloud-body.js`、`cloud-music`、bridge 和配套代码中，随 overlay 更新一起安装；没有单独的安装器。本地音乐在线歌词需要同一次构建的 `sony-cloud-body.js`、`launcher` 和 `cloud-music`；播放模式切换（顺序/循环/随机）需要同一次构建的 `sony-cloud-body.js` 与 `launcher`；底部四图标布局、封面背景过渡（本地和实时流媒体用同一封面纹理的 ShaderEffect 渐变）、顶栏半透明磨砂悬浮栏与音量面板在 QML 中，进入自动连接、退出与息屏空闲自动断网逻辑在 `launcher` 和 `wifictl.sh` 中，按同一次构建成组更新。离开列表页会取消或丢弃未完成的列表加载；休眠后 WiFi 数据路径异常会自动复位 `/dev/wmtWifi` 并重连；播放时 probe 向 Sony 补报 cloud 状态并禁用 AutoSleep。本地下载与播放队列显示封面；列表分页改为上一页/可修改页码/下一页；歌曲/专辑搜索结果支持分页；搜索列表封面使用 56px 缩略图；每日推荐、我的歌单、收藏专辑及歌单详情每页 10 条，其余列表仍为 20 条；歌单封面使用独立封面缓存键；播放队列显示封面；列表分页键上移到播放栏上方；翻页后列表回到顶部；在线列表封面等待缩略图版本确认后再显示，且不会被媒体缩略图任务长期阻塞；在线播放页封面 240–360px；本地音乐播放封面使用 720px 上限；本地专辑列表与本地歌曲列表封面分别限制在 64px/96px；封面与底部背景的渐变加长并更柔和；搜索词为空时点击搜索会复位到未搜索状态；电池百分比每 10 秒读取电池 sysfs，并在界面重新显示时立即刷新；每次开机清理网易云封面、歌词、数字歌曲元数据和孤儿临时图缓存（保留收听统计、账号和下载音乐）。索尼主页第二页下方新增“文件共享”WebDAV 入口；页面内可扫描附近 WiFi 并输入密码连接，不打开网易云；默认关闭共享，离开页面会停止共享并断开 WiFi。主界面电量百分比是额外的 `HgrmMediaPlayerApp` 补丁，不在 core 或 B 路线 overlay 表内。

可选的有声读物功能（隐藏 Language Study、顶部图标排序、有声读物页内分类图标的 `COL` 配色、逐曲续播）见 [有声读物与逐曲续播](AUDIOBOOKS.md)。文件 WebDAV 的入口位置、源码构建、key/服务安装、WiFi 保持方式与安全限制见 [文件 WebDAV](WEBDAV.md)。它同样不在 core/overlay 表内，当前只在参考机验证；普通音乐不参与逐曲续播。

## WiFi 补充材料

当前参考机的 WiFi 使用 [Cinder](https://github.com/superwilso/Cinder) 的 NW-A50 模块及用户态工具（按该项目的来源与许可说明使用匹配 release）。它们不随本仓库分发，需要用户自行取得；本项目提供 `start-wifi.sh`、`wifictl.sh` 和 QML/服务端网络接口。

`/data/wifi-zx300/` 至少需要：

```text
compat.ko  cfg80211.ko  mtk_wmt_wifi_soc.ko  wlan_mt.ko
wpa_supplicant  wpa_cli  iw  dhcp.sh
start-wifi.sh
```

`wpa.conf` 由设备端 WiFi 界面按用户输入生成，不要把个人 SSID/密码提交到仓库。`wifictl.sh` 安装在 `/system/vendor/rockbox-zx300/network/wifictl.sh`（当前参考机在 `/data/wifi-zx300/` 也留有一份同哈希副本，但服务调用的是 system 路径）。`remix-boot.sh` 在检测到 `start-wifi.sh` 时后台启动它，源码文件为 `tools/pan/start-wifi.sh`。

## 验收

1. `/init.rc` import `init.remix.rc`；无 `/init.wampy.rc`、无 Wampy/pstserver 进程。
2. `libqeglfs.so` 为库存 `3940ef43...`；probe 为 `77f124c5...`；launcher 为 `ec1c0264...`（2,044,676 字节，C-only、no-wili 构建，含 SD 卡跨文件系统下载发布修复及蓝牙音频/蓝牙 PAN 时禁止自动连接 WiFi/WMT 断电修复）；`sony-cloud-body.js` 为 505,326 字节、SHA-256 `43a92cdd...`（C-only、no-wili 构建）；`cloud-music`（Rust-lite）为 1,204,580 字节、SHA-256 `6c6420b8...`；`zxdav` 为 134,504 字节、SHA-256 `33b7f38e5...`；`zxwifi-save` 为 33,912 字节、SHA-256 `0b330f7ab...`；`wifi-watch.sh` 为 4,265 字节、SHA-256 `3c2d9f5f0...`；`sony-cloud-entry.sh` 为 2,802 字节、SHA-256 `2a8436be7...`；`remix-boot.sh` 为 2,175 字节、SHA-256 `b79fd89ab...`。
3. `HgrmMediaPlayerApp.appcfg` 的 command 指向 `hgrm-bridge-launch.sh`；应用运行且映射了 bridge/probe。
4. `/data/player-bridge-guard/healthy` 存在，`/tmp/zx300-walkman-player.sock` 存在。
5. 开机动画在 `FullLoading` 后仍显示，并在 `OpenInputContextPlugin` 后自然停止；日志无 `/xbin/killall` 缺少库的错误。
6. 网易云播放走库存 PlayerService；音效页的 DSEE/DN/EQ/DC/Vinyl 读到的是库存状态；旧 R25.7 worker/PCM 回退不在当前参考配置中。
7. WiFi 页面能扫描/连接；没有 WiFi 时原蓝牙 PAN 路径仍保留在源码中。
8. 状态栏电量文字显示正确（如已安装补丁）；原版电池图和 bridge 状态保持正常。

## 限制与安全

- 完整源码首装（Wampy 引导 → `first_install` → `finalize`）尚未通过端到端真机验收；不要把它宣称为已验证的一键安装。
- 当前参考机的 bridge/WiFi 是分段 overlay，不是原厂首装包的一部分；升级前备份所有将被替换的系统文件。
- 不要发布 Sony 私有库、个人 WiFi 配置、账号、Cookie、配对状态或设备备份。
- 本配置不包含 wiliwili 与 AstraPod；上游源码仍保留，但不在当前参考构建/验证范围内。

相关文档：[AI 更新指南](../Agent_Install_Gudie.md) · [源码首装](FIRST_INSTALL.md) · [核心包补档](CORE_PACKAGE_0.4.0.md) · [库存状态栏电量补丁](STOCK_BATTERY.md) · [构建与依赖](BUILD.md) · [架构与状态](ARCHITECTURE.md) · [Remix QML probe](../tools/remix_qml_probe.md) · [PlayerService bridge](../tools/native-cloud/WALKMAN_PLAYER_NOTES.md)
