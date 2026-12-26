# Sony α1 (ILCE-1) · V2.00 整合扩展插件（预拍摄 · AI 主体识别 · 全时 DMF · 视频眼部 AF）

[English README](README_EN.md) · [完整安装教程](docs/Install-Guide.md) · [拍摄使用教程](docs/Usage-Guide.md) · [停用与还原纯原厂](docs/Uninstall-Guide.md) · [离线新手引导页](新手指南.html)

为 **索尼第一代 α1（ILCE-1，官方 4.00 固件）** 带来完整整合扩展能力：**原生级 30 fps 全格式预拍摄**（支持半按 + `AF-ON` 双触发）、**机内 AI 主体识别（人/动物/鸟/昆虫/飞机/汽车/火车 + 竖拍旋转识别 + 实验跟踪矫正）**、**AF-S / AF-C 双模式全时 DMF**、**视频动物/鸟眼 AF**，以及直接融入机身原厂界面的 **`MENU → 设置 → 扩展设置`** 原生菜单，支持 **存储卡即插即载**、**正常开关机保活**、**插 USB 正常导照片** 与 **100% 还原纯原厂 4.00**。

> **⚠️ 适用机型与重要提示**
> - **严格仅限**：**Sony ILCE-1（第一代 α1）官方固件 4.00**。**不适用**于 α1 II（ILCE-1M2）、其他索尼机型或非 4.00 固件。所有 USB 工具在执行前均会强校验机身 `DeviceInfo.xml` SHA-256，非目标机型/固件自动拦截。
> - **风险告知**：首次从原厂 4.00 安装需要一次性的机身底层写入（3 个 CP OSPI NOR 扇区 + `/usr/tool/libefence.so` 卡载引导器）。全流程包含多重校验、自动回滚与还原纯原厂工具，但任何涉及闪存的操作均存在理论风险，请在充分阅读教程、电量充足且确认可承担风险后再操作。本项目为独立开源研究项目，与索尼公司无关。
> - **双卡槽安装提醒**：执行 `install-stage1` / `restore-stage1` 时建议**单卡或空卡槽**操作（部分双高速 CFexpress Type A 卡在 USB 模式同时卸载耗时较长，可能触发安装前安全中止 `FAIL_IM_ELF_ALIVE`，零写闪存；拔掉卡槽 2 即可顺利通过）。

---

## ✨ V2.00 核心特性

### 1. 原生机身菜单集成（`MENU → 设置 → 扩展设置`）
无需记忆复杂组合键，直接进入索尼原生 **`MENU → 设置 → 扩展设置`**（位于「设置」第 13 组，紧邻「12 设置选项」）即可直观调节全部 6 项核心设置：

| 入口（设置 → 13 扩展设置） | 6 行扩展设置主界面 |
| :---: | :---: |
| ![ILCE-1 4.00 设置 13 扩展设置入口（QEMU 原生菜单截图，设置值为示例）](images/menu-group-zh.png) | ![ILCE-1 4.00 扩展设置（QEMU 原生菜单截图，设置值为示例）](images/menu-extension-zh.png) |

*ILCE-1 4.00 扩展设置（QEMU 原生菜单截图，设置值为示例；原分辨率 640×480）。*

| 菜单项 | 可选内容 | 开机默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| **预拍时长** (`Pre-Capture`) | `关闭` / `0.1秒` / `0.3秒` / `0.5秒` / `0.7秒` / `1.0秒` | `关闭`（预设 `0.5秒`） | 选时长即开；也可用 C 键一键开关 |
| **主体识别** (`Subject AI`) | `关` / `开` | `开`（卡上有 `A1MODELS/` 时） | 控制机内 AI 主体识别引擎总开关 |
| **识别对象** (`Subject`) | `自动` / `随相机` / `鸟类` / `人` / `动物` / `昆虫` / `飞机` / `汽车` / `火车` | `自动` | 加载 `A1YOLO2.BIN` 后默认进入 `自动`（6 类同识）；`随相机` 跟随原厂摄体检测；单类支持局部眼/头精修 |
| **识别速度** (`AI Speed`) | `标准` / `高精度` | `标准` | `高精度`（`256×160`）在选定 6 类单类专项时可选 |
| **追踪矫正** (`RT Assist`) | `原厂跟踪` / `实验跟踪` | `实验跟踪` | 实时跟踪启用 AI 辅助与 `H10` 失锁重锚（可随时切回 `原厂跟踪`） |
| **全时 DMF** (`Full-Time DMF`) | `关` / `开` | `开` | 独立于 AI 开关，AI 关闭或空卡时依然可用 |

