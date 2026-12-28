# 源码目录与交叉编译说明

[返回首页](../README.md) · [技术架构说明](../docs/Architecture.md)

本目录包含 `Sony-A1-Plugin` 全部原创 C 与汇编源码，按三层架构清晰组织：

```text
src/
├── stage1/                      # 第 1 层：CP UIPC v4 底座（3 扇区 OSPI NOR）
│   ├── cp_uipc_v4/
│   │   ├── hook.S               # ARM32 Thumb-2 ReceiverTaskFunc 入口桩
│   │   ├── patch_handler.c      # UIPC v4 白名单内存写入与缓存一致性维护
│   │   └── link.ld              # CP VA 0x00F41B64 链接脚本
│   ├── stage1_flash_launcher.c  # 3 扇区安全擦写 / 还原 / 自动回滚启动器
│   └── stage1_verify_live.c     # 只读 DMA/MMU 校验与 5 探针实时 UIPC 验真模块
├── nor-backup/                  # 可选只读 18 MiB OSPI NOR 备份工具
│   ├── cp_nor_backup_preflight.c
│   └── cp_nor_backup_launcher.c
├── cardload/                    # 第 2 层：单进程卡端自动加载器
│   ├── a1_card_loader.c         # /usr/tool/libefence.so（零 libc + FIPS 180-4 SHA-256）
│   └── a1_cardload_admin.c      # status / place / enable / uninstall 管理模块
├── precap/                      # 第 3 层（CP Page 0 引擎与纯预拍参考版源码）
│   ├── cp_precap/
│   │   ├── precap_abi.h         # AP <-> CP 共享控制块与 5 档窗口 ABI
│   │   ├── stubs.S              # CP 2 处 4 B bl 钩子跳板
│   │   ├── engine.c             # CP 30 fps 环形缓冲滚动 / 驱逐 / 提交引擎
│   │   └── link.ld              # CP VA 0x0010A000 链接脚本
│   └── ap_precap_live.c         # 纯预拍 + 视频眼部 AF 独立版参考源码（V1.69）
├── unified/                     # 第 3 层（V2.50 整合插件完整源码）
│   ├── ap/                      # AArch64 整合主控：预拍(三档触发+34语提示条)、8 行自动记忆菜单桥、NEON 提速 AI (r2_speed/)、FL2/FL3 机身适配(wake/choice/persist/rotation)、R21 控制(burst.h)、全时 DMF 同步
│   ├── cp_precap_awb/           # CP Page 0 扩展：预拍首保留帧 AWB 锁定修正（awb.S）
│   ├── cp_ai_p1/                # CP Page 1 (0x0010B000)：AI 候选注入与实时跟踪联动引擎
│   ├── cp_h10/                  # CP Page 2 (0x00113000)：H10 原生 STAPLE 重锚 + AF-S/AF-C 全时 DMF 引擎
│   ├── cp_fl23/                 # CP Page 3 (0x00114000)：原生 FL2 / FL3 创意外观引擎与横竖双套图标数据
│   └── cp_r21/                  # CP Page 4 (0x00118000)：R21 副厂镜头 AF-C 30 fps 引擎（@bblabu123 贡献：plan.c / r12.ld / r30.h）
└── hud-preview/                 # 早期 V1.69 离线 HUD 示意图生成器参考源码（电脑端）
    ├── precap_display.h         # 摘自 ap_precap_live.c 的 HUD 字形与布局逻辑
    └── preview.c                # 生成早期 V1.69 precap-*.svg 的独立命令行工具
```

---

## 编译工具链要求

本项目全部相机侧代码均采用零外部依赖的纯系统调用 / 独立链接方式，推荐使用 **[Zig 0.13+](https://ziglang.org/)** 内置的 `zig cc` 交叉编译：

- **CP 侧（ARM32 Thumb-2 Cortex-A9）**：`-target arm-freestanding-eabi -mcpu=cortex_a9 -mthumb -Os -mno-unaligned-access`
- **AP 侧（AArch64 Linux 共享库）**：`-target aarch64-linux-gnu -shared -fPIC -nostdlib -Os -Wl,-z,now`（常驻插件额外加 `-Wl,-z,nodelete`，避免卸载期间悬空线程）

### 关于 Stage 1 扇区头文件（`sector_blobs.h`）
为遵守版权规范，本仓库源码目录不包含索尼官方固件二进制。如需从源码重新编译 `stage1_flash_launcher.c`，请从您自己合法获取的索尼官方 **ILCE-1 4.00** 固件（`BODYDATA.DAT`）解包提取 `cpapp-b.bin` 与 `partinf.conf`，截取对应 3 个 4 KiB 扇区（`0x000000`、`0x317000`、`0xE39000`）并叠加编译出的 `uipc_v4.bin` 生成 `sector_blobs.h`，其原厂与补丁 MD5 须严格匹配 `firmware/manifest.json`。

### 早期 V1.69 HUD 示意图参考生成器
如需测试早期纯预拍版 HUD 渲染，可在仓库根目录运行：
```bash
zig cc -O1 src/hud-preview/preview.c -o preview.exe
./preview.exe
```
*(V2.50 整合版已改为直接使用原生 `MENU → 设置 → 扩展设置` 菜单，详见 `images/menu-extension-*.png`。)*
