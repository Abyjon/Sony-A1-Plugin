# Sony α1 (ILCE-1) · 30 fps Pre-Capture & Movie Animal/Bird Eye AF

[中文文档](README.md) · [Install Guide (CN)](docs/Install-Guide.md) · [Usage Guide (CN)](docs/Usage-Guide.md) · [Uninstall Guide (CN)](docs/Uninstall-Guide.md) · [Architecture (CN)](docs/Architecture.md)

Native-speed **30 fps Pre-Capture (all 5 formats)** and **Movie Human / Animal / Bird Eye AF** for the **original Sony α1 (ILCE-1 Gen-1) running official firmware 4.00**, with **memory-card auto-loading**, **Suspend-to-RAM survival**, **normal USB photo transfer**, and a **100% reversible stock 4.00 restore tool**.

> **⚠️ Compatibility & Disclaimer**
> - **Strictly for Sony ILCE-1 (Gen-1) Official Firmware 4.00 ONLY.** Not compatible with α1 II (ILCE-1M2), other Sony models, or other firmware versions. Every USB tool verifies the camera's exact `DeviceInfo.xml` SHA-256 before performing any operation and aborts on mismatch.
> - **Unofficial open-source project.** First-time setup on a stock 4.00 camera performs one-time persistent writes (3 CP OSPI NOR sectors + `/usr/tool/libefence.so` single-process loader). Although extensively verified with fail-closed checks, automatic rollback, and full stock restore, flashing camera storage carries inherent risk. Proceed at your own responsibility.

---

## ✨ Key Features

### 1. Native 30 fps Still Pre-Capture
- **Half-press to roll buffer, full-press to commit, release to cancel with zero card writes.**
- **All 5 image formats supported**: `RAW` (Uncompressed / Lossless Compressed / Compressed), `RAW+JPEG`, `RAW+HEIF`, `JPEG`, and `HEIF`.
- **5-stop time window + native-style HUD banner**: `0.1s` / `0.3s` / `0.5s` (default) / `0.7s` / `1.0s` / `OFF`, controlled via the **first unassigned custom button in `C1 → C2 → C3 → C4` order** (short-press to cycle, hold ~1 s to toggle ON/OFF).
- **Seamless half-release re-arm & full-buffer recovery**: After committing a burst, relaxing back to half-press (without fully lifting S1) immediately arms the next pre-capture round. Full-buffer silent starts automatically retry without locking out the shutter.

### 2. Native Movie Human / Animal / Bird Eye AF
- Unlocks Animal and Bird Eye AF in Movie mode directly through Sony's built-in subject selection menu (`MENU → Focus → Face/Eye AF → Face/Eye Subject`), surviving recording, mode switches, and sleep/wake cycles.

### 3. Card Auto-Load & Everyday Usability
- **One-time setup, card-drop updates**: Copy `card-files/A1PLUGIN.SO` + `card-files/A1PLUGIN.SHA` to the root of a CFexpress Type A (or SD) card. Future plugin updates only require replacing those two card files.
- **Normal USB photo transfer**: Plugging USB automatically pauses the plugin cleanly so you can transfer photos normally, then resumes on unplug.
- **3-level instant rollback**: Hold C-key (`PRECAP OFF`) → drop empty `A1PLUGIN.OFF` on card → or run `uninstall-loader` + `restore-stage1` to return to **100% pure stock 4.00**.

---

## 🚀 Quick Start (From Stock ILCE-1 4.00)

