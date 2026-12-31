# Technical Architecture & Safety Design

[Home](../../README_EN.md) · [中文版](../Architecture.md) · [Install Guide](Install-Guide.md) · [Source Guide](../../src/README.md)

This project uses a **3-layer decoupled architecture** that minimizes persistent flash writes to the theoretical minimum while keeping all feature logic strictly in **volatile RAM + memory card storage**.

```text
┌─────────────────────────────────────────────────────────────────────────┐
│  Layer 3 · Memory Card All-in-One Plugin (A1PLUGIN.SO 712 KB, RAM)      │
│    • AP (AArch64 / im.elf): Pre-Capture state machine (3-way trigger +  │
│      34-language HUD banner), native menu GOT bridge (13 rows saved to  │
│      A1EX5A/B.CFG), NEON multi-model AI & rotation, Spot/Zone 2x L0     │
│      ROI, RT Assist, FL2/FL3 34-language UI/Fn/playback & dual Bank 2   │
│      icon views, R21 all-format 3rd-party burst, BULB timer (2–900 s),  │
│      custom electronic shutter sound, burst-group loop, Movie Eye AF    │
│    • CP (ARM32 Thumb-2, 5 RAM-only pages):                              │
│      - Page 0 (0x0010A000, 3,976+116 B): Pre-Capture + AWB + BULB stub  │
│      - Page 1 (0x0010B000, 4,096 B): AI injection & tracking (11 hooks) │
│      - Page 2 (0x00113000, 3,610+284 B): H10 + Full-Time DMF + focus    │
│      - Page 3 (0x00114000, 1,156 B): FL2 / FL3 Photo & Movie color      │
│      - Page 4 (0x00118000, 4,096 B): R21 all-format burst (@bblabu123)  │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ Verified via SHA-256 on cold boot
┌───────────────────────────────────▼─────────────────────────────────────┐
│  Layer 2 · Single-Process Card Auto-Loader (/usr/tool/libefence.so)     │
│    • Uses stock bootin.elf /setting/mode/{dmode=3p, preload=...}        │
│    • 0 bytes modified in stock binaries; never touches /etc/ld.so.preload│
│    • Scoped strictly to /usr/bin/im.elf; dual-slot scan + FIPS SHA-256  │
│    • Stages to tmpfs -> dlopen -> immediate unlink (zero card lock)     │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ AP -> CP UIPC v4 (0x90030001, cmd 0x7E)
┌───────────────────────────────────▼─────────────────────────────────────┐
│  Layer 1 · Stage 1 CP UIPC v4 Base (Only 3 × 4 KiB OSPI NOR Sectors)    │
│    • S1 (NOR 0x00200000, +0x4EC): 1 B  (0x0D -> 0x0F, .rodata XN=0)     │
│    • S2 (NOR 0x00517000, +0x000): 4 B  (ReceiverTaskFunc b.w hook)      │
│    • S3 (NOR 0x01039000, +0xB64): 844 B (UIPC v4 RAM patch handler)     │
└─────────────────────────────────────────────────────────────────────────┘
```

---

## 1. Stage 1 CP UIPC v4 Base (3 NOR Sectors)

Sony α1 pairs an **AP (Cortex-A35 Linux, AArch64)** with a **CP (Cortex-A9 RTOS, ARM32)**. High-speed burst frame allocation, shutter scheduling, color pipelines, and focus-ring control run on CP.

### Exact Flash Modification Table (3 × 4 KiB Sectors, Zero Cross-Sector Writes)

| Sector | NOR Offset (Index) | CP Virtual Address | Exact Change | Stock 4.00 MD5 | Patched MD5 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **S1** | `0x00200000` (`0x200`) | `0x001084EC` | **1 B**: `0x0D → 0x0F` (clears `.rodata` XN bit only; remains read-only) | `260d135bda931b1b42c08115648000c0` | `0d9afe2f877d928345bb40378a33ba04` |
| **S2** | `0x00517000` (`0x517`) | `0x0041F000` | **4 B**: `18b10528 → 22f3b09d` (`b.w #0x00f41b64`) | `4495cfb11496ec073bef2f10ed8b2963` | `e092220d340d921b73ae2f4f8599e578` |
| **S3** | `0x01039000` (`0x1039`) | `0x00F41B64` | **844 B**: UIPC v4 handler in zero-filled `.rodata` tail | `80f09313e4ae66dedb53236c40d0aa08` | `f203c6eb2fc6070f3024ce3997a90224` |

