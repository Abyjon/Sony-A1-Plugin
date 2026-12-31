# 常见问题与排错指南（FAQ & Troubleshooting）

[返回首页](../README.md) · [English](en/Troubleshooting.md) · [完整安装教程](Install-Guide.md) · [拍摄使用教程](Usage-Guide.md) · [停用与还原纯原厂](Uninstall-Guide.md)

---

## 一、USB 连接与驱动问题

### Q1. 运行 `a1_manager.py` 提示 `No Sony USB camera detected`
1. 确认相机已**开机**、数据线支持数据传输（不是纯充电线），并直连电脑主板 USB 口。
2. 检查相机菜单：`MENU → 设置 → USB → USB连接模式 → 大容量存储（Mass Storage）`。
3. 不要同时连接两台索尼相机。

### Q2. Windows 提示 `Cannot open Sony Mass Storage` 或 `054c:0336 did not become ready`
- 这是最常见的 Windows 驱动未绑定问题。打开 **[Zadig](https://zadig.akeo.ie/)**：
  1. 点击 `Options → List All Devices`。
  2. 先把相机的大容量存储接口（`054C:xxxx`）替换为 **`WinUSB`**。
  3. 再次运行 `python tools/a1_manager.py status`，相机切换到服务模式后会变成 **`054C:0336`**；如果仍报错，回到 Zadig 为 **`054C:0336`** 也安装 **`WinUSB`**，然后重试。

### Q3. 提示 `Connected camera is NOT Sony ILCE-1 (Gen-1) Official Firmware 4.00!`
- 工具读取了机身 `/usr/share/pmbp/DeviceInfo.xml` 发现不是第一代 ILCE-1 的官方 4.00 固件，已自动拦截保护相机。
- 请检查 `MENU → 设置 → 设置选项 → 版本` 确认**机身**版本是否为 `4.00`（α1 II 与其他固件均不兼容）。

### Q4. 提示 `Camera staging RAM is not clean`
- 说明上一次连接中途断开，残留了临时 RAM 文件。运行以下命令安全清理（只清理哈希匹配的己方文件，不触碰其他文件）：
  ```bash
  python tools/a1_manager.py cleanup
  ```
  或直接拔插电池冷启一次即可清空所有 RAM 残留。

---

## 二、安装与启动问题

### Q5. 刷完 Stage 1 后，换电池开机比以前慢了 2–3 秒正常吗？
- **完全正常。** 刷写 Stage 1 时为了保证新 CP 固件生效，清理了 WBI2 快速冷启快照，因此**每次拔换电池后的首次冷启**会多出约 2–3 秒自检时间。**日常拨杆开关机速度完全正常**，拍摄、对焦、连拍性能零影响。

### Q6. 刷 Stage 1 时存取灯常亮不灭，或 `patch.log` 报 `FAIL_IM_ELF_ALIVE` 怎么办？
- 常亮代表触发了前置校验拒入或自动回滚保护（并未处于写入中，**零写入 NOR**）。
- 确认不再闪烁后，断电拔插电池冷启 → 连上 USB 运行 `python tools/a1_manager.py verify-stage1`，打开 `sessions/<最新目录>/patch.log` 查看具体 `STATUS=` 原因：
  - **`FAIL_IM_ELF_ALIVE`**：表示写前安全窗口内 `/usr/bin/im.elf` 尚未退出（常见于双高速 CFexpress Type A 卡卸载慢、或 USB 供电/网络线程占用）。请按以下组合重试即可顺利通过：
    1. **拔出全部存储卡**（保持卡槽 1 和卡槽 2 **双槽全空**，刷 Stage 1 完全不需要插卡）；
    2. 开启相机 **飞行模式**（关闭 Wi-Fi / 蓝牙 / FTP）；
    3. 确认 `MENU → 设置 → USB → USB连接模式` 为 **大容量存储（Mass Storage）**，并关闭 **`USB供电（USB Power Supply）`**；
    4. **拔插电池冷启**，开机等待约 10 秒后再插 USB 重新运行 `install-stage1`。
  - 其他原因：机身并非纯原厂 4.00 或 `/log` 空间不足。

### Q7. 拷完卡插回相机，没看到「扩展设置」菜单，或按 C 键没反应？
按以下顺序排查：
1. **有没有做「拔插电池冷启」？** 普通拨杆关机属于休眠挂起，不会重新从卡加载插件。首次拷卡或更新 `A1PLUGIN.SO` 后必须**拔电池再装回**开机。
2. **卡上文件是否都在根目录？** `A1PLUGIN.SO`、`A1PLUGIN.SHA` 和 `A1MODELS/` 必须与 `DCIM` 同级；运行 `python tools/verify.py card E:/ --require-models` 确认返回 `PASS` 且没有 `A1PLUGIN.OFF`。
3. **有没有处于照片待机模式？** 退出菜单/回放、**完全松开快门**、断开 USB 后再按 C 键。
4. **C 键顺序对不对？** 插件绑定 **`C3 → C1 → C2 → C4` 中第一个「未设置」** 的按键，且必须是「静止影像的自定键」页（不是视频按键页）。
5. **拉日志确认加载状态**：插上 USB 运行 `python tools/a1_manager.py status`，看 `Last Boot Card-Load Log`：
   - `CARDLOAD_RESULT OK_LOADED`：插件已成功加载，检查菜单与按键设置即可。
   - `ABORT_PLUGIN_OFF`：两张卡中有一张放了 `A1PLUGIN.OFF` 或 `PRECAP.OFF`。
   - `ABORT_NO_SHA`：卡根目录未找到 `A1PLUGIN.SHA`（放错目录或卡未插好）。
   - `ABORT_BAD_SHA_FILE` / `ABORT_SHA_MISMATCH`：不要用记事本编辑 `.SHA`，请用 `install-card` 重新复制原文件。

---

## 三、拍摄与视频使用问题

### Q8. 已经开启了预拍，但半按 / `AF-ON` 后全按没有提前拍到的照片？
检查以下 5 项必须同时满足：
1. **预拍已开启**：首次默认预拍关闭（预设 `0.5s`，修改后自动记忆在 `A1EX5A/B.CFG`），确认已在 `MENU → 设置 → 扩展设置 → 预拍时长` 选择了非「关闭」时长，或已单按未设置 C 键开启，并核对「预拍起始触发」是否匹配你的触发方式。
2. **驱动模式** 必须是 **连拍**（如 `Hi+`），不能是单张/定时/包围曝光。
3. **快门类型** 必须是 **电子快门**（机械快门不支持）。
4. **自动检视** 建议设为 **关**。
5. **半按停留时间**：全按前先稳定半按（或按住 `AF-ON`）0.5–1 秒以上，让滚动缓冲先攒出画面。

### Q9. 为什么预拍张数不是固定的 30 张？
- 预拍档位按**时间窗口**（`0.1s–1.0s`）计算，实际张数 = 当前实际连拍帧率 × 窗口时间，且受镜头光圈/AF 联动、RAW 格式和当时剩余机身缓存共同影响。

### Q10. 可以在两张卡上都放插件吗？能用 SD 卡吗？
- 支持 CFexpress Type A 与 SD 卡，卡槽 1 和卡槽 2 都会自动扫描。
- **建议只在常用的一张卡上放插件和 `A1MODELS/`**，避免两张卡里版本不一致或忘记删另一张卡上的 `A1PLUGIN.OFF`。

### Q11. 为什么「识别速度」里看不到「高精度」选项？
- **`高精度`（`256×160`）没有被删除**。在 `自动`（开机默认，多类模型 `A1YOLO2.BIN`，`192×128`）、`随相机` 和 `火车` 模式下原生菜单会自动隐藏不可选的 `高精度`。
- 只要在 `MENU → 设置 → 扩展设置 → 识别对象` 中切到 **6 类单类专项之一（`鸟类 / 人 / 动物 / 昆虫 / 飞机 / 汽车`）**，「识别速度」就会立即出现 `标准 / 高精度`。

### Q12. 自定义电子快门声音出现 `WAV?` / `WAV!` / `WAV-` 或没有声音？
- **`WAV?`**：未读到 WAV 文件。请将 `A1CLICK.WAV`..`A1CLICK4.WAV` 放在**装有插件的存储卡根目录**（RT934 优先读插件卡，打不开时再查另一张卡），注意不要带浏览器下载产生的 `(1)` 后缀。
- **`WAV!`**：格式或长度不符。要求 **24 kHz、单声道、16 位有符号 PCM WAV**，最长 `49,600` 采样点（约 `2.067 秒`，文件 ≤ `128 KiB`），建议用 `release/A1-Click-Studio-v4.zip` 或 `tools/click.py` 导出。
- **`WAV-`**：机身忙碌或应用失败，退回待机取景后再试；若已显示 `WAV+` 但没有声音，请确认相机处于**电子快门**且未静音/关闭音频信号，且音频开头 120 ms 内有明显声音。

### Q13. 遇到偶发异常想提交反馈，如何抓取运行日志？
不要拔电池，直接把相机连上电脑运行：
```bash
python tools/a1_manager.py fetch-log
```
工具会自动拉取并解码 `a1cardload.log`、`ap-log.json`、`cp-status.txt` 及 V2 遥测文件 `a1-p1-step3-status.bin` 保存在本地 `sessions/` 目录中（无照片数据、无隐私信息），发到 Issue 即可快速定位！