### 2. 原生级 30 fps 预拍摄（半按 S1 + 逻辑 `AF-ON` 默认双触发）
- **半按滚动缓存，全按即刻提交，直接松手零写入取消**：支持 `RAW`、`RAW+JPEG`、`RAW+HEIF`、`JPEG`、`HEIF` 全部 5 种画质格式。
- **默认兼容 `AF-ON` 后键对焦与自定义改键**：同时监听快门半按与 6 项机身逻辑 `AF-ON` 状态（含竖拍手柄、跟踪开+AF开启、眼部 AF、自定义键映射为 AF-ON），无需更改菜单；物理 `AF-ON` 改为非 AF 功能时零误触。
- **极速无缝续拍 & 四层防失控保护**：全按拍完松回半按（或续按 `AF-ON`）即可自动续臂下一轮；保留 V1.69/V1.70 全部写卡排队秒结、满缓存自愈与松手防失控连拍看门狗。
- **快捷键一键开关**：机身 `C3 → C1 → C2 → C4` 顺位中第一个设为「未设置」的自定义键，单按即可一键开关预拍并弹出机身提示；时间窗口可直接在 `扩展设置` 中选择。

### 3. 机内 AI 主体识别（含竖拍识别 & 实时跟踪矫正）
- **多类别识别 + 局部眼/头精修**：内置 19 个精选轻量化模型（`card-files/A1MODELS/`，总计 **`18.25 MiB`**），支持 `自动`（6 类同时识别）、`随相机` 与 `鸟类 / 人 / 动物 / 昆虫 / 飞机 / 汽车 / 火车` 单类专项；在 6 类单类专项下支持 `标准` / `高精度` 与 `L0` 局部眼部/头部精修。
- **竖拍 / 机身旋转全向识别（`0° / 90° / 180° / 270°`）**：实时读取机身硬件朝向，对竖拍/倒置画面采用 `1:1` 无损滑窗旋正推理并反旋回传感器坐标，同步适配竖屏 `480×640` HUD 显示。
- **点/区对焦 `2×` 高清 ROI**：在点、扩展点、区、中间、自定义对焦区域下自动围绕焦点执行 `2×` 高清裁切与出界过滤；一旦进入实时跟踪（RT）立刻自动解锁全画幅追踪。
- **实验跟踪矫正（`H10`）**：在实时跟踪模式下将 AI 识别框与机身原厂跟踪协同融合，偏离或退化失锁时自动重锚；*(注：纯半按稳态跟踪已完成多次实机验证，`S2` 高速连拍期间写卡抢占算力仍可能偶发跟踪框闪烁，持续优化中)*。

### 4. AF-S / AF-C 双模式全时 DMF（防误触真死区）
- **无需切换对焦模式，直接拧对焦环即可微调**：
  - **AF-C 模式**：半按/追焦中拧环瞬间熄灭绿框/暂停 AF 绝不抢焦，停环约 `0.50 s` 后自动重新拉回对焦并复亮绿框。
  - **AF-S 模式**：空闲及合焦亮绿框后拧环瞬间灭绿框并全程锁存手调焦平面，零拉回直至松开半按。
- **防误触入口真死区 + 激活后零死区微调**：未进入全时 DMF 前在 CP 底层屏蔽 `< 30 ticks`（约 `~15°`）的轻微搭手与抖动（彻底阻止机身提前停 AF），主动拧环跨过门槛后立即放行且任意微步零死区顺滑微调；关闭开关或处于视频/MF/DMF 模式时 100% 透传零干预。

