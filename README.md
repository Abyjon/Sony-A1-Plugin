# Sony α1 (ILCE-1) · 30 fps 预拍摄 & 视频动物/鸟眼 AF

[English README](README_EN.md) · [完整安装教程](docs/Install-Guide.md) · [拍摄使用教程](docs/Usage-Guide.md) · [停用与还原纯原厂](docs/Uninstall-Guide.md) · [离线新手引导页](新手指南.html)

为 **索尼第一代 α1（ILCE-1，官方 4.00 固件）** 带来 **原生级 30 fps 全格式预拍摄（Pre-Capture）** 与 **视频模式人 / 动物 / 鸟类眼部 AF**，支持 **存储卡即插即载**、**正常开关机保活**、**插 USB 正常导照片不卸载**，并配套完整的一站式 PC 安装、备份与 **100% 还原纯原厂** 工具。

> **⚠️ 适用机型与重要提示**
> - **严格仅限**：**Sony ILCE-1（第一代 α1）官方固件 4.00**。**不适用**于 α1 II（ILCE-1M2）、其他索尼机型或非 4.00 固件。所有 USB 工具在执行前均会强校验机身 `DeviceInfo.xml` SHA-256，非目标机型/固件自动拦截。
> - **风险告知**：首次从原厂 4.00 安装需要一次性的机身底层写入（3 个 CP OSPI NOR 扇区 + `/usr/tool/libefence.so` 卡载引导器）。虽然全流程均已包含多重校验、自动回滚与还原纯原厂工具，但任何涉及闪存的操作都存在理论变砖风险，请在充分阅读教程、电量充足且确认可承担风险后再操作。本项目为独立开源研究项目，与索尼公司无关。

---

## ✨ 核心特性

### 1. 原生级 30 fps 预拍摄（照片模式）
- **半按滚动缓存，全按即刻提交，直接松手零写入取消**：直接在协处理器（CP）与主机（AP）间滚动管理 RAW/图像缓冲区，取消时零快门写卡、零存取灯闪烁。
- **支持全部 5 种画质格式**：`RAW`（含无损压缩/压缩/未压缩）、`RAW+JPEG`、`RAW+HEIF`、`JPEG`、`HEIF`。
- **5 档秒数窗口 + 机身原厂风 HUD 提示**：`0.1s` / `0.3s` / `0.5s`（默认）/ `0.7s` / `1.0s` + `OFF`，通过机身 **C1–C4 中第一个设为「未设置」的按键** 短按切档、长按 1 秒开关。
- **极速无缝续拍 & 满缓存自愈**：全按拍完后**只需松回半按（不必彻底抬起快门）**即可无缝准备下一轮预拍；遇到高强度连拍缓存见底时自动重试恢复，不再卡死或漏拍。

| 默认 0.5 秒 | 0.1 秒 | 1.0 秒 | 关闭提示 |
| :---: | :---: | :---: | :---: |
| ![0.5s](images/precap-500.svg) | ![0.1s](images/precap-100.svg) | ![1.0s](images/precap-1000.svg) | ![OFF](images/precap-0.svg) |

### 2. 视频模式原生人 / 动物 / 鸟类眼部 AF
- 解除一代 α1 官方 4.00 固件在动态影像（视频）模式下对**动物眼**与**鸟眼**检测的软件屏蔽，直接调用机身原生检测菜单（`MENU → 对焦 → 人脸/眼部AF → 脸/眼摄体检测`），支持待机、录制及休眠唤醒后自动同步恢复。

### 3. 插卡自动加载，日常零感使用
- **一次安装，终生拷卡升级**：机身装好引导器后，日常只需将 `A1PLUGIN.SO` + `A1PLUGIN.SHA` 放在 CFexpress Type A（或 SD）卡根目录即可自动加载，后续功能更新只需替换卡上两个文件，无需再刷机。
- **正常开关机自动保活**：拨动电源开关关机/开机时插件自动安全卸载并重新挂载。
- **插 USB 正常导照片**：插上数据线导照片时插件自动暂停让权，拔线后自动恢复，无需重装。
- **三级安全退路**：机身快捷键秒关预拍 → 卡根目录放空文件 `A1PLUGIN.OFF` 停用整套插件 → PC 工具一键彻底还原纯原厂 4.00。

---

## 🧭 从原厂 4.00 开始的完整流程

默认你的相机是 **全新原厂 ILCE-1（4.00 固件）**，只需按顺序完成以下几步（约 10–15 分钟）：

```text
[准备] 确认机身版本 4.00 + Windows 装好 Python & Zadig WinUSB 驱动
   │
   ├─► (可选推荐) 只读备份 18 MiB CP NOR 原厂固件 ──► backup-nor / fetch-nor-backup
   │
   ├─► 第 1 步：刷入 Stage 1 CP 底座（仅改 3 个 NOR 扇区，可逆）
   │       └─ 等存取灯由闪烁变熄灭 → 拔电池冷启 → 运行 verify-stage1 验证全绿
   │
   ├─► 第 2 步：安装卡端自动加载器（零改原厂二进制，可逆）
   │       ├─ 2a. install-loader（放置 /usr/tool/libefence.so）→ 拔电池冷启确认正常开机
   │       └─ 2b. enable-loader （启用单进程引导）→ 空卡拔电池冷启确认无卡也能正常开机
   │
   └─► 第 3 步：把 card-files/A1PLUGIN.SO + A1PLUGIN.SHA 拷到存储卡根目录
           └─ 插卡拔电池冷启 ──► 🎉 开始 30 fps 预拍摄 & 视频动物/鸟眼 AF！
```

