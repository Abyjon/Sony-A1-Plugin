# PC Remote USB 3.2 高速跟焦桥接（USB Turbo AF · `0x92F0 / 0x92F1`）

[返回首页](../README.md) · [English](en/PTP-Turbo-Bridge.md) · [技术架构说明](Architecture.md) · [源码说明](../src/README.md)

本模块是面向 **Sony ILCE-1（第一代 α1，官方 4.00 固件）** 的**纯 RAM、双重可选隔离（编译期 + 运行期）**扩展，用于在 **PC Remote（USB 3.2）** 模式下，把机内 `H_MONI` 实时图像通路和 CP `120 Hz` 对焦/追踪引擎低延迟桥接给外部算力端（如搭载移动端 NPU 的客户端 [MyA1](https://github.com/WuNein/SonyPTP4APK)）。

---

## 一、设计原则与零侵入保证

1. **零额外闪存写入**：所有逻辑完全运行于 `A1PLUGIN.SO` 纯 RAM 层，不改动 Stage 1 OSPI NOR 底座，不改动 CP 5 页二进制布局，不修改 `/usr`。
2. **编译期完全可裁剪（`ENABLE_PTP_TURBO`）**：
   - `python src/unified/build.py --no-ptp-turbo` 会以 `-DENABLE_PTP_TURBO=0` 编译，不编入 `unified_ptp_turbo.c`、`ext_current_drive()`、`ubus_dma_phys_to_phys()`、`uai_turbo_*()` 及第 14 行原生菜单，产出纯原版 V2.60 `A1PLUGIN.SO`。
3. **运行期默认关闭、热切换免重启**：
   - 在 `MENU → 设置 → 扩展设置` 末行新增 **`USB高速跟焦`**（英文 `USB Turbo AF` / 日文 `USB高速AF`），首次默认 **`关`**。
   - 关闭状态下不会挂钩 `libInfraRemote.so`，不占用 USB/DMA/CP 资源，对原厂 PC Remote 与原插件全部功能零影响。
   - 切到 **`开`** 立即生效；切回 **`关`** 立即清空 CP 提议、撤防 H10 并还原 `.got.plt` 槽位与原厂 `op_table`，无需重启相机。
4. **独立持久化配置（不破坏原版 `A1EX5A/B.CFG`）**：
   - 开关状态单独保存在当前存储卡根目录 **`A1PTPT.CFG`**（16 字节，含 `magic = 0x54505450 "PTPT"`、`version = 1`、`enabled ∈ {0,1}` 与 CRC32），采用 `A1PTPT.TMP` 写入 → `Fsys_Flush` → `Fsys_Close` → 原子 `Fsys_Rename` 更新，完全不改动原版 `68 B` 的 `A1EX5A.CFG / A1EX5B.CFG`。

---

## 二、纯 RAM 挂钩与安全审计

核心实现位于 [`src/unified/ap/unified_ptp_turbo.c`](../src/unified/ap/unified_ptp_turbo.c) 与 [`src/unified/ap/unified_ptp_turbo.h`](../src/unified/ap/unified_ptp_turbo.h)。

### 1. `libInfraRemote.so`（ILCE-1 4.00）只读指纹与 `.got.plt` 槽位

写入任何内存前，模块通过 `dlsym` + `dladdr`（回退 `/proc/self/maps` 仅匹配首个 `r-xp 00000000` 映射）定位 `libInfraRemote.so` 基址，并强制逐字校验以下 4 条入口指令指纹，任一不匹配则静默放弃：

| 目标符号 / 位置 | RVA | 校验指纹 / 用途 |
| :--- | :---: | :--- |
| `MrpwOperationsManager::Get()` | `0x000E6540` | `0xA9BA7BFD` (`stp x29, x30, [sp, #-0x60]!`), `0x910003FD` (`mov x29, sp`) |
| `MtpRemotePcWorker::RegisterPtpInfo()` | `0x000AA1EC` | `0xA9BE7BFD` (`stp x29, x30, [sp, #-0x20]!`) |
| `MtpRemotePcWorker::UnregisterPtpInfo()` | `0x000AA224` | `0xA9BE7BFD` (`stp x29, x30, [sp, #-0x20]!`) |
| `MtpRemotePcWorker::s_workerInfo` | `0x001551C8` | 指向活动 `PTPW_INFO`（`+0x28` 为当前 `op_table` 指针，用于热启/热停同步） |
| `.got.plt` 槽位 `MrpwOperationsManager::Get` | `0x00154420` | 位于 `.got.plt (0x150FE8..0x154980)`，在 `GNU_RELRO` 之外可写，不改 `.text` |
| `.got.plt` 槽位 `MtpRemotePcWorker::UnregisterPtpInfo` | `0x001531D8` | 同上；断开 PC Remote 时即时清理客户端租约与 CP 提议 |

- `hook_mrpw_get()` 复制原厂 `PTPW_OP_TABLE`（每项 32 字节，静态缓冲区上限 256 项，零堆分配），在末尾追加 `0x92F0`（`PTPW_DIR_CAM_TO_HOST = 2`）与 `0x92F1`（`PTPW_DIR_HOST_TO_CAM = 1`）。
- 卸载 / 菜单关闭时，`unhook_runtime()` 原子还原保存的原始 `.got.plt` 值，并在 `s_workerInfo->op_table == g_turbo_op_table` 时还原 `g_orig_op_table`。
- 保持 `A1PLUGIN.SO` 严格满足 **`RWX = 0`**、零 libc 依赖、仅导入 `libdl.so.2`。

### 2. 并发锁顺序与 DMA / UIPC 解耦

- **`unified_bus.c`**：将 UIPC 序列号/状态等待锁（`g_uipc_lock`）与 DMA 总线锁（`g_bus_lock`）拆分，严格遵循唯一加锁序 **`uipc_lock → bus_lock`**（无反向加锁，杜绝死锁）。等待 CP UIPC 状态期间仅在 ~50 µs 状态读取窗口持有 `g_bus_lock`，避免零拷贝 `H_MONI` `sen_dma_transfer` 被 UIPC 轮询阻塞 12–16 ms；同时在 `uipc_wait_status_uipc_locked()` 前 2 ms 使用短轮询替代 4 ms Linux jiffy 盲睡。
- **`unified_ai.c`**：新增 `g_prop_lock` 保护 CP Page 1 提议槽位与 Page 2 `H10` 控制区写入（所有 CP 写路径均在 `prop_lock` 下调用 `ubus_uipc_*`，锁序固定为 **`prop_lock → uipc_lock → bus_lock`**）。
- **租约互斥与休眠安全**：外部客户端租约 `TURBO_CLIENT_HOLD_NS = 2.0 s`。租约期内 `uai_coord_thread` 跳过机内 NEON 推理并专责消费异步 AF 邮箱（`uptp_service_async_af()`）；客户端超时、拔线、切大容量存储或进入 Suspend-to-RAM 时自动清零 CP 提议、撤防 H10 并交还机内控制权。

---

## 三、自定义 PTP 线缆协议（`0x92F0 / 0x92F1`）

### 1. `0x92F0` · `MYA1_GET_HMONI`（`Cam → Host`）

- **请求参数 `params[0..4]`**：
  - `params[0]`：低 8 位为模式（`0 = 仅 64 B 探测头`、`1 = L1 320×213 UYVY`、`2 = L0 640×426 UYVY`）；`bit 8`（`MYA1_GET_FL_SKIP_DUP = 0x0100`）开启重复帧跳过。
  - `params[1]`：主机已收到的上一帧 `moni_seq`（开启 `SKIP_DUP` 且机内尚未刷新新帧时，仅返回 64 B 帧头并置位 `MYA1_SF_DUP`）。
  - `params[2..4]`（可选，顺路夹带 AF，零额外往返）：当 `num_params >= 5` 且 `(params[4] & MYA1_AF_FL_ACTIVE) != 0` 时解析外部 NPU 坐标（`params[2]` 低/高 16 位 `cx/cy`）、实测框宽高（`params[3]` 低/高 16 位 `bw/bh`）与标志/速度步长/追踪 ID（`params[4]`），直接写入异步 AF 邮箱，免去一次独立 `0x92F1` USB 事务。
- **零拷贝传输**：当 `libptp.so` 提供 64 字节对齐的连续物理缓冲区（`0x400000000..0x500000000`）时，通过 `ubus_dma_phys_to_phys()` 直接从 `H_MONI` 物理地址 `sen_dma_transfer` 到 USB DMA 缓冲，单帧 `640×426`（`545,280 B`）DMA 约 `2.1–3.2 ms`。
- **响应载荷**：前置固定 **64 字节 `MyA1FrameHdr`**（`_Static_assert == 64`）；携带像素帧时 `pixfmt = 2`，在 64 B 帧头后追加 52 B 零填充（共 `116 B`，叠加 `12 B` PTP 数据容器头后像素起始偏移恰为 `128 B` 满足 64 字节零拷贝对齐）：

| 偏移 | 类型 | 字段 | 说明 |
| :---: | :---: | :--- | :--- |
| `+0x00` | `u32` | `magic` | `0x5431414D` (`"MA1T"`) |
| `+0x04` | `u16` | `version` | `1` (`MYA1_PROTO_VERSION`) |
| `+0x06` | `u16` | `mode` | `0 = probe` / `1 = L1` / `2 = L0` |
| `+0x08` | `u32` | `status_flags` | `b0:DMA_READY` `b1:CP_P1` `b2:FRAME_OK` `b3:MOVIE` `b4:RT_AREA` `b5:RT_ACTIVE` `b6:AF_IN_FOCUS` `b7:S1_S2` `b8:DUP` `b9:H10_ARMED` |
| `+0x0C` | `u32` | `moni_seq` | `P1S3Header.latest.seq` |
| `+0x10` | `u64` | `capture_tick` | 2 MHz `CNTPCT` 硬件时间戳 |
| `+0x18` | `u16×4` | `width, height, stride, pixfmt` | 宽高、像素步幅（每行字节数 `stride * 2`）、`pixfmt = 1`（无填充/仅帧头）或 `2`（`116 B` 对齐填充后接 UYVY） |
| `+0x20` | `u32` | `data_bytes` | 紧随其后的像素载荷字节数（`DUP` 或 `probe` 时为 `0`） |
| `+0x24` | `u32×2` | `rt_gen, rt_stock_id` | CP 原厂实时跟踪代次与原厂目标 ID |
| `+0x2C` | `u16×4` | `rt_raw_x, rt_raw_y, rt_raw_w, rt_raw_h` | 原厂 STAPLE 跟踪框（`640×426` 参考系） |
| `+0x34` | `u16×3` | `af_r2_inj, af_hu_inj, rt_af_inj` | CP 累计注入计数低 16 位 |
| `+0x3A` | `u16` | `focus_info` | 低 8 位摄体检测，高 8 位对焦模式拨盘 |
| `+0x3C` | `u32` | `cam_orient` | 机身朝向 `0..3` |

### 2. `0x92F1` · `MYA1_SET_AF`（`Host → Cam`）

- **请求载荷**：固定 **64 字节 `MyA1AfProposal`**（`_Static_assert == 64`，`magic = 0x4131414D "MA1A"`，`version = 1`），携带目标框 `(x0,y0,x1,y1)`、中心 `(cx,cy)`、置信度、速度步长 `(step_x, step_y)`、参考分辨率与标志位（`ACTIVE` / `OVERRIDE` / `ALLOW_RT` / `ALLOW_WIDE`）。
- **无阻塞异步邮箱**：USB 回调将提议拷入 `g_af_mbox_req` 并以 `SYS_futex(FUTEX_WAKE_PRIV)` 唤醒 `uai_coord_thread`（耗时 `< 5 µs`），`0x92F1` 整体在 **`~1–2 ms`** 内返回，绝不阻塞 USB 帧流。
- **CP Page 1（`H8/H9`）与 Page 2（`H10`）协同**：
  - `uai_coord_thread` 唤醒后通过 `uai_turbo_publish_proposal()` 写入 CP Page 1 提议；
  - 在 `Tracking: Wide` 等实时跟踪区域模式下，通过 `uai_turbo_h10_step()` 协同 CP Page 2 `H10`：原厂 STAPLE 框位于外部 NPU 实测框内时自动撤防 `H10`（零抖动）；STAPLE 漂移出框或意外失锁（`rt_active == 0`）时触发 `H10` 重锚定/重新拉起。

---

## 四、文件变更清单

| 文件 | 变更类型 | 职责 |
| :--- | :---: | :--- |
| `src/unified/ap/unified_ptp_turbo.h` | 新增 | 协议结构体、常量及 `#if ENABLE_PTP_TURBO` 零开销桩声明 |
| `src/unified/ap/unified_ptp_turbo.c` | 新增 | `.got.plt` 指纹挂钩、`0x92F0`/`0x92F1` 回调、futex 异步邮箱、`A1PTPT.CFG` 持久化 |
| `src/unified/build.py` | 修改 | 传递 `-DENABLE_PTP_TURBO=1/0`，新增 `--no-ptp-turbo` 编译开关 |
| `src/unified/ap/native_menu_bridge.h` | 修改 | `#if ENABLE_PTP_TURBO` 下扩展第 14 行 `USB高速跟焦`（中/英/日 + `_Static_assert` 校验） |
| `src/unified/ap/settings_impl.h` | 修改 | `#if ENABLE_PTP_TURBO` 下接入 `EXT_PTP_TURBO` 读写校验 |
| `src/unified/ap/card.inc` | 修改 | `#if ENABLE_PTP_TURBO` 下导出只读 `ext_current_drive()` 供 `A1PTPT.CFG` 复用盘符判定 |
| `src/unified/ap/unified_bus.c` | 修改 | 拆分 `g_uipc_lock`/`g_bus_lock`、`#if ENABLE_PTP_TURBO` `ubus_dma_phys_to_phys()`、菜单第 14 行挂载与 `uptp_pref_idle()` |
| `src/unified/ap/unified_ai.c` | 修改 | `g_prop_lock` 互斥、`#if ENABLE_PTP_TURBO` `uai_turbo_*()` 写入入口与 `uai_coord_thread` 异步邮箱调度 |
| `src/unified/ap/unified_precap.c` | 修改 | 生命周期接入 `uptp_init/poll/on_suspend/on_resume/shutdown`，PC Remote 启用时保持 DMA 通道活跃 |
| `src/unified/ap/unified_shared.h` | 修改 | `#if ENABLE_PTP_TURBO` 声明 `ubus_dma_phys_to_phys()` |
| `docs/PTP-Turbo-Bridge.md` / `docs/en/PTP-Turbo-Bridge.md` | 新增 | 中英文独立技术与协议说明文档 |

---

## 五、编译与实机验证记录

### 1. 双模式自编译与 ELF64 审计

```bash
# 默认构建（含原生菜单「USB高速跟焦」开关，默认关闭）
python src/unified/build.py

# 纯原版 V2.60 构建（完全剥离 PTP Turbo 代码、菜单行与配置逻辑）
python src/unified/build.py --no-ptp-turbo
```

- **默认构建（`ENABLE_PTP_TURBO=1`）**：`[PASS]`，`731,192 B`（`< 1 MiB`），`RWX = 0`，`DT_NEEDED = ["libdl.so.2"]`，全部中/英/日 `_Static_assert` 通过。
- **纯原版构建（`--no-ptp-turbo`）**：`[PASS]`，`713,400 B`（`< 1 MiB`），`RWX = 0`，零 Turbo 符号或菜单行残留。

### 2. 实机验证（Sony ILCE-1 4.00 + OnePlus 13 USB 3.2）

- **取景吞吐**：`L0 640×426` UYVY（`600 KiB` 单 URB）实测 **`77.8 – 89.8 fps`**，`camDMA = 2.1 – 3.2 ms`，`0` 丢帧。
- **端到端跟焦延迟**（OnePlus 13 + YOLO26l 960 INT8，60 次移点中位数）：发令到相机确认 **`1.0 ms`**，解码及推理 **`6.0 ms`**，收帧到确认 **`13.0 ms`**。
- **原厂跟踪协同（`Tracking: Wide`）**：手机点按先发 `0xD2E4` 拉起机身 120 Hz STAPLE，实测 CP `H8/H9` RT 覆盖计数连续递增、CP `H10` 在漂移/失锁时按需重锚，松开 S1 与关闭菜单开关后提议即时归零。
