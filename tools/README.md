# PC 端命令行工具手册

[返回首页](../README.md) · [完整安装教程](../docs/Install-Guide.md) · [常见问题](../docs/Troubleshooting.md)

本目录提供一套完整的跨平台 Python 3.9+ 管理工具，覆盖从原厂 ILCE-1 4.00 安装、备份、拷卡校验、运行日志解码到一键还原纯原厂的全生命周期。

---

## 依赖安装

```bash
pip install -r requirements.txt
```
- `a1_manager.py`（USB 通信相关命令）需要 `pyusb`、`libusb-package`、`pycryptodomex`。
- `verify.py`、`decode_precap.py` 与 `click.py` **零第三方依赖**，仅需标准库即可离线运行。
- Windows 用户可直接双击仓库根目录的 **[`A1-Tool.bat`](../A1-Tool.bat)** 自动安装依赖并打开交互式菜单。

---

## `tools/a1_manager.py` 命令速查

不带参数直接运行 `python tools/a1_manager.py` 会进入**交互式菜单**；也支持以下全部命令行子命令：

| 命令 | 作用 | 是否写闪存 |
| :--- | :--- | :---: |
| `python tools/a1_manager.py usb-check` | 列出已连接的索尼 USB 设备及当前模式 | 否 |
| `python tools/a1_manager.py status` | 只读巡检机身身份、Stage 1 状态、加载器状态与上次启动日志 | 否 |
| `python tools/a1_manager.py backup-nor` | 启动机内只读 18 MiB CP NOR 备份任务 | 否 |
| `python tools/a1_manager.py fetch-nor-backup` | 下载 18 MiB NOR 备份，核对完成标记、18 个分片和 3 个扇区。失败时返回非零退出码并保留文件 | 否 |
| `python tools/a1_manager.py clean-nor-backup --verified-dir <目录>` | 复核本地镜像与 `backup.log`，核对机内日志后按文件校验值清理机内临时备份 | 否 |
| `python tools/a1_manager.py install-stage1` | **第 1 步**：刷入 3 扇区 Stage 1 CP UIPC v4 底座 | **是 (NOR)** |
| `python tools/a1_manager.py verify-stage1` | 拉取 Stage 1 日志并执行只读 DMA + 5 探针实时 UIPC 验证 | 否 |
| `python tools/a1_manager.py install-loader` | **第 2a 步**：放置 `/usr/tool/libefence.so` 并恢复 `/usr` 只读 | **是 (`/usr`)** |
| `python tools/a1_manager.py enable-loader` | **第 2b 步**：写入 `/setting/mode/{preload,dmode=3p}` | **是 (`/setting`)** |
| `python tools/a1_manager.py install-card E:/` | **第 3 步**：复制 `A1PLUGIN.SO` + `A1PLUGIN.SHA` + `A1MODELS/`（19 个核心 AI 模型）到存储卡并校验（可加 `--plugin-only` 仅更新插件） | 仅写卡 |
| `python tools/a1_manager.py verify-card E:/` | 只读校验存储卡根目录的插件文件、AI 模型与禁用标记（加 `--require-models` 强制要求 19 模型） | 否 |
| `python tools/a1_manager.py disable-card E:/` | 在卡根目录创建 0 字节 `A1PLUGIN.OFF`（临时停用整套插件） | 仅写卡 |
| `python tools/a1_manager.py enable-card E:/` | 移除卡根目录的 `A1PLUGIN.OFF` / `PRECAP.OFF` | 仅写卡 |
| `python tools/a1_manager.py fetch-log` | 从相机 RAM 拉取并解码预拍与 V2 AI/RT 运行日志到 `sessions/` | 否 |
| `python tools/a1_manager.py uninstall-loader` | **卸载 1/2**：先删 `/setting/mode`，再删 `/usr/tool/libefence.so` | **是 (还原)** |
| `python tools/a1_manager.py restore-stage1` | **卸载 2/2**：按逆序还原 3 个 NOR 扇区回纯原厂 4.00 | **是 (还原)** |
| `python tools/a1_manager.py cleanup` | 精确哈希清理相机 RAM 中残留的 `/tmp/jiritsu/libJit.so` 与回执 | 否 |

> 所有运行回执自动归档在本地 `sessions/` 目录（已在 `.gitignore` 中排除，不会意外提交）。

---

## `tools/verify.py`（零依赖离线校验）

```bash
# 校验仓库内全部 34 个文件（15 件预编译二进制/卡包 + 19 个核心 AI 模型）SHA-256
python tools/verify.py manifest

# 校验存储卡根目录（替换 E:/ 为实际盘符；加 --require-models 强制检查 19 模型）
python tools/verify.py card E:/ --require-models
```

---

## `tools/click.py`（自定义电子快门声音 WAV 转换）

```bash
# 生成默认示例 A1CLICK.WAV（24 kHz 单声道 16 位 PCM）
python tools/click.py --out A1CLICK.WAV

# 将自定义 PCM WAV 截取并转换为机身兼容格式（--start 指定起始秒数）
python tools/click.py input.wav --start 0.05 --out A1CLICK.WAV
```

*(也可直接双击 [`tools/click-studio/A1Click.html`](click-studio/A1Click.html) 或解压 `release/A1-Click-Studio-v4.zip` 在浏览器离线可视化截取并试听，目录内附带 4 个示例 WAV。)*

---

## `tools/decode_precap.py`（离线日志解码）

```bash
python tools/decode_precap.py sessions/<目录>/a1-cp-precap-status.bin --kind status
python tools/decode_precap.py sessions/<目录>/a1-cp-precap-log.bin --kind ap-log --json-out ap-log.json
```

---

## 自动化离线自检

仓库自带纯离线自动化测试（零触机）：
```bash
python -B tools/test_repo.py
python -BO tools/test_repo.py
node tools/test_guide.mjs
```