### 快速启动工具
- **Windows 用户（推荐）**：下载本仓库解压后，直接双击根目录的 **[`A1-Tool.bat`](A1-Tool.bat)**，自动检测/安装依赖并进入中文交互式菜单！
- **命令行用户（Windows / Linux / macOS）**：
  ```bash
  pip install -r requirements.txt
  python tools/a1_manager.py status
  ```
- **想先看图文操作或练习按键？** 双击打开 **[`新手指南.html`](新手指南.html)**（纯本地离线网页，支持浏览器直接校验卡文件 SHA-256 与模拟 C 键切档）。

### 🤖 使用 AI Agent 陪你一步步安装（推荐新手）

如果你使用 Antigravity、Claude Code、Codex、Cursor 或 Gemini CLI 等 AI 编程助手，展开下方提示词直接发给它，AI 会自动帮你校验文件、排查 Zadig 驱动并在每个安全检查点停下来陪你完成安装（**不会私自写闪存**）：

<details>
<summary>点击展开 · 复制给 AI Agent 的中文安装引导提示词</summary>

````markdown
请帮我按官方仓库流程，把我的 **Sony α1 第一代（ILCE-1，官方固件 4.00，当前纯原厂状态）** 安装 **Sony-A1-Plugin**（30 fps 全格式预拍摄 + 视频动物/鸟眼 AF）。

仓库地址：https://github.com/Abyjon/Sony-A1-Plugin

请你全程作为我的安全安装向导，严格遵守以下规则：

### 铁律（禁止违反）
1. **严格核对机型与版本**：先让我确认机身是第一代 ILCE-1 且 `MENU → 设置 → 设置选项 → 版本` 机身版本为 `4.00`、电量 ≥ 50%、USB 连接模式已设为「大容量存储（Mass Storage）」。若不是 ILCE-1 一代 4.00，立即停止。
2. **绝不私自写闪存**：凡涉及写入相机闪存的步骤（`install-stage1`、`install-loader`、`enable-loader`、`uninstall-loader`、`restore-stage1`），**严禁擅自加 `--yes-i-accept-flash-risk` 跳过确认**；每次执行前必须先向我说明这一步会改什么、等我明确回复“同意执行”后再运行。
3. **绝不修改二进制或跳过校验**：不得改动 `firmware/`、`card-files/` 中的任何 `.so`/`.SHA` 文件，不得绕过 `DeviceInfo.xml` 校验或 `firmware/manifest.json` 哈希校验。
4. **遇错立刻停机保日志**：任何步骤若报错、校验不通过或机身存取灯常亮，立刻停止后续写入，保留 `sessions/` 下的原始回执帮我排查，切勿盲目重试。

### 请按以下阶段一步一步带我操作（每做完一步停下来等我确认）
- **阶段 0：拉取仓库与本地自检**
  1. 克隆或进入 `Sony-A1-Plugin` 目录，先通读 `README.md` 和 `docs/Install-Guide.md`。
  2. 运行 `python -B tools/verify.py manifest` 确认 15 件文件哈希全部 `PASS`。
  3. 检查 Python 3.9+ 及依赖（`pip install -r requirements.txt` 或直接用 `.\A1-Tool.bat`）。
- **阶段 1：USB 驱动配置与只读体检**
  1. 指导我开机连 USB，运行 `python -B tools/a1_manager.py status`（Windows 可用 `.\A1-Tool.bat status`）。
  2. 若 Windows 报无法打开设备或 `054c:0336 did not become ready`，根据报错里的精确 USB ID 指导我用 Zadig 安装 `WinUSB` 驱动，直到 `status` 成功输出 `Sony ILCE-1 (Gen-1) Official Firmware 4.00`、`Stage 1: STOCK 4.00`、`Card Auto-Loader: STOCK`、`/usr: ro (healthy)`。
- **阶段 2（可选推荐）：只读备份 18 MiB CP NOR**
  1. 问我是否先做原厂 NOR 备份；如同意，依次带我跑 `backup-nor` → 等约 35 秒拔插电池冷启 → `fetch-nor-backup` 确认 3 个扇区均为 `MATCH`。
- **阶段 3：安装 Stage 1 CP 底座（3 扇区 NOR）**
  1. 经我明确确认后执行 `install-stage1`。
  2. 明确提醒我盯紧机身存取灯：**闪烁期间绝不能拔电池**；等指示灯**由闪烁转为彻底熄灭**后再等 3 秒，拔线并**拔插电池冷启**。
  3. 我冷启重连 USB 后，运行 `verify-stage1`，确认 `STAGE1_PATCH_COMPLETE` 与 5 探针 `PASS` 才进入下一阶段。
