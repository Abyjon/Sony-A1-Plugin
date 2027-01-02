# PC Remote USB 3.2 High-Speed AF Bridge (USB Turbo AF · `0x92F0 / 0x92F1`)

[Back to README](../README_EN.md) · [中文版](../PTP-Turbo-Bridge.md) · [Architecture](Architecture.md) · [Source Guide](../../src/README.md)

This module is a **pure-RAM, double opt-in (compile-time + runtime)** extension for **Sony ILCE-1 (Gen-1 α1, Official Firmware 4.00)** that bridges the camera's internal `H_MONI` live-view stream and CP `120 Hz` AF/tracking engine over **PC Remote (USB 3.2)** to external compute clients (such as the mobile NPU companion app [MyA1](https://github.com/WuNein/SonyPTP4APK)).

---

## 1. Design Principles & Zero-Intrusion Isolation

1. **Zero Extra Flash Writes**: Runs 100% in RAM inside `A1PLUGIN.SO`. Makes zero changes to the Stage 1 OSPI NOR base, zero changes to the 5 CP pages, and zero modifications to `/usr`.
2. **Compile-Time Exclusion (`ENABLE_PTP_TURBO`)**:
   - Building with `python src/unified/build.py --no-ptp-turbo` compiles with `-DENABLE_PTP_TURBO=0`, excluding `unified_ptp_turbo.c`, `ext_current_drive()`, `ubus_dma_phys_to_phys()`, `uai_turbo_*()`, and the 14th menu row completely.
3. **Runtime Opt-In (Default OFF, Hot Toggle Without Reboot)**:
   - Adds **`USB Turbo AF`** (`USB高速跟焦` / `USB高速AF`) at the bottom of `MENU → Setup → Extension`, defaulting to **`Off`**.
   - When `Off`, `libInfraRemote.so` is never hooked and stock PC Remote / plugin behavior is completely untouched.
   - Toggling **`On`** hooks immediately; toggling **`Off`** clears CP proposals, disarms H10, and restores `.got.plt` slots and the original `op_table` without rebooting.
4. **Isolated Persistence (`A1PTPT.CFG`, Never Touches `A1EX5A/B.CFG`)**:
   - Persists only a standalone 16-byte CRC32-protected file **`A1PTPT.CFG`** (`magic = 0x54505450 "PTPT"`, `version = 1`, `enabled ∈ {0,1}`) via atomic `A1PTPT.TMP` write + `Fsys_Flush` + `Fsys_Close` + `Fsys_Rename`, leaving the stock 68-byte `A1EX5A/B.CFG` format 100% untouched.

---

## 2. Pure-RAM Hook & Safety Audit

Implementation: [`src/unified/ap/unified_ptp_turbo.c`](../../src/unified/ap/unified_ptp_turbo.c) and [`src/unified/ap/unified_ptp_turbo.h`](../../src/unified/ap/unified_ptp_turbo.h).

### 1. ILCE-1 4.00 `libInfraRemote.so` Fingerprinting & `.got.plt` Slots

Before writing any RAM address, the base of `libInfraRemote.so` is resolved via `dlsym` + `dladdr` (fallback: `/proc/self/maps` matching the first `r-xp 00000000` mapping) and verified against four exact prologue instruction fingerprints:

| Symbol / Slot | RVA | Fingerprint / Role |
| :--- | :---: | :--- |
| `MrpwOperationsManager::Get()` | `0x000E6540` | `0xA9BA7BFD` (`stp x29, x30, [sp, #-0x60]!`), `0x910003FD` (`mov x29, sp`) |
| `MtpRemotePcWorker::RegisterPtpInfo()` | `0x000AA1EC` | `0xA9BE7BFD` (`stp x29, x30, [sp, #-0x20]!`) |
| `MtpRemotePcWorker::UnregisterPtpInfo()` | `0x000AA224` | `0xA9BE7BFD` (`stp x29, x30, [sp, #-0x20]!`) |
| `MtpRemotePcWorker::s_workerInfo` | `0x001551C8` | Active `PTPW_INFO*` (`+0x28` = live `op_table`, used for hot enable/disable) |
| `.got.plt` slot `MrpwOperationsManager::Get` | `0x00154420` | Writable `.got.plt (0x150FE8..0x154980)` outside `GNU_RELRO`; `.text` untouched |
| `.got.plt` slot `MtpRemotePcWorker::UnregisterPtpInfo` | `0x001531D8` | Same; immediately clears client lease & CP proposals on PC Remote disconnect |