### Built-In Safety Guardrails
- **Bit-exact for all 255 stock commands**: Every UIPC command except custom `0x7E` preserves exact registers, NZCV flags, and branch targets.
- **Address allowlist & self-protection**: UIPC v4 permits writes only inside allowlisted CP regions (`BOOT_GAP 0x0010a000..0x00128000`, `EXEC_MAP`, `DATA_MAP`, `BSS_MAP`, `L2_MB1`), rejecting writes to guard page `0x010c0000` or its own code range `0x00f41b64..0x00f41f40`.
- **Safe write order & automatic rollback**:
  - Install order: `S3 (dormant code) → S1 (XN=0) → S2 (hook last)`. Any failure reloads clean `udtrcp.bin` and rolls back in reverse order.
  - Restore order: `S2 (unhook) → S1 (restore XN=1) → S3 (zero)`.
  - Every erase verifies `4 KiB 0xFF`, every write verifies full-sector MD5 readback, and completion invokes stock `ud_wbi_drop.elf` + double `sync` before turning off the LED.

---

## 2. Single-Process Card Auto-Loader (`libefence.so`)

- Reuses Sony's native `/usr/bin/bootin.elf` `3p` preload mechanism:
  - `/setting/mode/dmode` = `3p\n` (3 B)
  - `/setting/mode/preload` = `/usr/tool/libefence.so` (22 B)
- `bootin.elf` applies `LD_PRELOAD` exclusively to `/usr/bin/im.elf` and clears it immediately — **`/etc/ld.so.preload` is never touched**, leaving the kernel, `init`, BusyBox, and services completely untouched.
- `libefence.so` (`7,880 B`, freestanding, zero RWX segments, imports only `dlopen`/`dlsym`) runs one background loader thread:
  1. Verifies `/proc/self/cmdline == "/usr/bin/im.elf"`; exits in microseconds for any other process.
  2. Waits for card mount and checks all mounted slots for `A1PLUGIN.OFF` (or legacy `PRECAP.OFF`) first — aborts immediately if present.
  3. Reads `A1PLUGIN.SHA` and `A1PLUGIN.SO` (up to `1 MiB`), validating ELF64 AArch64 headers and built-in FIPS 180-4 SHA-256.
  4. Writes `/tmp_wbshd/a1-cardload.flag` (enabling clean USB transfer yield), stages the payload to `/tmp_wbshd/a1-card-payload.so`, calls `dlopen`, and immediately `unlink`s the temp file without holding any card file handle.

---

## 3. V2.60 All-in-One Plugin (`A1PLUGIN.SO` + `A1MODELS/`)

- **Zero flash writes**: Runs entirely in volatile RAM, loading five isolated CP code pages via Stage 1 UIPC v4:
  - **`CP Page 0` (`0x0010A000`, `3,976 B` + tail `button.bin` `116 B`)**: 30 fps all-format Pre-Capture ring engine (3-way trigger + Shutter AWB Lock fix) plus the BULB timer physical shutter-edge stub at `0x003CFC80`.
  - **`CP Page 1` (`0x0010B000`, `4,096 B`)**: AI subject bbox/point injection, live-view capture, and Real-Time Tracking coordination.
  - **`CP Page 2` (`0x00113000`, `3,610 B` + tail `focus.bin` `284 B`)**: `H10` native STAPLE re-anchor, `AF-S / AF-C` Full-Time DMF (`FD4` 30-tick anti-bump deadzone), plus the `focus.S` stub at `0x009D3110` preserving `AF-ON` ownership during Pre-Capture and coordinating 2s self-timer BULB.
  - **`CP Page 3` (`0x00114000..0x00117FFF`, `1,156 B`)**: Native `FL2` / `FL3` Creative Look color & EXIF engine (34 languages, dual landscape/portrait Bank 2 read-only icon views, wake recovery, and dual-slot `A1FL23A/B.CFG` persistence; zero `/usr` writes).
  - **`CP Page 4` (`0x00118000` + control block `0x00119000`, `4,096 B`)**: R21 3rd-party lens burst unlock engine (contributed by [@bblabu123](https://github.com/bblabu123), preserving real lens protocol and hardware deadlines, expanded to all 5 still formats with wake recovery).
- **AP-side additions**: In-camera 2–900 s BULB timer, 4-slot custom electronic shutter sound (full single-shot playback, ~31 ms burst attack, 20/30 fps trailing tail attempt, plugin-card-first lookup), and burst-group playback loop.
- **RAM-only Native Menu GOT Bridge**: After read-only dictionary and instruction-fingerprint verification, redirects GOT pointers to embed the 13-row / 113-option `Extension` menu inside Sony's native `Setup` tree (zero `.text` / `.uxc` writes; auto-persists to `A1EX5A/B.CFG`; cold-booting without the card restores stock menus automatically).
- **Suspend-to-RAM & USB Yield**: Hooks power-off and USB connection events to cleanly unhook and zero all CP pages in reverse order before suspend, then automatically reinstalls and restores state on wake or USB unplug.
- **Movie Eye AF**: Keeps Sony's native Human/Animal/Bird subject-detection state synchronized in RAM across Movie standby, recording, and sleep/wake cycles.
