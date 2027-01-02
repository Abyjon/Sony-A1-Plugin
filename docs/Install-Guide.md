# 完整安装教程（从原厂 ILCE-1 4.00 开始）

[返回首页](../README.md) · [English](en/Install-Guide.md) · [拍摄使用教程](Usage-Guide.md) · [停用与还原纯原厂](Uninstall-Guide.md) · [常见问题与排错](Troubleshooting.md)

本教程假设你的相机当前处于 **全新原厂状态（Sony ILCE-1 一代，官方固件 4.00）**，带你一步步完成从环境配置到首次拍出预拍照片的全过程。

> **⏱️ 预计耗时**：约 10–15 分钟。全程只需安装一次，日后换卡或升级插件只需替换卡根目录插件文件（及按需同步 `A1MODELS/`）。

---

## 安装前必查清单

1. **核对机型与固件版本**
   - 机身铭牌必须为 **ILCE-1**（第一代 α1，非 α1 II）。
   - 开机进入 `MENU → 设置 → 设置选项 → 版本`，确认 **机身** 显示为 **`4.00`**（不要看成镜头版本）。
   - 如果机身低于 4.00，请先用索尼官网官方包升级至 4.00 再继续。
2. **检查电量与连接线**
   - 电池电量建议 **≥ 50%**（建议满电），准备一根稳定可靠的 USB-C 数据线，直接插电脑主板 USB 口（避免劣质扩展坞）。
3. **备份重要资料 & 刷 Stage 1 建议单卡或空卡槽**
   - 提前导出存储卡上的重要照片与视频。准备一张常用的 CFexpress Type A（或高速 SD）卡。
   - **重要提示**：执行第 1 步 `install-stage1`（或卸载 `restore-stage1`）时无需插卡，建议**双卡槽空置（或仅插单卡）**，并确认 **`MENU → 设置 → USB → USB连接模式 = 大容量存储`**；若触发刷写前安全中止 `FAIL_IM_ELF_ALIVE`（零写闪存），请取出全部存储卡、开启飞行模式并关闭 **`USB供电（USB Power Supply）`** 后拔电池冷启重试。
4. **设置相机 USB 连接模式**
   - 进入 `MENU → 设置 → USB → USB连接模式`，选择 **大容量存储（Mass Storage）**。
   - 建议临时关闭自动关机温度/省电休眠或确保操作期间相机保持唤醒状态。

---

## 第 0 步：电脑环境与 USB 驱动准备

### 1. 安装 Python 依赖
- 安装 **Python 3.9 及以上版本**（Windows 安装时务必勾选 **`Add Python to PATH`**）。
- **Windows 快捷方式**：直接双击本仓库根目录的 **[`A1-Tool.bat`](../A1-Tool.bat)**，它会自动检查 Python、安装 `requirements.txt` 并弹出交互式中文菜单。
- **或手动在终端安装**：
  ```bash
  pip install -r requirements.txt
  ```

### 2. Windows 专用：使用 Zadig 配置 WinUSB 驱动
> Linux / macOS 用户通常无需 Zadig（Linux 需确保普通用户对 VID `054c` 有 udev 访问权限，或使用 `sudo`）。

