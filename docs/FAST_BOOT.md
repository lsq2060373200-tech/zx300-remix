# Fast Boot：跳过启动时的媒体数据库扫描

参考 [WLKMN Studio](https://github.com/Dexxzy/wlkmnstudio) 的 Fast Boot 方案，改写为
ZX300 Remix 的启动链。参考机的库存 `libMediaStoreService.so` 与该项目支持的 Walkman One
构建相同，所以可以直接使用其已验证的扫描器补丁。

## 工作方式

- 库存库：`/system/vendor/sony/lib/libMediaStoreService.so`，
  MD5 `d3268ccc423d8369043a378ba26ebe0b`。
- 打补丁后 MD5：`6199936247993fcac26fec6950e7da12`（不要修改其它构建）。
- 补丁把扫描工作线程里的 crawl 调用改到一个小 Thumb stub：stub 先 `unlink()` 标记文件
  `/data/wlkmn_rescan`。标记原本不存在时，它直接返回，跳过整次 `/contents` 遍历；标记存在时，
  它删掉标记后继续执行原来的 crawl。
- `tools/remix_boot.sh` 在 Remix 启动前（且已确认 `/contents` 挂载后）启动一个监视器。
  监视器只在“先看到 `/contents` 已挂载、随后又卸载”时写入标记，因此 USB 大容量存储传输后
  仍会真正重扫、收录新音乐；普通开机没有标记，直接快速启动。
- 启动脚本的监视器是 Remix 专用适配；没有修改 Sony 的 `/system/bin/buildinfo.sh`。

## 设备实测

参考机（NW-ZX300A，Walkman One 01.10）：

| 阶段 | 结果 |
|---|---:|
| 打补丁前 MediaStore 锁定时间 | 约 28 秒 |
| 打补丁后 MediaStore 锁定时间 | 约 46 毫秒 |
| 普通启动后的 `/data/wlkmn_rescan` | 不存在 |
| 后台扫描监视器 | `/tmp/wlkmn_scanwatch.pid` 存在 |
| QML 注入（另一个启动阶段） | 仍约 47 秒 |

Fast Boot 消除的是数据库扫描阶段，不等于整个 Sony/Remix/网易云启动都瞬时完成。

## 工具

`tools/wlkmn_fastboot.py` 只做本地二进制补丁，不包含 Sony 库文件：

```sh
python3 tools/wlkmn_fastboot.py check  libMediaStoreService.stock.so
python3 tools/wlkmn_fastboot.py patch  libMediaStoreService.stock.so libMediaStoreService.gated.so
```

`check` 会识别“已验证库存库”“已经打补丁”或“未知构建”；只有库存 MD5 和调用点签名都匹配时
`patch` 才会写出文件。

## 给已有设备应用

先备份库存库到主机和 `/data/local/tmp`，再安装补丁；不要直接覆盖未知库：

```sh
adb pull /system/vendor/sony/lib/libMediaStoreService.so libMediaStoreService.stock.so
python3 tools/wlkmn_fastboot.py check libMediaStoreService.stock.so
python3 tools/wlkmn_fastboot.py patch libMediaStoreService.stock.so libMediaStoreService.gated.so
adb push libMediaStoreService.stock.so /data/local/tmp/libMediaStoreService.stock.so
adb push libMediaStoreService.gated.so /data/local/tmp/libMediaStoreService.gated.so
adb shell 'mount -o remount,rw /system'
adb shell 'cp /data/local/tmp/libMediaStoreService.gated.so /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'chmod 755 /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'chown 0:0 /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'mv /system/vendor/sony/lib/libMediaStoreService.so.new /system/vendor/sony/lib/libMediaStoreService.so'
adb shell 'sync'
adb shell 'mount -o remount,ro /system'
adb shell 'md5sum /system/vendor/sony/lib/libMediaStoreService.so'
```

同时确认设备上的 `remix-boot.sh` 已是包含 `wlkmn_scanwatch` 监视器的当前版本，然后正常重启。
启动脚本会启动监视器；普通启动后应当没有 `/data/wlkmn_rescan`。

如果 `/system` 重新挂载提示 busy，先确认它当前是否为 `ro`，再用不带 `set -e` 的方式逐步执行并
核对返回码；不要在未备份的情况下继续。不要把这里的命令当作一键批量脚本执行。

## 回退

把库存备份恢复到原路径，重新挂载只读并重启；监视器即使仍在运行也不会影响库存库：

```sh
adb push libMediaStoreService.stock.so /data/local/tmp/libMediaStoreService.stock.so
adb shell 'mount -o remount,rw /system'
adb shell 'cp /data/local/tmp/libMediaStoreService.stock.so /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'chmod 755 /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'chown 0:0 /system/vendor/sony/lib/libMediaStoreService.so.new'
adb shell 'mv /system/vendor/sony/lib/libMediaStoreService.so.new /system/vendor/sony/lib/libMediaStoreService.so'
adb shell 'sync; mount -o remount,ro /system'
```

补丁来自 [WLKMN Studio](https://github.com/Dexxzy/wlkmnstudio) 的 MIT 代码；许可文本见
[THIRD_PARTY_FASTBOOT.txt](../THIRD_PARTY_FASTBOOT.txt)。修改系统媒体服务有卡在
“Creating Database”或启动失败的风险，务必保留库存库备份。