### 1. Install PC Dependencies
```bash
pip install -r requirements.txt
```
Set camera to **`MENU → Setup → USB → USB Connection Mode → Mass Storage`**.  
On Windows, use [Zadig](https://zadig.akeo.ie/) (`Options → List All Devices`) to bind **WinUSB** to the Sony camera USB interface and to the Sony Service Device **`054C:0336`**. (Or simply double-click **`A1-Tool.bat`** on Windows for the interactive menu.)

### 2. Guided Installation Steps
```bash
# Check USB & verify stock ILCE-1 4.00 status (read-only)
python tools/a1_manager.py status

# (Optional, recommended) Read-only 18 MiB CP NOR backup
python tools/a1_manager.py backup-nor
# -> Wait ~35s, battery-pull cold boot, reconnect USB:
python tools/a1_manager.py fetch-nor-backup

# Step 1: Install Stage 1 CP UIPC v4 Base (3 OSPI NOR sectors)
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

# Step 3: Copy & verify V1.69 plugin onto your memory card (replace E: with your card drive)
python tools/a1_manager.py install-card E:/
# -> Eject card, insert into camera, battery-pull cold boot -> Done!
```

### 3. Shooting Settings
- **Drive Mode**: Continuous Shooting (`Hi+` recommended)
- **Shutter Type**: Electronic Shutter (`MENU → Shooting → Shutter/Silent → Shutter Type → Electronic Shutter`)
- **Auto Review**: `Off`
- **Custom Button**: Assign one of `C1`–`C4` (in still custom key settings) to **Not Set** (first unassigned key in `C1→C2→C3→C4` order becomes your Pre-Capture toggle/cycle button).

### 4. Full Uninstall Back to Pure Stock 4.00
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

If you use an AI coding assistant (Antigravity, Claude Code, Codex, Cursor, Gemini CLI, etc.), copy and paste the prompt below so the agent checks files, troubleshoots Zadig/USB drivers, and walks you safely through every checkpoint (**never flashing without your explicit approval**):

<details>
<summary>Click to expand · Copy-pasteable AI Agent install prompt</summary>

````markdown
Help me install **Sony-A1-Plugin** (30 fps Pre-Capture & native Movie Animal/Bird Eye AF) onto my **stock Sony Alpha 1 (ILCE-1 Gen-1, Official Firmware 4.00)** using the repository:
https://github.com/Abyjon/Sony-A1-Plugin

Act as my step-by-step guided installer and strictly follow these safety rules:

### Hard Safety Rules
1. **Strict Model/Firmware Gate**: First ask me to verify the camera is an original **ILCE-1 (Gen-1)** on **Official Firmware 4.00** (`MENU → Setup → Setup Option → Version`), battery ≥ 50%, and `USB Connection Mode = Mass Storage`. Stop immediately if it is any other model or firmware.
2. **Never Auto-Flash Silently**: Before ANY camera-writing command (`install-stage1`, `install-loader`, `enable-loader`, `uninstall-loader`, `restore-stage1`), explain what it modifies and wait for my explicit confirmation. Never pass `--yes-i-accept-flash-risk` without my explicit approval for that step.
3. **Never Modify Binaries or Bypass Checks**: Do not alter any `.so`/`.SHA` files in `firmware/` or `card-files/`, and never bypass `DeviceInfo.xml` or `firmware/manifest.json` SHA-256 verification.
4. **Fail-Closed Diagnostics**: If any command fails, reports an unexpected verdict, or the camera access LED stays solid ON, STOP immediately, preserve the logs in `sessions/`, and diagnose instead of retrying blindly.

### Step-by-Step Workflow (pause after each stage for my confirmation)
1. **Stage 0 — Setup & Offline Check**: Clone/open `Sony-A1-Plugin`, read `README_EN.md` and `docs/Install-Guide.md`, run `python -B tools/verify.py manifest` (confirm 15/15 PASS), and install `requirements.txt` (or use `A1-Tool.bat` on Windows).
2. **Stage 1 — USB Driver & Read-Only Status**: Guide me through running `python -B tools/a1_manager.py status`. On Windows, if opening the device or `054c:0336` fails, guide me through binding **WinUSB** via Zadig for the exact USB ID shown until `status` reports `Sony ILCE-1 (Gen-1) Official Firmware 4.00`, `Stage 1: STOCK 4.00`, `Card Auto-Loader: STOCK`, and `/usr: ro (healthy)`.
3. **Stage 2 (Optional, Recommended) — Read-Only 18 MiB NOR Backup**: Ask if I want to run `backup-nor` → wait ~35s → battery-pull cold boot → `fetch-nor-backup` and confirm all 3 sectors `MATCH`.
4. **Stage 3 — Stage 1 CP Base (3 OSPI NOR Sectors)**: After my confirmation, run `install-stage1`. Remind me to watch the access LED: **NEVER remove the battery while blinking**; wait until the LED turns **OFF** + 3 seconds, unplug USB, battery-pull cold boot, reconnect USB, and run `verify-stage1` until it prints `PASS`.
5. **Stage 4 — Card Auto-Loader (2-Step with Cold Boots)**:
   - Run `install-loader` → confirm `/usr` is `ro` → battery-pull cold boot to confirm normal startup.
   - Reconnect USB, run `enable-loader` → battery-pull cold boot with a blank card to verify fail-safe bypass.
6. **Stage 5 — Memory Card & First Test**: Ask for my card reader drive letter, run `python -B tools/a1_manager.py install-card <DRIVE>`, guide me to safely eject and battery-pull cold boot with the card inserted, then give me the shooting checklist (Continuous `Hi+`, Electronic Shutter, Auto Review Off, one unassigned `C1–C4` key, and Movie Subject Detection menu) for a quick cancel/commit test.

Start with Stage 0 now: check my environment and ask me to confirm my camera model, firmware 4.00, and battery level.
````

</details>

---

## 📄 License & Credits

Licensed under **[GNU GPL v3.0](LICENSE)**. See [NOTICE.md](NOTICE.md) for disclaimers and third-party attributions (`Sony-PMCA-RE`, `pyusb`, `libusb`).