- `A1PLUGIN.SO` preserves **`RWX = 0`**, zero heap allocations, zero libc dependencies, and `DT_NEEDED = ["libdl.so.2"]`.

### 2. Lock Ordering & DMA/UIPC Decoupling

- **`unified_bus.c`**: Separates `g_uipc_lock` from `g_bus_lock` with strict lock order **`uipc_lock → bus_lock`** so zero-copy `H_MONI` `sen_dma_transfer` never stalls behind UIPC status polls.
- **`unified_ai.c`**: Adds `g_prop_lock` around CP Page 1 / Page 2 proposal writers (global lock order **`prop_lock → uipc_lock → bus_lock`**).
- **Exclusive Lease & Suspend Safety**: External clients hold a `2.0 s` lease (`TURBO_CLIENT_HOLD_NS`). On timeout, USB disconnect, MSC switch, or Suspend-to-RAM, CP proposals are cleared, H10 is disarmed, and control returns to stock/on-camera AI.

---

## 3. Custom PTP Wire Protocol (`0x92F0 / 0x92F1`)

- **`0x92F0` (`MYA1_GET_HMONI`, `Cam → Host`)**:
  - `params[0]`: low 8 bits = mode (`0 = 64 B probe`, `1 = L1 320×213 UYVY`, `2 = L0 640×426 UYVY`); `0x0100` (`MYA1_GET_FL_SKIP_DUP`) returns a 64 B header-only reply with `MYA1_SF_DUP (1<<8)` when `moni_seq == params[1]`.
  - `params[2..4]` (optional): when `num_params >= 5` and `(params[4] & MYA1_AF_FL_ACTIVE) != 0`, piggybacks external AF coordinates (`params[2]`), measured box size (`params[3]`), and flags/step/track ID (`params[4]`) with zero extra USB round-trip.
  - Payload: 64-byte **`MyA1FrameHdr`** (`magic = 0x5431414D "MA1T"`, `version = 1`), padded to 116 B (`pixfmt = 2`, 128 B total with 12 B PTP data header for 64-byte-aligned zero-copy `sen_dma_transfer`) followed by UYVY pixels.
- **`0x92F1` (`MYA1_SET_AF`, `Host → Cam`)**:
  - Payload: 64-byte **`MyA1AfProposal`** (`magic = 0x4131414D "MA1A"`, `version = 1`).
  - Posted into an async mailbox and wakes `uai_coord_thread` via `SYS_futex(FUTEX_WAKE_PRIV)` (`< 5 µs`), so `0x92F1` returns in `~1–2 ms` without stalling USB reads.
  - Feeds CP Page 1 (`H8/H9`) and CP Page 2 (`H10`) drift re-anchor / lost-rescue when operating in `Tracking: Wide`.

---

## 4. Build & Hardware Verification

```bash
# Default build (includes optional "USB Turbo AF" menu row, OFF by default)
python src/unified/build.py

# Stock V2.60 build (zero PTP Turbo code, menu row, or config logic)
python src/unified/build.py --no-ptp-turbo
```

- **Default build (`ENABLE_PTP_TURBO=1`)**: `[PASS]`, `731,192 B`, `RWX = 0`, `DT_NEEDED = ["libdl.so.2"]`, all zh/en/ja `_Static_assert` checks pass.
- **Stock build (`--no-ptp-turbo`)**: `[PASS]`, `713,400 B`, `RWX = 0`.
- **Real ILCE-1 4.00 + OnePlus 13 USB 3.2**: `77.8 – 89.8 fps` (`L0 640×426`, `600 KiB` single URB, `camDMA 2.1–3.2 ms`, `0` drops); `0x92F1`/piggyback AF command-to-ack median **`1.0 ms`**, full frame-to-AF-ack median **`13.0 ms`**; live `Tracking: Wide` CP `H8/H9` + `H10` verified.