### 5. 视频模式原生人 / 动物 / 鸟类眼部 AF & 插卡即用
- **视频眼部 AF**：直接调用机身原生 `MENU → 对焦 → 人脸/眼部AF → 脸/眼摄体检测`，支持待机、录制与休眠唤醒自动恢复。
- **一次安装，终生拷卡升级**：机身装好 Stage 1 与加载器后，日后升级只需替换卡根目录 `A1PLUGIN.SO` + `A1PLUGIN.SHA`（以及按需同步 `A1MODELS/`）并**拔插电池冷启一次**。不放 `A1MODELS/` 时仍可独立运行预拍、视频眼部 AF 与全时 DMF。
- **三级安全退路**：菜单 / C 键关闭功能 → 卡根目录放空文件 `A1PLUGIN.OFF` 停用整套插件 → PC 工具一键彻底还原纯原厂 4.00。

---

## 🧭 从原厂 4.00 开始的完整流程

已安装过 `v1.00–v1.02` 底座与卡端加载器的老用户，**无需重刷机身**，直接跳到 **第 3 步** 更新存储卡文件并拔电池冷启即可！

```text
[准备] 确认机身版本 4.00 + Windows 装好 Python & Zadig WinUSB 驱动（刷 Stage 1 建议单卡或空槽）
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
   └─► 第 3 步：运行 install-card <盘符>（自动复制并校验 A1PLUGIN.SO + A1PLUGIN.SHA + A1MODELS/ 19 个模型）
           └─ 插卡拔电池冷启 ──► 🎉 进入 MENU → 设置 → 扩展设置 开启体验！
```

### 快速启动工具
- **Windows 用户（推荐）**：下载本仓库解压后，直接双击根目录的 **[`A1-Tool.bat`](A1-Tool.bat)**，自动检测/安装依赖并进入交互式菜单。
- **命令行用户（Windows / Linux / macOS）**：
  ```bash
  pip install -r requirements.txt
  python tools/a1_manager.py status
  # 一键写卡（包含插件与 19 个核心 AI 模型）
  python tools/a1_manager.py install-card E:/
  # 仅更新插件本体（卡上已有 A1MODELS/ 或不需要 AI 识别）
  python tools/a1_manager.py install-card E:/ --plugin-only
  ```
- **想先看图文操作或校验卡文件？** 双击打开 **[`新手指南.html`](新手指南.html)**（纯本地离线网页，支持浏览器直接校验 `A1PLUGIN.SO` / `A1PLUGIN.SHA`）。

### 🤖 使用 AI Agent 陪你一步步安装（推荐新手）

如果你使用 Antigravity、Claude Code、Codex、Cursor 或 Gemini CLI 等 AI 编程助手，展开下方提示词直接发给它，AI 会自动帮你校验文件、排查 Zadig 驱动并在每个安全检查点停下来陪你完成安装（**不会私自写闪存**）：

<details>
<summary>点击展开 · 复制给 AI Agent 的中文安装引导提示词</summary>

````markdown
请帮我按官方仓库流程，把我的 **Sony α1 第一代（ILCE-1，官方固件 4.00，当前纯原厂状态）** 安装 **Sony-A1-Plugin V2.00**（30 fps 预拍摄 + AI 主体识别 + 全时 DMF + 视频动物/鸟眼 AF + 原生扩展菜单）。

仓库地址：https://github.com/Abyjon/Sony-A1-Plugin

请你全程作为我的安全安装向导，严格遵守以下规则：

### 铁律（禁止违反）
1. **严格核对机型与版本**：先让我确认机身是第一代 ILCE-1 且 `MENU → 设置 → 设置选项 → 版本` 机身版本为 `4.00`、电量 ≥ 50%、USB 连接模式已设为「大容量存储（Mass Storage）」。刷写 Stage 1 前提醒我保持**单卡或空卡槽**。若不是 ILCE-1 一代 4.00，立即停止。
2. **绝不私自写闪存**：凡涉及写入相机闪存的步骤（`install-stage1`、`install-loader`、`enable-loader`、`uninstall-loader`、`restore-stage1`），**严禁擅自加 `--yes-i-accept-flash-risk` 跳过确认**；每次执行前必须先向我说明这一步会改什么、等我明确回复“同意执行”后再运行。
3. **绝不修改二进制或跳过校验**：不得改动 `firmware/`、`card-files/` 中的任何 `.so`/`.SHA`/`.BIN` 文件，不得绕过 `DeviceInfo.xml` 校验或 `firmware/manifest.json` 哈希校验。
4. **遇错立刻停机保日志**：任何步骤若报错、校验不通过或机身存取灯常亮，立刻停止后续写入，保留 `sessions/` 下的原始回执帮我排查，切勿盲目重试。