本工具通过 `libusb-1.0` 与索尼 USB 服务通道通信，Windows 默认的 Mass Storage 驱动无法直接发送底层服务指令，需要用免费的开源工具 **[Zadig](https://zadig.akeo.ie/)** 绑定 `WinUSB`：

1. 将相机开机并通过 USB 连接电脑（确保相机处于**大容量存储**模式）。
2. 打开 **Zadig** → 点击顶部菜单 `Options` → 勾选 **`List All Devices`**。
3. 在下拉列表中找到你的索尼相机（USB ID 为 `054C:xxxx`，例如 Mass Storage 设备），确认右侧目标驱动为 **`WinUSB`**，点击 **`Replace Driver`**。
4. 随后运行一次检测命令：
   ```bash
   python tools/a1_manager.py status
   ```
   - 首次运行时，工具会向相机发送认证握手指令，相机将自动切换为 **索尼服务模式（USB ID `054C:0336`）**。
   - **如果提示 `054c:0336 did not become ready`**：此时不要拔线，回到 Zadig 下拉列表中找到新出现的 **`054C:0336`**，同样为其安装 **`WinUSB`** 驱动，装完重新运行 `python tools/a1_manager.py status` 即可！
5. **成功标志**：终端输出：
   ```text
   [OK] Connected camera verified: Sony ILCE-1 (Gen-1) Official Firmware 4.00
     Step 1 · Stage 1 CP Base   : STOCK 4.00 (not installed yet)
     Step 2 · Card Auto-Loader  : STOCK (not installed yet)
     System /usr Mount          : ro (healthy)
   ```

> **💡 日常导照片说明**：全部安装完成后，如果你想继续用这台 Windows 电脑插线直接当 U 盘导照片，只需在设备管理器里右键刚才替换的索尼大容量存储设备 → 卸载设备（勾选删除驱动）并重插 USB，Windows 就会恢复标准盘符；日后只需用读卡器拷卡或需要维护时再绑一次即可。

---

## （可选但强烈推荐）备份原厂 18 MiB CP NOR 固件

首次安装前，可以为这台相机保存一份原厂 CP NOR 备份。备份过程只读取 NOR，把临时文件放在相机的 `/log` 目录。

```bash
# 1. 启动机内只读备份（约需 30 秒，零写入 NOR）
python tools/a1_manager.py backup-nor

# 2. 等待约 35 秒，等相机写完日志后，断开 USB → 拔插电池冷启 → 开机重插 USB
# 3. 下载到本地 backups/，核对完成标记、18 个分片和 3 个目标扇区
python tools/a1_manager.py fetch-nor-backup
```

**看到 `[OK] Verified 18 MiB NOR backup` 才算校验通过。** 首次安装前应看到三个 `MATCH STOCK`。三个 `MATCH PATCHED` 表示备份包含已安装的 Stage 1，请与原厂备份分开保存。

若出现 `UNEXPECTED`、原厂与补丁扇区混合、日志不完整或分片校验失败，请停止安装，保留本地和机内文件。工具会返回非零退出码并退出当前菜单。

请保留整个 `backups/nor-18m-…/` 目录，包括 `nor_full_18m.bin`（18,874,368 字节）和 `backup.log`。确认备份通过后，可按工具提示执行 `clean-nor-backup` 释放机内临时空间。清理前会重新校验本地备份并比对机内日志。

---

## 第 1 步：安装 Stage 1 CP 底座（3 扇区 NOR，一次性）

**作用**：为协处理器（CP）建立纯内存（RAM）热加载通道，使 30 fps 预拍引擎能够在每次开机时仅在内存中运行、永不再刷 NOR。此步骤仅改写 3 个 4 KiB 扇区（总计改动 849 字节），全程带校验与自动回滚。

### 1. 执行刷入
在 `A1-Tool.bat` 选 **`6`**，或运行：
```bash
python tools/a1_manager.py install-stage1
```
仔细阅读警告后，输入大写 **`YES`** 回车确认。

### 2. 紧盯机身存取灯（关键！）
工具提示 `Worker started on camera!` 后，**立刻观察机身背面/侧面的存储卡存取指示灯（红/橙灯）**：

| 指示灯状态 | 含义 | 你必须做的事 |
| :--- | :--- | :--- |
| **持续闪烁**（约 10–20 秒） | 正在按 `S3 → S1 → S2` 顺序擦写、回读校验 3 个扇区并同步 | **🚫 严禁拔电池、严禁关机！耐心等待！** |
| **由闪烁转为彻底熄灭** | **✅ 全部完成！** 3 扇区校验、WBI2 清理及双 `sync` 全通过 | 等待 3 秒 → 拔掉 USB 线 → **取出并重新装入电池（真冷启）** |
| **转为常亮不灭** | ⚠️ 遇到异常或已触发自动回滚保护 | 确认不再闪烁后拔插电池冷启，重连 USB 运行 `verify-stage1` 查看日志 |

### 3. 冷启并验收 Stage 1
重新开机并插回 USB，在 `A1-Tool.bat` 选 **`7`**，或运行：
```bash
python tools/a1_manager.py verify-stage1
```
看到以下两项全部通过即可进入第 2 步：
```text
  patch.log : STATUS=STAGE1_PATCH_COMPLETE
[PASS] Stage 1 CP UIPC v4 Base is installed, verified, and live-tested!
```

> **ℹ️ 已知正常现象**：刷完 Stage 1 后，每次**拔换电池后的首次冷启**黑屏会比纯原厂多约 2–3 秒（因清理了 WBI2 休眠快照以确保新 CP 代码生效），**平时拨杆开关机速度完全不受影响**。

---

## 第 2 步：安装卡端自动加载器（零改原厂程序，一次性）

**作用**：利用索尼原生 `bootin.elf 3p` 机制，在开机时安全加载存储卡根目录的 `A1PLUGIN.SO`。整个过程分 **放置** 和 **启用** 两小步，中间夹一次冷启验收，安全可控。

### 2a. 放置加载器（此时尚未启用，零影响）
在 `A1-Tool.bat` 选 **`8`**，或运行：
```bash
python tools/a1_manager.py install-loader
```
确认输出 `VERDICT=STEP3_LIBEFENCE_PLACED_RO_VERIFIED` 且 `/usr` 已恢复只读 `ro`。
> **冷启检查**：拔掉 USB → 关机 → **拔插电池冷启** → 确认相机正常进入取景界面。

### 2b. 启用自动加载器
重新连接 USB，在 `A1-Tool.bat` 选 **`9`**，或运行：
```bash
python tools/a1_manager.py enable-loader
```
确认输出 `VERDICT=STEP4_BOOTIN_3P_ENABLED`。
> **空卡退路验证（推荐）**：此时先用一张**没放插件文件**的普通卡（或空卡槽），拔掉 USB → **拔插电池冷启**，确认无卡/空卡时相机秒速跳过加载、100% 正常开机。

---

## 第 3 步：复制 V2.60 插件与 AI 模型到存储卡（完成！）

把存储卡插进电脑读卡器（假设盘符为 `E:`），任选以下两种方式之一：

- **方式 A（推荐，自动复制并校验插件 + 19 个 AI 模型）**：在 `A1-Tool.bat` 选 **`10`**，输入盘符 `E`，或运行：
  ```bash
  python tools/a1_manager.py install-card E:/
  ```
  *(如果只需使用预拍 / 副厂连拍解锁 / FL2·FL3 / B 门定时 / 自定义快门声 / 全时 DMF / 视频眼部 AF，或卡上已有 V2.00–V2.50 同款 `A1MODELS/`，可加 `--plugin-only` 仅更新插件本体；卡根目录原有的 `A1FL23A/B.CFG`、`A1EX2A/B.CFG` 或 `A1EX5A/B.CFG` 配置文件保留即可。)*
- **方式 B（手动复制）**：打开本仓库的 [`card-files/`](../card-files/) 文件夹（或解压 `release/Sony-A1-Plugin-v2.60-full.zip`），将 **`A1PLUGIN.SO`**、**`A1PLUGIN.SHA`** 和 **`A1MODELS/`** 文件夹**直接复制到存储卡根目录**（与 `DCIM` 文件夹同一层，不要用记事本打开保存 `.SHA`）：
  ```text
  存储卡根目录/
  ├── DCIM/
  ├── A1PLUGIN.SO      (712,712 字节)
  ├── A1PLUGIN.SHA     (65 字节，Unix LF)
  └── A1MODELS/        (19 个核心 .BIN 模型，共 18.25 MiB)
  ```
  复制后运行 `python tools/verify.py card E:/ --require-models` 校验通过。

### 最终启动验证
1. 在电脑上**安全弹出**存储卡。
2. 相机保持关机，插入这张存储卡（插卡槽 1 或卡槽 2 均可；建议只在常用的一张卡上放插件）。
3. **取出并重新装入电池，执行一次完整冷启**，开机等待进入取景画面（先不要插 USB）。
4. 按 `MENU → 设置 → 扩展设置` 确认 14 行原生菜单正常出现，然后打开 **[拍摄使用教程](Usage-Guide.md)** 开始使用。
