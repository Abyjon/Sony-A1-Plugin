# 声明、风险提示与第三方致谢（NOTICE）

## 1. 非官方声明与免责条款
- 本项目为独立开源社区研究项目，**与 Sony Corporation（索尼公司）无任何关联，亦未获得任何官方认可或技术支持**。
- 文中提及的 Sony、α1、ILCE-1、CFexpress 等名称与商标均归其各自所有者所有，仅用于说明适用机型与存储介质。
- 本项目按“现状（AS IS）”提供，不附带任何明示或暗示的担保。请严格核对机身型号（**第一代 ILCE-1**）与官方固件版本（**4.00**），在电量充足、备份完成且充分了解操作风险的前提下使用。因操作不当、供电中断或硬件差异导致的任何设备损坏或数据丢失，风险由使用者自行承担。

## 2. 预编译固件模块与源码透明说明
- `src/` 目录完整公开本项目全部原创 C、ARM32/AArch64 汇编及 Python 源码。
- `firmware/` 目录提供已针对 ILCE-1 4.00 离线双模式验证及实机验证的预编译辅助模块，所有文件均在 `firmware/manifest.json` 中记录精确字节长度与 SHA-256 摘要，安装工具在上传前强制校验哈希。
- 为避免分发索尼专有固件镜像，本仓库不包含索尼官方 `BODYDATA.DAT`、`cpapp-b.bin` 或任何完整闪存转储；如需自行从源码重新编译 Stage 1 刷写器，请使用您自己合法获取的索尼官方 ILCE-1 4.00 固件提取对应扇区（详见 [src/README.md](src/README.md)）。

## 3. 社区贡献者与第三方开源致谢
- **[@bblabu123](https://github.com/bblabu123)**（GPL-3.0）：贡献 `V2.50` 起集成的 **R21 副厂镜头连拍解锁核心引擎**（`src/unified/cp_r21/`：`plan.c`、`r12.ld`、`r30.h`）。
- **[@madcat129](https://github.com/madcat129)**（GPL-3.0）：贡献实验性 **macOS 安装启动器与 libusb 适配层**（`A1-Tool.command`、`mac/`）。
- **[Dragoonegg/Sony-A1-Shutter-Sound](https://github.com/Dragoonegg/Sony-A1-Shutter-Sound)**：自定义电子快门声音功能的音效接口调研参考了该项目的公开说明，本项目代码为独立实现。
- **[Pilot](https://github.com/Himpq/Pilot)**（[@Himpq](https://github.com/Himpq)，GPL-3.0）：`src/stage1/cp_uipc_v4/` 中的 **UIPC v4 运行期 CP 内存修补协议**源自 Pilot 项目，在此适配至初代 ILCE-1 4.00。
- **[Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)**（MIT License）：`tools/vendor/pmca/` 复用其固定提交版本的索尼 USB 服务通道协议实现。
- **[PyUSB](https://github.com/pyusb/pyusb)**（BSD-3-Clause）与 **[libusb / libusb-package](https://libusb.info/)**（LGPL-2.1）：提供跨平台 USB 底层传输支持。
- **[PyCryptodomex](https://www.pycryptodome.org/)**（BSD-2-Clause / Public Domain）：用于索尼 USB 服务认证加密握手。
- **[Zig](https://ziglang.org/)**（MIT）：提供 ARM32 Cortex-A9 与 AArch64 Linux 交叉编译工具链支持。
