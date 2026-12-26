# 网易云蓝牙耳机输出（开发版）

本页对应 v0.4.0 的 Sony 蓝牙路径。热点＋耳机共存另见 [PAN_A2DP_EXPERIMENT.md](PAN_A2DP_EXPERIMENT.md)，两种输出可在快捷菜单选择。

## 使用

1. 联网播放歌曲，等待完整缓存；在“已缓存音乐”确认歌曲可用。
2. 打开网易云“设置 → 音频输出 → 切到蓝牙耳机”。此操作断开手机热点并关闭热点自动重连；完整缓存的当前歌曲会保留进度，输出就绪后自动续播。
3. 返回 Sony 的“连接到/添加音频设备”，开启蓝牙并连接耳机。
4. 返回网易云，打开“已缓存音乐”播放。音量键调整本应用的软件音量，Sony/耳机原有音量不会被程序改写。有线和蓝牙音量分别保存，首次蓝牙音量为 24/120。
5. 短按电源键由 Sony 处理熄屏/唤醒，网易云继续播放。暂停或退出会释放蓝牙播放保活。

恢复手机联网前，在“音频输出”选择“切回有线耳机”，再连接热点。联网时会通过 Sony 原生开关关闭蓝牙音频射频；进入原生音频配对页会显示停止热点的入口。

**目前 PAN 手机联网和 Sony A2DP 耳机输出互斥。** 这不是在线歌曲直接串流到蓝牙耳机的实现。wiliwili 共用网络模式，但本次没有给其视频播放器增加 A2DP 音频后端。

## WDT / WiFi 共存修复

2026-12-26 的现场日志显示：Sony 蓝牙输出或蓝牙 PAN 占用时，launcher 的会话网络策略仍会无条件尝试 WiFi `wifi-resume`，QML 的 `autoConnect=false` 只约束界面，不能阻止 launcher。`networkctl.sh audio bluetooth` 原先也只做 `disconnect`，WMT 模块仍保持上电，可能出现 `wlan0` 已加载、只有 IPv6 link-local、WiFi 保活锁长期持有；这使无线模块与蓝牙音频/蓝牙网络同时活跃。该现象与 `wdt_by_pass_pwk` 复位处于同一上下文，但内核日志未采集，不能据此断言复位由哪一个驱动/线程触发。

修复分三层：

- `tools/pan/wifictl.sh` 新增 `wifi-off`（停止 DHCP/wpa、`wlan0 down`、`/dev/wmtWifi` 写 0，模块留驻），并新增 `wifi_power_on` 让 `wifi-connect`、`wifi-scan`、`wifi-resume` 在切回有线后重新给 WMT 上电。
- `tools/pan/wifictl.sh` 在 `sony-audio` 标记或 PAN 锁 `/tmp/zx300-pan-r22/lock` 存在时拒绝 `wifi-connect`、`wifi-scan`、`wifi-resume`，防止界面、WebDAV 或 launcher 再拉起 WiFi。
- `tools/pan/networkctl.sh` 的 `audio bluetooth` 在断开网络后调用 `wifi-off`；`scan`、`connect`、`resume` 在接管 BT 控制器前也会先给 WMT 断电，覆盖蓝牙网络（PAN）和 PAN+A2DP 路径。
- `tools/zx300_launcher.c` 的 WiFi 策略用 `native_bluetooth() || native_pan_owned()` 抑制自动连接，并在发现 WiFi 仍上电时单次补发 `wifi-off`。蓝牙音频/蓝牙网络期间不会进入 `wifi-resume` 重试循环。

这是把已知不支持的无线共存状态封死；它不等于证明所有 WDT 都会消失。仍应在关闭 WiFi 的前提下用本地歌曲 + Sony 蓝牙做长时间对照，并记录 `ro.boot.bootreason`、`uptime` 与 `wifictl.sh wifi-health`。

## 实现与故障原因

- 原播放器只打开 ALSA `hw:0,0`，不能输出到蓝牙。新增可选 `sony-bluetooth` 输出，通过 Sony 的本机 PCM socket 接入 A2DP；失败不会自动改走有线输出。
- Socket 为抽象 UNIX stream：`pst::services::bttransmitterservice`，地址必须使用完整 `sockaddr_un` 长度。36 字节小端头为 `{1,28,0,2,0,1,0,16,sample_rate}`，随后发送双声道 S16_LE PCM。支持 44.1/48 kHz，单声道会复制为双声道；其他采样率明确失败，不按错误速率播放。
- 实测启动协商超过 300 ms。启动窗口允许至多 2.5 秒，后续每次写入背压上限为 300 ms；按单调时钟节奏发送，避免缓存整首歌曲一口气写入 socket。
- 原 PAN 交接会停止 `mtkbt`。重新启动 daemon 不会修复各 Sony 服务保留的旧 IPC 连接，可能出现“显示已连接但无声、开关失效”。新路径先请求 Sony 关闭射频并等待 `/dev/stpbt` 无占用，保留 daemon 和框架服务。无响应则超时退出，不再杀 daemon 或修改其死亡回调。
- 原 launcher 收到电源键会调用 `native_close()`。现在将完整电源键按下/松开交回 Sony，随后重新接管媒体键。蓝牙播放使用定期续期、最长 30 秒的内核 wakelock；正常暂停/退出立即释放，异常退出不会永久持锁。
- Sony 蓝牙播放绕过 ALSA，入口的空闲检查现在也检查已连接的 Sony PCM socket。

## 2026-12-07 验证

- ZX300A / 当前 Walkman One 开发环境、HUAWEI FreeBuds 5：用户确认缓存歌曲有声，实机完成两首歌曲、暂停/继续、下一首及软件音量变化测试。
- 用户确认短按电源键后熄屏持续播放、唤醒正常；读取到背光为 0、播放进程存活且蓝牙播放 wakelock 生效。
- 原生蓝牙开启时发起手机扫描，自动关闭 Sony 射频、完成约 24 秒扫描，再开启 Sony 蓝牙并重新连接 FreeBuds 5。全过程 `mtkbt` PID 未改变，无重启恢复步骤。
- 自动测试覆盖 PCM 头、音量边界、单声道、节奏、断连、背压超时，离线限制与 API 校验，网络模式保留，QML 切换按钮、重复射频关闭抑制和设置布局。

尚未验证所有耳机、所有采样率、长时间熄屏耗电、拔掉 USB 后的整夜播放，以及本次交接改动后的所有手机热点组合。扫描成功不等同于手机 DHCP/互联网全链路已重新验证。

## 开发设备回退

本次开发设备保留 `/system/vendor/rockbox-zx300/before-bt-audio-r1`，包含改动前的 launcher、cloud-player、Sony UI 和两份网络脚本；r2 目录为中间版。先停止本项目播放与 PAN，校验备份后按原路径原子还原，移除 `/data/rockbox-zx300/network/sony-audio` 模式标记并正常重启。账号、配对密钥和歌曲缓存不需删除。不要将这台设备的备份作为其他用户的安装包。
## 同时联网与耳机输出实验

新的单栈 PAN + A2DP 实验实现和验证边界见 [PAN_A2DP_EXPERIMENT.md](PAN_A2DP_EXPERIMENT.md)。当前文档中的 Sony 音频通路仍作为稳定回退；它与 PAN 控制器所有权互斥。


最新开发版的 TWS 缓冲与断线恢复记录见 [TWS 断线恢复](TWS_RECONNECT.md)。单耳曾恢复为双耳，尚不能认定耳机内部同步问题已修复。