- **阶段 4：分两步安装卡端自动加载器**
  1. 经我确认后运行 `install-loader` → 核对 `STEP3_LIBEFENCE_PLACED_RO_VERIFIED` 且 `/usr` 为 `ro` → 让我拔线**拔插电池冷启**确认正常开机。
  2. 重连 USB，经我确认后运行 `enable-loader` → 核对 `STEP4_BOOTIN_3P_ENABLED` → 让我插一张**空白卡拔插电池冷启**验证无插件退路正常。
- **阶段 5：写卡与首拍设置**
  1. 让我把存储卡插读卡器并告知盘符，运行 `python -B tools/a1_manager.py install-card <盘符>` 自动复制并校验 `A1PLUGIN.SO` + `A1PLUGIN.SHA`。
  2. 提醒我安全弹出存储卡、插入相机并**拔插电池冷启一次**。
  3. 根据 `docs/Usage-Guide.md` 列出必改的 4 项拍照设置（连拍 `Hi+`、电子快门、自动检视关、把 `C1–C4` 中一个设为「未设置」）和视频动物/鸟眼 AF 菜单位置，陪我做完 30 秒取消/提交首拍验证。

请先从「阶段 0」开始，先检查我的电脑环境并问我确认机身版本和电量。
````

</details>

---

## 📚 完整文档导航

| 文档 | 内容说明 |
| :--- | :--- |
| **[完整安装教程](docs/Install-Guide.md)** | 从原厂 ILCE-1 4.00 开始的保姆级教程（含 Zadig 驱动配置、NOR 备份、Stage 1、卡载引导器与拷卡步骤） |
| **[拍摄使用教程](docs/Usage-Guide.md)** | 相机必改设置、C1–C4 快捷键逻辑、5 档时间窗口、极速续拍技巧、视频动物/鸟眼 AF 设置 |
| **[停用与还原纯原厂](docs/Uninstall-Guide.md)** | 三级退路详解：快捷键暂停 / `A1PLUGIN.OFF` 停用 / 一键卸载引导器并还原纯原厂 4.00 固件 |
| **[技术架构与原理](docs/Architecture.md)** | 三层系统架构、3 扇区 NOR 精准改动表、`bootin.elf 3p` 单进程机制与安全边界说明 |
| **[常见问题与排错](docs/Troubleshooting.md)** | Zadig 驱动报错、开机慢 2–3 秒原因说明、C 键无反应、抓日志排错等常见问题 |
| **[源码与自编译说明](src/README.md)** | 全套 C/汇编源码目录说明与 `zig cc` 交叉编译指南 |
| **[命令行工具手册](tools/README.md)** | `a1_manager.py` / `verify.py` / `decode_precap.py` 全部命令详解 |

---

## 📦 仓库结构

```text
Sony-A1-Plugin/
├── A1-Tool.bat                  # Windows 一键启动交互式安装/管理工具
├── 新手指南.html                 # 离线图文向导（含浏览器卡包校验与 HUD 按键模拟）
├── requirements.txt             # Python USB 依赖（pyusb / libusb-package / pycryptodomex）
├── card-files/                  # 直接复制到存储卡根目录的插件文件（V1.64）
│   ├── A1PLUGIN.SO              # 预拍摄 + 视频眼部 AF 合体插件（45,416 B）
│   └── A1PLUGIN.SHA             # SHA-256 校验文件（65 B, Unix LF）
├── firmware/                    # 经真机验证的机身安装/备份/卸载模块与完整 SHA-256 清单
│   ├── manifest.json            # 全部 15 个二进制文件的字节数与 SHA-256 校验清单
│   ├── stage1/                  # Stage 1 CP 底座刷入 / 还原 / 只读验证 / UIPC 验证模块
│   ├── backup/                  # 只读 18 MiB CP NOR 备份模块
│   ├── cardload/                # 卡端引导器 libefence.so 及安装 / 启用 / 卸载 / 状态模块
│   └── precap/                  # 独立只读 CP 状态采集与应急卸载模块
├── tools/                       # 跨平台 PC 端管理工具链
│   ├── a1_manager.py            # 一站式安装、备份、拷卡、抓日志与卸载工具
│   ├── a1_transport.py          # 受限 Sony 054c:0336 USB 服务通道驱动
│   ├── decode_precap.py         # AP/CP 预拍摄运行日志解码器
│   ├── verify.py                # 零依赖离线完整性校验器
│   └── vendor/pmca/             # 固定版本 Sony-PMCA-RE 通信协议层
├── src/                         # 完整 C / ARM32 / AArch64 开源源码
├── docs/                        # 完整中文安装、使用、卸载、架构与排错文档
├── images/                      # 机身原厂风 5 档 HUD 示意图
└── release/                     # 独立卡包 ZIP 压缩包与 SHA256SUMS.txt
```

---

## ⚖️ 开源协议与致谢

本项目以 **[GNU GPL v3.0](LICENSE)** 协议开源；详见 [NOTICE.md](NOTICE.md) 中的免责声明与第三方组件致谢（[Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)、PyUSB、libusb 等）。