### 请按以下阶段一步一步带我操作（每做完一步停下来等我确认）
- **阶段 0：拉取仓库与本地自检**
  1. 克隆或进入 `Sony-A1-Plugin` 目录，先通读 `README.md` 和 `docs/Install-Guide.md`。
  2. 运行 `python -B tools/verify.py manifest` 确认全部 34 件文件（15 件底座/插件 + 19 个核心 AI 模型）哈希全部 `PASS`。
  3. 检查 Python 3.9+ 及依赖（`pip install -r requirements.txt` 或直接用 `.\A1-Tool.bat`）。
- **阶段 1：USB 驱动配置与只读体检**
  1. 指导我开机连 USB，运行 `python -B tools/a1_manager.py status`。
  2. 若 Windows 报无法打开设备或 `054c:0336 did not become ready`，根据报错里的精确 USB ID 指导我用 Zadig 安装 `WinUSB` 驱动，直到 `status` 成功输出 `Sony ILCE-1 (Gen-1) Official Firmware 4.00`、`Stage 1: STOCK 4.00`、`Card Auto-Loader: STOCK`、`/usr: ro (healthy)`。
- **阶段 2（可选推荐）：只读备份 18 MiB CP NOR**
  1. 问我是否先做原厂 NOR 备份；如同意，依次带我跑 `backup-nor` → 等约 35 秒拔插电池冷启 → `fetch-nor-backup` 确认 3 个扇区均为 `MATCH`。
- **阶段 3：安装 Stage 1 CP 底座（3 扇区 NOR）**
  1. 确认机身已为单卡或空卡槽，经我明确确认后执行 `install-stage1`。
  2. 明确提醒我盯紧机身存取灯：**闪烁期间绝不能拔电池**；等指示灯**由闪烁转为彻底熄灭**后再等 3 秒，拔线并**拔插电池冷启**。
  3. 我冷启重连 USB 后，运行 `verify-stage1`，确认 `STAGE1_PATCH_COMPLETE` 与 5 探针 `PASS` 才进入下一阶段。
- **阶段 4：分两步安装卡端自动加载器**
  1. 经我确认后运行 `install-loader` → 核对 `STEP3_LIBEFENCE_PLACED_RO_VERIFIED` 且 `/usr` 为 `ro` → 让我拔线**拔插电池冷启**确认正常开机。
  2. 重连 USB，经我确认后运行 `enable-loader` → 核对 `STEP4_BOOTIN_3P_ENABLED` → 让我插一张**空白卡拔插电池冷启**验证无插件退路正常。
- **阶段 5：写卡与首拍设置**
  1. 让我把存储卡插读卡器并告知盘符，运行 `python -B tools/a1_manager.py install-card <盘符>` 自动复制并校验 `A1PLUGIN.SO` + `A1PLUGIN.SHA` + `A1MODELS/`（19 个核心 AI 模型）。
  2. 提醒我安全弹出存储卡、插入相机并**拔插电池冷启一次**。
  3. 根据 `docs/Usage-Guide.md` 指导我进入 `MENU → 设置 → 扩展设置` 核对 6 行原生菜单、配置预拍必改项（连拍 `Hi+`、电子快门、自动检视关、一个未设置的 C 键）以及体验 AI 主体识别与全时 DMF。

请先从「阶段 0」开始，先检查我的电脑环境并问我确认机身版本和电量。
````

</details>

---

## 📚 完整文档导航

