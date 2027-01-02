# Sony α1 (ILCE-1) Plugin · V2.60

[中文文档](README.md) · [Install Guide](docs/en/Install-Guide.md) · [Usage Guide](docs/en/Usage-Guide.md) · [Uninstall & Restore](docs/en/Uninstall-Guide.md) · [Troubleshooting](docs/en/Troubleshooting.md) · [Architecture](docs/en/Architecture.md) · [☕ Support (Ko-fi)](#support)

A RAM-resident expansion plugin for the **original Sony α1 (ILCE-1 Gen-1, official firmware 4.00)**, adding 30 fps Pre-Capture, on-camera AI Subject Recognition, native FL2 / FL3 Creative Looks, 3rd-party lens burst unlock, an in-camera BULB timer (2–900 s), custom electronic shutter sounds, burst-group playback loop, histogram-page digital level, AF-S / AF-C Full-Time DMF, Movie Animal/Bird Eye AF, and a native `MENU → Setup → Extension` menu — with card auto-loading, Suspend-to-RAM survival, normal USB transfer, and stock 4.00 restore tools.

> **⚠️ Compatibility & Disclaimer**
> - **Strictly for Sony ILCE-1 (Gen-1) Official Firmware 4.00 ONLY.** Not compatible with α1 II (ILCE-1M2), other Sony models, or other firmware versions. Every USB tool verifies the camera's exact `DeviceInfo.xml` SHA-256 before performing any operation and aborts on mismatch.
> - **Unofficial open-source project.** First-time setup on a stock 4.00 camera performs one-time persistent writes (3 CP OSPI NOR sectors + `/usr/tool/libefence.so` single-process loader). Flashing camera storage carries inherent risk; proceed at your own responsibility.
> - **Stage 1 `FAIL_IM_ELF_ALIVE` tip**: When running `install-stage1` or `restore-stage1`, **leave both card slots empty (or single card)** and set **`USB Connection Mode = Mass Storage`**. If `FAIL_IM_ELF_ALIVE` occurs (fail-closed, zero NOR writes), remove both cards, turn **Airplane Mode ON**, turn **`USB Power Supply` OFF**, cold-boot, and retry.

---

## ✨ Key Features

### 1. 3rd-Party Lens Burst Unlock (All 5 Still Formats)
Integrates the **R21** 3rd-party burst engine contributed by [@bblabu123](https://github.com/bblabu123) (`CP Page 4 @ 0x00118000` + control block `0x00119000`), expanded in V2.60 to all 5 still image formats with sleep/wake recovery:
- **No lens protocol spoofing**: Preserves real 3rd-party sync communication and downstream hardware timing deadlines under **Electronic Shutter + `Hi+` + `AF-C`** — targeting up to **30 fps** for JPEG / HEIF / Compressed RAW, and up to **20 fps** for Lossless Compressed RAW (L/M/S) and Uncompressed RAW.
- **Dedicated manual toggle (`3rd-party Burst Unlock`, default `On`)**: Switching it `Off` immediately stops requests and stays disabled across lens swaps, focus mode changes, and sleep/wake cycles. *(Actual burst fps and AF tracking still depend on the lens motor, settings, buffer, and memory card.)*

### 2. In-Camera BULB Timer (2–900 s)
New in V2.60 — uses the camera's own shutter button (no custom C button occupied):
- **Active conditions**: **M mode + Mechanical Shutter + Single or Self-Timer Single + BULB**, enabled via `BULB Timer`, `BULB Minutes` (`00..15`), and `BULB Seconds` (`00..59`; valid range `2..900 s`, default preset `900 s` on a fresh card).
- **Operation**: Full-press to start timed exposure with a bottom-left countdown (`B mm:ss`); full-press again anytime to end early. Supports 2s self-timer single shot (keeps short focus hold in DMF; starts directly in MF).

### 3. Custom Electronic Shutter Sound (4 Slots)
New in V2.60 — select `Original` or one of 4 WAV slots (`A1CLICK.WAV` / `A1CLICK2.WAV` / `A1CLICK3.WAV` / `A1CLICK4.WAV`, default `Original`) under `Shutter Sound`:
- **Audio format**: Mono, 24 kHz, signed 16-bit PCM WAV up to `49,600` samples (~`2.067 s`, file limit `128 KiB`). Single shot plays full length; continuous bursts use the ~`31 ms` attack, and 20/30 fps electronic bursts (including `Hi+`) try to append the remaining tail on shutter release.
- **Dual-card lookup**: Checks the root directory of the card that loaded the plugin first, falling back to the other card only if the file cannot be opened (or Slot B → Slot A if the boot-drive record is unavailable).
- **Audio prep tools**: Includes the offline browser studio at [`tools/click-studio/A1Click.html`](tools/click-studio/A1Click.html) (also packaged in **`release/A1-Click-Studio-v4.zip`** with 4 sample WAVs; no Python needed) and the CLI converter [`tools/click.py`](tools/click.py).

### 4. Loop in Group (Playback)
New in V2.60 — **`Loop in Group`** (default `On`) at the bottom of `Extension`: wraps first ↔ last on single-step navigation inside expanded burst groups.

### 5. Histogram-Page Digital Level
Adds **`Histogram Level`** (default `Off`) to the Extension menu: when set to `On`, the histogram page also shows the stock **digital level gauge** (the same dial as the dedicated Level page), centred in both landscape and portrait without touching the live view or histogram; setting it back to `Off` restores stock behaviour immediately. The switch auto-saves with `A1EX5A/B.CFG`.

- Only the firmware widget-visibility table is redirected (no `.text` writes) and the gauge's 26 px visual offset is compensated; on an unexpected `appFw.so` the patch fails closed and leaves stock behaviour intact.

### 6. Native `FL2` / `FL3` Creative Looks
Integrates directly into Sony's native **`MENU → Exposure/Color → Color/Tone → Creative Look`**, **`Fn` quick menu**, and **standby dials** (`VV2 ↔ FL ↔ FL2 ↔ FL3 ↔ IN`, preserving all 10 stock looks and 6 custom slots):
- **Photo & Movie support**: Independent 8-parameter tuning, proper RAW/JPEG Creative Look EXIF (`FL2 / 22`, `FL3 / 23`), and playback look badges.
- **Multi-language & orientation support**: Supports all 34 ILCE-1 4.00 system languages with portrait short-name fallbacks and dual landscape/portrait icon views.
- **Persistence**: Saves settings to `A1FL23A.CFG` / `A1FL23B.CFG` on the card root (keep them when upgrading).

### 7. Native Camera Menu (14 Rows / 115 Options)
All 14 settings live inside Sony's native **`MENU → Setup → Extension`** menu (Group `13 Extension`, below `12 Setup Option`) and **auto-save to `A1EX5A.CFG` / `A1EX5B.CFG` on the card root** across battery-pull cold boots (automatically migrating older `A1EX2A/B.CFG` settings on upgrade). Simplified Chinese, Japanese, and readable English fallback are supported:

![ILCE-1 4.00 Setup → Extension in QEMU (English)](images/menu-extension-en.png)

*Early native menu preview (V2.60 displays all 14 rows below in order).*

- **Pre-Capture** (`Off` / `0.1s` / `0.3s` / `0.5s` / `0.7s` / `1.0s`, default `Off` with `0.5s` preset)
- **Pre-Cap Trigger** (`Half-press` / `AF-On Button` / `Both`, default `Both` — set camera `AF w/ Shutter = Off` when using `AF-On Button` only)
- **Subject AI** (`Off` / `On`, default `On` when `A1MODELS/` is present)
- **Subject** (`Auto` / `Camera` / `Bird` / `Human` / `Animal` / `Insect` / `Plane` / `Car` / `Train`, default `Auto`)
- **AI Speed** (`Normal` / `Hi-Res` — `Hi-Res` 256×160 appears on the 6 single-class V6 specialists)
- **RT Assist** (`Native` / `Experimental`, default `Experimental`)
- **Full-Time DMF** (`Off` / `On`, default `On`)
- **3rd-party Burst Unlock** (`Off` / `On`, default `On` — all 5 still formats + wake recovery)
- **BULB Timer** (`Off` / `On`, default `Off`)
- **BULB Minutes** (`00 min` .. `15 min`, default `15 min`)
- **BULB Seconds** (`00 s` .. `59 s`, default `00 s`; valid total `2–900 s`)
- **Shutter Sound** (`Original` / `A1CLICK.WAV` / `A1CLICK2.WAV` / `A1CLICK3.WAV` / `A1CLICK4.WAV`, default `Original`)
- **Loop in Group** (`Off` / `On`, default `On`)
- **Histogram Level** (`Off` / `On`, default `Off`) — shows the stock digital level on the histogram page, centred in both orientations

### 8. 30 fps Still Pre-Capture
- **Half-press or logical `AF-ON` to roll buffer, full-press to commit, release to cancel with zero card writes.**
- **3-way trigger mode (`Pre-Cap Trigger`)**: Choose `Half-press`, `AF-On Button`, or `Both` (default); preserves `AF-ON` focus ownership when `AF w/ Shutter = Off`.
- **Shutter AWB Lock fix**: Fixes the purple cast / zero-WB metadata issue (#5) when `Shutter AWB Lock` is active and Pre-Capture discards frame 0 before development.
- **All 5 formats**: `RAW`, `RAW+JPEG`, `RAW+HEIF`, `JPEG`, `HEIF`.
- **One-button C-key toggle & localized HUD banner**: The first unassigned custom button in **`C3 → C1 → C2 → C4`** order toggles Pre-Capture ON/OFF with a left-aligned localized status banner (33 languages + English fallback) and saves the choice.

### 9. On-Camera AI Subject Recognition
- **Bit-exact NEON engine speedup**: Hand-tuned reverse-packed NEON convolution, sparse scan, and lossless NEON nearest-neighbor sampler cut real-camera Cortex-A35 median inference time by **`36%–40%`** (`~66.9 ms / ~15 Hz` median, `45.95 ms / 21.8 Hz` peak) with zero changes to model weights or outputs.
- **19 compact core models (`card-files/A1MODELS/`, 18.25 MiB total, identical to V2.00)**: Multi-class `Auto` (`A1YOLO2.BIN`) plus 6 dedicated V6 specialists (`Bird`, `Human`, `Animal`, `Insect`, `Plane`, `Car`) with local `L0` eye/head refinement.
- **Portrait & Camera Rotation (`0° / 90° / 180° / 270°`)**: Reads hardware display orientation unconditionally, runs lossless 1:1 sliding-window rotation inference, un-rotates coordinates transparently to sensor space, and adapts `480×640` portrait HUD drawing.
- **Spot / Zone `2×` HD ROI**: Uses centered `2×` `L0` crops and ROI filtering when using Spot/Zone/Center/Custom focus areas, automatically unlocking full-frame tracking once Real-Time Tracking locks on.
- *(Note: Steady half-press tracking is live-verified; high-speed `S2` burst card writes can still cause occasional tracking-box flicker and remain under active optimization.)*

#### Active Models by `Subject` × `AI Speed` Combination

| Subject | AI Speed | Stage-1 Primary Model | Input Resolution | Local Refiner / Verifier (`A1MODELS/`) | Notes |
| :--- | :--- | :--- | :---: | :--- | :--- |
| **Auto** *(default)* | `Normal` only | `A1YOLO2.BIN` | `192×128` | None | 6-class simultaneous detection (Bird/Animal/Human/Plane/Car/Train; excludes Insect); `Hi-Res` hidden |
| **Camera** | `Normal` only | Follows stock subject: `BIRD_V6.BIN` / `ANIMAL_V6.BIN` / `HUMAN_V6.BIN` | `192×128` | Matching `*_L0_V6.BIN` + `*_L0_FAST7.BIN` | Tracks Sony's native `Face/Eye Subject` (Bird/Animal/Human); `Hi-Res` hidden |
| **Bird** | `Normal` / `Hi-Res` | `BIRD_V6.BIN` | `192×128` / `256×160` | `BIRD_L0_V6.BIN` + `BIRD_L0_FAST7.BIN` | Same V6 specialist weights run at selected resolution + local bird eye/head refinement |
| **Human** | `Normal` / `Hi-Res` | `HUMAN_V6.BIN` | `192×128` / `256×160` | `HUMAN_L0_V6.BIN` + `HUMAN_L0_FAST7.BIN` | Dedicated specialist + local eye/head refinement |
| **Animal** | `Normal` / `Hi-Res` | `ANIMAL_V6.BIN` | `192×128` / `256×160` | `ANIMAL_L0_V6.BIN` + `ANIMAL_L0_FAST7.BIN` | Dedicated specialist + local animal eye/head refinement |
| **Insect** | `Normal` / `Hi-Res` | `INSECT_V6.BIN` | `192×128` / `256×160` | `INSECT_L0_V6.BIN` + `INSECT_L0_FAST7.BIN` | Only mode that detects insects (`Auto` does not include Insect) |
| **Plane** | `Normal` / `Hi-Res` | `PLANE_V6.BIN` | `192×128` / `256×160` | `PLANE_L0_V6.BIN` + `PLANE_L0_FAST7.BIN` | Dedicated specialist + local nose/cockpit refinement |
| **Car** | `Normal` / `Hi-Res` | `CAR_V6.BIN` | `192×128` / `256×160` | `CAR_L0_V6.BIN` + `CAR_L0_FAST7.BIN` | Dedicated specialist + local front/helmet refinement |
| **Train** | `Normal` only | `A1YOLO2.BIN` (masked to Train) | `192×128` | None | Reuses resident multi-class model (0 ms switch); no V6 specialist so `Hi-Res` is hidden |

#### Overview of the 19 Core Models
All models run on the custom 3-thread Cortex-A35 NEON INT8 engine:
- **`A1YOLO2.BIN` (1 file · `2.58 MiB`)**: Full-structure **stock YOLO11n** (C3k2 / SPPF / PAN-FPN / C2PSA / 3-scale Detect + 16-bin DFL, 156 layers, `194.51 MMAC`) exported via INT8 PTQ without pruning or retraining; powers `Auto` (6 classes, excluding Insect) and `Train`.
- **`*_V6.BIN` (6 files · `2.38 MiB` each)**: Single-class **YOLO11n-derived INT8 specialists** (159 layers, `189.36 MMAC` at `192×128`) trained with YOLO11l distillation, hard-negative mining, and long-range curriculum learning, adding a P3 part/eye head; each file runs at either `Normal (192×128)` or `Hi-Res (256×160)`. `INSECT_V6.BIN` is the only model supporting insects.
- **`*_L0_V6.BIN` (6 files · `45 KB` each)**: Ultra-compact **14-layer INT8 local part/eye refiners** (`12.46 MMAC`, `96×96` crop from `L0`) refining head/eye (`Bird`/`Human`/`Animal`), head (`Insect`), nose/cockpit (`Plane`), or windshield/front (`Car`).
- **`*_L0_FAST7.BIN` (6 files · `195 KB` each)**: Fast **16-layer INT8 single-window local verifiers** (`15.11 MMAC`, `96×96` crop around the previous box, center head without DFL/eye output), an order of magnitude lighter than full-frame detection for post-lock verification and distant-subject re-checks.

### 10. AF-S / AF-C Full-Time DMF
- **AF-C**: Turning the focus ring clears the green box and pauses AF, then resumes AF `~0.50 s` after stopping.
- **AF-S**: Works both idle and after focus lock (clears green box and holds manual focus until S1 release).
- **Anti-bump entry deadzone**: Masks subtle `< 30 tick` (`~15°`) accidental touches before downstream AF handlers react, then gives direct `±1` stepping once engaged.

### 11. Movie Animal / Bird Eye AF & Card Auto-Load
- Unlocks Movie Animal and Bird Eye AF directly in Sony's native `Face/Eye Subject` menu.
- **Upgrade without re-flashing**: Users who already installed Stage 1 + Card Auto-Loader (`v1.00–v2.50`) only need to update the memory card (`install-card`, or `--plugin-only` if upgrading from `v2.00–v2.50`) and perform one battery-pull cold boot.

---

## 🚀 Quick Start (From Stock ILCE-1 4.00)

### 1. Install PC Dependencies
```bash
pip install -r requirements.txt
```
Set camera to **`MENU → Setup → USB → USB Connection Mode → Mass Storage`**.  
On Windows, use [Zadig](https://zadig.akeo.ie/) (`Options → List All Devices`) to bind **WinUSB** to the Sony camera USB interface and to **`054C:0336`** (or double-click **`A1-Tool.bat`**).  
On macOS (**Experimental**, contributed by [@madcat129](https://github.com/madcat129)), see **[`mac/README.md`](mac/README.md)** and use **[`A1-Tool.command`](A1-Tool.command)**.

### 2. Guided Installation Steps
```bash
# Check USB & verify stock ILCE-1 4.00 status (read-only)
python tools/a1_manager.py status

# (Optional, recommended) Read-only 18 MiB CP NOR backup
python tools/a1_manager.py backup-nor
# -> Wait ~35s, battery-pull cold boot, reconnect USB:
python tools/a1_manager.py fetch-nor-backup

# Step 1: Install Stage 1 CP UIPC v4 Base (3 OSPI NOR sectors; use single card or empty slots)
python tools/a1_manager.py install-stage1
# -> Wait until access LED switches from BLINKING to OFF (NEVER pull battery while blinking!)
# -> Battery-pull cold boot, reconnect USB, verify:
python tools/a1_manager.py verify-stage1

# Step 2a: Place /usr/tool/libefence.so (zero stock binaries modified)
python tools/a1_manager.py install-loader
# -> Battery-pull cold boot to confirm normal boot, reconnect USB:

# Step 2b: Enable single-process card auto-loader
python tools/a1_manager.py enable-loader
# -> Battery-pull cold boot with a blank card to verify fail-safe bypass

# Step 3: Copy & verify V2.60 plugin + all 19 AI models onto your card (replace E: with your drive)
python tools/a1_manager.py install-card E:/
# (Or add --plugin-only to copy only A1PLUGIN.SO + A1PLUGIN.SHA)
# -> Eject card, insert into camera, battery-pull cold boot -> Done!
```

### 3. Full Uninstall Back to Pure Stock 4.00
```bash
# 1. Remove card files (or create A1PLUGIN.OFF)
# 2. Remove Card Auto-Loader (/setting/mode + /usr/tool/libefence.so)
python tools/a1_manager.py uninstall-loader
# 3. Restore the 3 Stage 1 OSPI NOR sectors back to byte-exact stock 4.00
python tools/a1_manager.py restore-stage1
# -> Wait for LED BLINK -> OFF, battery-pull cold boot, verify stock:
python tools/a1_manager.py status
```

---

## 🤖 Guided Installation with an AI Agent

<details>
<summary>Click to expand · Copy-pasteable AI Agent install prompt</summary>

````markdown
Help me install **Sony-A1-Plugin V2.60** (Pre-Capture, AI Subject Recognition, FL2/FL3 Creative Looks, 3rd-Party Burst Unlock, In-Camera BULB Timer, Custom Electronic Shutter Sound, Burst-Group Loop, Full-Time DMF & Movie Animal/Bird Eye AF) onto my **stock Sony Alpha 1 (ILCE-1 Gen-1, Official Firmware 4.00)** using:
https://github.com/Abyjon/Sony-A1-Plugin

Act as my step-by-step guided installer and strictly follow these safety rules:

### Hard Safety Rules
1. **Strict Model/Firmware Gate**: First ask me to verify the camera is an original **ILCE-1 (Gen-1)** on **Official Firmware 4.00** (`MENU → Setup → Setup Option → Version`), battery ≥ 50%, and `USB Connection Mode = Mass Storage`. Recommend single card or empty slots before Stage 1 flashing. Stop immediately if it is any other model or firmware.
2. **Never Auto-Flash Silently**: Before ANY camera-writing command (`install-stage1`, `install-loader`, `enable-loader`, `uninstall-loader`, `restore-stage1`), explain what it modifies and wait for my explicit confirmation. Never pass `--yes-i-accept-flash-risk` without my explicit approval for that step.
3. **Never Modify Binaries or Bypass Checks**: Do not alter any `.so`/`.SHA`/`.BIN` files in `firmware/` or `card-files/`, and never bypass `DeviceInfo.xml` or `firmware/manifest.json` SHA-256 verification.
4. **Fail-Closed Diagnostics**: If any command fails, reports an unexpected verdict, or the camera access LED stays solid ON, STOP immediately, preserve the logs in `sessions/`, and diagnose instead of retrying blindly.

### Step-by-Step Workflow (pause after each stage for my confirmation)
1. **Stage 0 — Setup & Offline Check**: Clone/open `Sony-A1-Plugin`, read `README_EN.md` and `docs/en/Install-Guide.md`, run `python -B tools/verify.py manifest` (confirm 34/34 PASS: 15 artifacts + 19 AI models), and install `requirements.txt` (or use `A1-Tool.bat` on Windows).
2. **Stage 1 — USB Driver & Read-Only Status**: Guide me through running `python -B tools/a1_manager.py status` and Zadig WinUSB setup if on Windows until `status` reports `Sony ILCE-1 (Gen-1) Official Firmware 4.00` and `STOCK` for Stage 1 and Card Auto-Loader.
3. **Stage 2 (Optional, Recommended) — Read-Only 18 MiB NOR Backup**: Offer `backup-nor` → wait ~35s → cold boot → `fetch-nor-backup`.
4. **Stage 3 — Stage 1 CP Base (3 OSPI NOR Sectors)**: Confirm single card / empty slots, run `install-stage1` after confirmation, wait for LED BLINK → OFF + 3s, cold boot, then `verify-stage1` until `PASS`.
5. **Stage 4 — Card Auto-Loader (2-Step with Cold Boots)**: `install-loader` → cold boot → `enable-loader` → blank-card cold boot check.
6. **Stage 5 — Memory Card & Setup**: Run `python -B tools/a1_manager.py install-card <DRIVE>` to copy and verify `A1PLUGIN.SO`, `A1PLUGIN.SHA`, and all 19 models in `A1MODELS/`, cold boot with card inserted, then walk me through `MENU → Setup → Extension` and shooting settings.

Start with Stage 0 now.
````

</details>

---

<a id="support"></a>

## ☕ Support This Project

If you find this project useful on your original Sony α1, voluntary tips are welcome to support ongoing research and maintenance:

- **International (PayPal / Card via Ko-fi)**:

  [![Support on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Abyjon)  
  Direct link: https://ko-fi.com/Abyjon

- **Alipay (支付宝)**:

  <img src="images/sponsor-alipay.png" alt="Alipay Sponsor QR" width="220" />

*All features of this project remain **100% free and open source under GNU GPL v3.0**; tips are completely voluntary and do not constitute commercial firmware sales, custom feature commitments, or warranty/support obligations.*

---

## 📄 License & Credits

Licensed under **[GNU GPL v3.0](LICENSE)**. See [NOTICE.md](NOTICE.md) for disclaimers and full third-party license details.

### Community Contributors
- **[@bblabu123](https://github.com/bblabu123)** (GPL-3.0): Contributed the **R21 3rd-party lens burst unlock engine** integrated since `V2.50` (`src/unified/cp_r21/`).
- **[@madcat129](https://github.com/madcat129)** (GPL-3.0): Contributed the **experimental macOS launcher, libusb transport layer, and offline test suite** (`A1-Tool.command`, `mac/`).

### Open-Source Projects & References
- **[Pilot](https://github.com/Himpq/Pilot)** ([@Himpq](https://github.com/Himpq), GPL-3.0): Origin of the UIPC v4 runtime CP patching protocol in `src/stage1/cp_uipc_v4/`, adapted here for original ILCE-1 4.00.
- **[Dragoonegg/Sony-A1-Shutter-Sound](https://github.com/Dragoonegg/Sony-A1-Shutter-Sound)**: Public documentation referenced for custom electronic shutter sound API research (independently implemented here).
- **[Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE)** (MIT): Pinned Sony USB service channel protocol layer vendored under `tools/vendor/pmca/`.
- **[PyUSB](https://github.com/pyusb/pyusb)**, **[libusb / libusb-package](https://libusb.info/)**, **[PyCryptodomex](https://www.pycryptodome.org/)**, and **[Zig](https://ziglang.org/)**: Cross-platform USB transport, authentication cryptography, and ARM32/AArch64 cross-compilation toolchain.

### Testing & Feedback
- Thanks to everyone who tested builds on physical ILCE-1 cameras, shared runtime logs, and reported bugs or suggestions in [GitHub Issues](https://github.com/Abyjon/Sony-A1-Plugin/issues).
