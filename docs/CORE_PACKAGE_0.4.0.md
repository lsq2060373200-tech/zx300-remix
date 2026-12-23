# ZX300 Remix 0.4.0 核心包补档

上游 `v0.4.0` Release 的 core 附件目前返回 404。`installer/first_install.py` 和 Windows 安装器都需要这个 `zx300-remix-core-*.zip`，缺少时无法执行首装。本 fork 已重新构建并提供补档 core。

## 下载与校验

| 项目 | 值 |
| --- | --- |
| 文件 | [`zx300-remix-core-0.4.0.zip`](https://github.com/lsq2060373200-tech/zx300-remix/releases/download/v0.4.0-core.20261223/zx300-remix-core-0.4.0.zip) |
| 大小 | 195,734,643 字节 |
| SHA-256 | `8fd661ba0c993cb82e84fa01964ec97f75a262eacf4b8fc8c0aa41df5071fb05` |
| core manifest 版本 | `0.4.0` |
| core 构建源码提交 | `330b42c0319a9ee83995daaebd67f3284887587b` |
| 发布 tag | `v0.4.0-core.20261223` |

本包按当前参考配置构建：不包含 wiliwili 应用运行时（`local_build.wiliwili=false`），也不包含设备账号、Cookie、音乐、个人备份或设备日志。Windows 安装器和源码安装器的 core 摘要已指向本包。

## 使用

先校验下载文件；Windows 的 SHA-256 可用 `certUtil -hashfile zx300-remix-core-0.4.0.zip SHA256`。然后从本 fork 的 `main` 工作区执行：

```sh
python3 -B installer/first_install.py prepare --base stock \
  --core /path/to/zx300-remix-core-0.4.0.zip --out ../remix-build/prepared
```

设备已经装有 Walkman One 时，把 `--base stock` 改为 `--base walkman-one`。后续备份、`install`、`verify` 和 `finalize` 仍按 [源码首装](FIRST_INSTALL.md) 执行；不要跳过设备、备份和授权检查。

## 已发布 EXE 的限制

已经下载的旧 Windows EXE 若内置了旧的上游 core URL/SHA，它仍会寻找失效附件，不能用本文件直接修复。请使用更新后的安装器源码重新构建，或按 [源码首装](FIRST_INSTALL.md) 使用上述 CLI 流程。

`scripts/check_install_source.py --core` 用于核对“从当前 HEAD 现场打包”的 core。发布补档的 core 记录的是构建提交 `330b42c0`，紧随其后的提交才写入发布 URL/SHA，因此不要把该严格同提交检查当作补档包的损坏判断；请核对本页 SHA 和 Release 记录。
