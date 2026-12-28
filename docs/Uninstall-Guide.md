# 停用与 100% 还原纯原厂指南

[返回首页](../README.md) · [English](en/Uninstall-Guide.md) · [完整安装教程](Install-Guide.md) · [拍摄使用教程](Usage-Guide.md) · [常见问题与排错](Troubleshooting.md)

本项目设计了**三级渐进退路**，你可以按需选择临时关闭、停用卡包，或一键彻底清除所有机身改动、恢复到 **100% 逐字节纯原厂 Sony ILCE-1 4.00**。

| 级别 | 目的 | 操作方式 | 是否改动机身 |
| :--- | :--- | :--- | :---: |
| **L1 · 菜单 / 快捷键关闭** | 拍照时按需关掉单个功能 | 在 `MENU → 设置 → 扩展设置` 单独关闭预拍 / AI 识别 / 全时 DMF，或单按 C 键开关预拍 | 否 |
| **L2 · 停用整套插件** | 临时关闭预拍 + AI + 全时 DMF + 视频眼部 AF | 在卡根目录放空文件 `A1PLUGIN.OFF`（或移走卡上插件文件）后冷启 | 否 |
| **L3 · 彻底还原纯原厂** | 出售相机、送修或升级官方新固件 | 运行 `uninstall-loader` + `restore-stage1` | 是（还原原厂） |

---

## L1：原生菜单或快捷键临时关闭单个功能

- **预拍**：按一次绑定的未设置 C 键（`C3→C1→C2→C4` 顺位），或在 `MENU → 设置 → 扩展设置 → 预拍时长` 选择 **`关闭`**。
- **AI 主体识别 / 全时 DMF**：直接在同一 `扩展设置` 菜单内将对应开关设为 **`关`** 即可实时停用。
- *(注：如需连同视频动物/鸟眼 AF 一并完全对照纯原厂状态，请使用下方 L2 方案。)*

---

## L2：临时停用整套插件（零改动机身）

适合临时想对比纯原厂表现、或排查问题时使用。

### 方法 A：放置 `A1PLUGIN.OFF` 熔断标记（保留卡包，最方便）
- **用工具一键切换（推荐，避免 `.txt` 后缀失误）**：
  ```bash
  # 停用（假设卡盘符为 E:）
  python tools/a1_manager.py disable-card E:/

  # 日后重新启用
  python tools/a1_manager.py enable-card E:/
  ```
- **或手动创建**：在资源管理器勾选「显示文件扩展名」，在卡根目录新建空白文件命名为 **`A1PLUGIN.OFF`**（确认没有 `.txt` 尾巴）。
- 插卡后**拔插电池冷启**，加载器检测到任意卡槽存在 `A1PLUGIN.OFF` 即刻跳过加载，相机按纯原厂运行。

### 方法 B：从卡上移走插件文件
- 删掉或移走两个卡槽根目录下的 `A1PLUGIN.SO` 和 `A1PLUGIN.SHA`（不要动 `DCIM` 与 `PRIVATE`），拔插电池冷启即可。

---

## L3：彻底卸载并 100% 还原纯原厂 4.00

> **⚠️ 顺序非常重要**：务必 **先卸载卡端加载器（第 1 步）**，**再还原 Stage 1 CP NOR 底座（第 2 步）**！

### 准备工作
1. 取出存储卡上的 `A1PLUGIN.SO` 和 `A1PLUGIN.SHA`（或直接拔出存储卡）。
2. 确保相机电量 ≥ 50%、USB 模式为 **大容量存储**，连上电脑。

### 第 1 步：卸载卡端自动加载器
在 `A1-Tool.bat` 选 **`15`**，或运行：
```bash
python tools/a1_manager.py uninstall-loader
```
- 工具会严格先删除 `/setting/mode/dmode` 与 `/setting/mode/preload` 并 `sync()`，确认启动引用彻底解除后，再删除 `/usr/tool/libefence.so` 并同步目录。
- **看到以下两种输出均属正常**：
  - `VERDICT=UNINSTALLED_100PCT_STOCK`：已彻底删除且 `/usr` 已当场挂回只读 `ro`。
  - `REMOUNT_RO_RC=-16`（`-EBUSY`）：因为当前正在运行的 `im.elf` 仍在内存中映射着刚删掉的 `libefence.so`，Linux 暂时无法把 `/usr` 挂回只读，文件实际上已经删除并 `fsync`/`sync` 落盘；此时按提示**拔插电池冷启一次**，再运行 `status` 确认加载器为 `STOCK` 且 `/usr` 挂载为 `ro` 即可继续第 2 步！

### 第 2 步：还原 Stage 1 的 3 个 CP OSPI NOR 扇区
*(提示：执行 `restore-stage1` 时同样建议单卡或空卡槽操作。)*
在 `A1-Tool.bat` 选 **`16`**，或运行：
```bash
python tools/a1_manager.py restore-stage1
```
输入大写 **`YES`** 确认。工具会按最安全的逆序 **`S2（拆钩子）→ S1（恢复 .rodata XN=1）→ S3（清零空闲区）`** 将 3 个扇区逐字节写回索尼官方 4.00 镜像，并清理 WBI2。

- **紧盯机身存取指示灯**：
  - **闪烁中**：严禁拔电池！
  - **由闪烁转为彻底熄灭**：等待 3 秒 → 拔掉 USB → **取出并重新装入电池（冷启）**。

### 第 3 步：验收纯原厂状态
重新开机并连上 USB，运行：
```bash
python tools/a1_manager.py status
```
确认输出以下两项全部回归 **`STOCK`**，即已 **100% 还原为纯原厂 ILCE-1 4.00**：
```text
  Step 1 · Stage 1 CP Base   : STOCK 4.00 (not installed yet)
  Step 2 · Card Auto-Loader  : STOCK (not installed yet)
  System /usr Mount          : ro (healthy)
```
最后按需在相机菜单里恢复你原先习惯的 C 键功能与 USB 连接模式即可。