| 文档 | 内容说明 |
| :--- | :--- |
| **[完整安装教程](docs/Install-Guide.md)** | 从原厂 ILCE-1 4.00 开始的保姆级教程（含 Zadig 驱动、双卡提示、NOR 备份、Stage 1、加载器与 V2 拷卡步骤） |
| **[拍摄使用教程](docs/Usage-Guide.md)** | 原生 `扩展设置` 6 行菜单详解、预拍（S1+AF-ON）、AI 主体识别/竖拍/点区 ROI、全时 DMF 与视频眼部 AF |
| **[停用与还原纯原厂](docs/Uninstall-Guide.md)** | 三级退路详解：菜单/快捷键关闭 / `A1PLUGIN.OFF` 停用 / 一键卸载加载器并还原纯原厂 4.00 固件 |
| **[技术架构与原理](docs/Architecture.md)** | 三层系统架构、CP 三页协同（PreCap / AI / H10+全时DMF）、原生菜单桥与安全边界说明 |
| **[常见问题与排错](docs/Troubleshooting.md)** | Zadig 驱动报错、双卡 `FAIL_IM_ELF_ALIVE`、「高精度」显示条件、拔电池冷启与抓日志排错 |
| **[源码与自编译说明](src/README.md)** | 全套 C/汇编源码目录（含 V2 整合引擎）与 `zig cc` 交叉编译指南 |
| **[命令行工具手册](tools/README.md)** | `a1_manager.py` / `verify.py` / `decode_precap.py` 全部命令详解 |

---

## 📦 仓库结构

```text
Sony-A1-Plugin/
├── A1-Tool.bat                  # Windows 一键启动交互式安装/管理工具
├── 新手指南.html                 # 离线图文向导（含浏览器卡包校验与扩展菜单/快捷键预览）
├── requirements.txt             # Python USB 依赖（pyusb / libusb-package / pycryptodomex）
├── card-files/                  # 直接复制到存储卡根目录的 V2.00 完整插件包
│   ├── A1PLUGIN.SO              # V2.00 整合插件本体（604,640 B）
│   ├── A1PLUGIN.SHA             # SHA-256 校验文件（65 B, Unix LF）
│   └── A1MODELS/                # 19 个核心轻量化 AI 模型（共 18.25 MiB）
├── firmware/                    # 经真机验证的机身安装/备份/卸载模块与完整 SHA-256 清单
│   ├── manifest.json            # 全部 34 个文件（15 件二进制 + 19 个 AI 模型）的精确校验清单
│   ├── stage1/                  # Stage 1 CP 底座刷入 / 还原 / 只读验证 / UIPC 验证模块
│   ├── backup/                  # 只读 18 MiB CP NOR 备份模块
│   ├── cardload/                # 卡端引导器 libefence.so 及安装 / 启用 / 卸载 / 状态模块
│   └── precap/                  # 独立只读 CP 状态采集与应急卸载模块
├── tools/                       # 跨平台 PC 端管理工具链
│   ├── a1_manager.py            # 一站式安装、备份、写卡（含模型）、抓日志与卸载工具
│   ├── a1_transport.py          # 受限 Sony 054c:0336 USB 服务通道驱动
│   ├── decode_precap.py         # AP/CP 预拍摄运行日志解码器
│   ├── verify.py                # 零依赖离线完整性校验器（固件 + 卡包 + 19 模型）
│   └── vendor/pmca/             # 固定版本 Sony-PMCA-RE 通信协议层
├── src/                         # 完整 C / ARM32 / AArch64 开源源码（含 V2 整合引擎 src/unified/）
├── docs/                        # 完整中文安装、使用、卸载、架构与排错文档
├── images/                      # 原生「扩展设置」QEMU 实机 UI 截图（PNG）
└── release/                     # 独立卡包 ZIP（完整版含模型 + 仅插件轻量版）与 SHA256SUMS.txt
```

---

## ⚖️ 开源协议与致谢

本项目以 **[GNU GPL v3.0](LICENSE)** 协议开源；详见 [NOTICE.md](NOTICE.md) 中的免责声明与第三方组件致谢（[Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)、PyUSB、libusb 等）。
