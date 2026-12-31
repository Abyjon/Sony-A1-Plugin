# Installation Guide

[Home](../../README_EN.md) · [中文版](../Install-Guide.md) · [Usage Guide](Usage-Guide.md) · [Uninstall & Restore](Uninstall-Guide.md) · [Troubleshooting](Troubleshooting.md)

This guide walks you step by step from a **pure stock Sony α1 (ILCE-1 Gen-1, Official Firmware 4.00)** to a working V2.60 installation.

> **Estimated time**: ~10–15 minutes. One-time camera setup — future plugin updates only require replacing files on the memory card (and syncing `A1MODELS/` if needed).

---

## Pre-Install Checklist

1. **Verify Camera Model & Firmware Version**
   - Camera must be an **ILCE-1** (original Gen-1 α1, **not** α1 II / ILCE-1M2).
   - Check `MENU → Setup → Setup Option → Version` and confirm **Body** is **`4.00`** (do not confuse with Lens version).
   - If your body is below 4.00, update to Sony's official 4.00 firmware first.
2. **Battery & USB Cable**
   - Charge the battery to **≥ 50%** (full charge recommended). Use a reliable USB-C data cable plugged directly into a motherboard USB port (avoid unpowered hubs).
3. **Back Up Data & Use Empty Slots (or Single Card) for Stage 1**
   - Back up important photos/videos from your memory card. Prepare a CFexpress Type A or fast SD card for the plugin files.
   - **Important**: No memory card is needed during Step 1 (`install-stage1`) or uninstall (`restore-stage1`). Leave **both card slots empty (or use a single card)** and set **`MENU → Setup → USB → USB Connection Mode = Mass Storage`**. If `FAIL_IM_ELF_ALIVE` triggers (fail-closed, zero NOR writes), remove both cards, turn **Airplane Mode ON**, turn **`USB Power Supply` OFF**, perform a battery-pull cold boot, and retry.
4. **Set Camera USB Connection Mode**
   - Go to `MENU → Setup → USB → USB Connection Mode` and select **`Mass Storage`**.
   - Keep the camera awake during USB operations.

---

## Step 0: PC Setup & USB Driver

### 1. Install Python Dependencies
- Install **Python 3.9+** (on Windows, check **`Add Python to PATH`** during installation).
- **Windows shortcut**: Double-click **[`A1-Tool.bat`](../../A1-Tool.bat)** in the repository root to auto-check Python, install `requirements.txt`, and open the interactive menu.
- **Or install manually**:
  ```bash
  pip install -r requirements.txt
  ```

### 2. Windows Only: Bind WinUSB with Zadig
> Linux and macOS users do not need Zadig (on Linux, grant udev access for VID `054c` or run with `sudo`).

The manager communicates over Sony's USB service channel via `libusb-1.0`. Windows' default Mass Storage driver blocks raw control transfers, so bind **`WinUSB`** using **[Zadig](https://zadig.akeo.ie/)**:

1. Power on the camera (`Mass Storage` mode) and connect USB to your PC.
2. Open **Zadig** → click `Options` → check **`List All Devices`**.
3. Select your Sony camera (`054C:xxxx`, Mass Storage device), confirm the target driver on the right is **`WinUSB`**, and click **`Replace Driver`**.
4. Run a read-only status check:
   ```bash
   python tools/a1_manager.py status
   ```
   - On the first run, the camera switches into **Sony Service Mode (`054C:0336`)**.
   - **If it reports `054c:0336 did not become ready`**: Do not unplug USB. Go back to Zadig, select the newly appeared **`054C:0336`** device, install **`WinUSB`** for it as well, and re-run `python tools/a1_manager.py status`.
5. **Expected output**:
   ```text
   [OK] Connected camera verified: Sony ILCE-1 (Gen-1) Official Firmware 4.00
     Step 1 · Stage 1 CP Base   : STOCK 4.00 (not installed yet)
     Step 2 · Card Auto-Loader  : STOCK (not installed yet)
     System /usr Mount          : ro (healthy)
   ```

> **Tip for normal USB photo transfers on Windows**: Once installation is complete, if you want Windows to mount the camera as a regular USB drive again, open Device Manager → right-click the Sony Mass Storage device → Uninstall device (check "Delete the driver software") and replug USB.

---

## Optional (Recommended): Back Up Stock 18 MiB CP NOR

Before making any flash changes, you can save a 100% read-only backup of your camera's stock CP NOR (zero flash writes):

```bash
# 1. Start read-only in-camera backup (~30s, zero NOR writes)
python tools/a1_manager.py backup-nor

# 2. Wait ~35 seconds, disconnect USB -> battery-pull cold boot -> reconnect USB
# 3. Download to backups/ and check the completion marker, 18 parts and 3 target sectors
python tools/a1_manager.py fetch-nor-backup
```

**Wait for `[OK] Verified 18 MiB NOR backup` before continuing.** Expect three `MATCH STOCK` results before a first installation. Three `MATCH PATCHED` results mean the backup includes Stage 1. Keep it separate from your original backup.

If you see `UNEXPECTED`, mixed stock and patched sectors, an incomplete log or a failed part check, stop the installation and keep both copies. The tool returns a nonzero exit code and closes the current menu.

Keep the entire `backups/nor-18m-…/` folder, including `nor_full_18m.bin` (18,874,368 bytes) and `backup.log`. After verification, you can run the printed `clean-nor-backup` command to free space on the camera. It rechecks the saved image and compares the two backup logs before cleanup.

---

## Step 1: Install Stage 1 CP Base (One-Time, 3 NOR Sectors)

**Purpose**: Installs the RAM-only patching channel (`UIPC v4`) on the coprocessor (CP) so all features run strictly in volatile RAM on boot without ever flashing NOR again. Modifies only 3 × 4 KiB sectors (849 bytes total) with readback verification and automatic rollback.

### 1. Run the Installer
Choose **`6`** in `A1-Tool.bat`, or run:
```bash
python tools/a1_manager.py install-stage1
```
Read the prompt carefully and type uppercase **`YES`** to confirm.

### 2. Watch the Camera Access LED Closely
Once the tool prints `Worker started on camera!`, watch the camera's red/orange memory-card access LED:

| Access LED State | Meaning | Action Required |
| :--- | :--- | :--- |
| **Blinking continuously** (~10–20 s) | Erasing, writing, and verifying the 3 sectors (`S3 → S1 → S2`) | **DO NOT remove the battery or power off! Wait patiently.** |
| **Blinking → completely OFF** | **Complete!** All 3 sectors verified, WBI2 cleared, and double `sync` finished | Wait 3 seconds → unplug USB → **remove and reinsert battery (cold boot)** |
| **Solid ON (not blinking)** | Error or automatic rollback triggered | Wait until no blinking, perform a battery-pull cold boot, reconnect USB, and run `verify-stage1` to inspect `patch.log` |

### 3. Cold Boot & Verify Stage 1
Power back on, reconnect USB, and choose **`7`** in `A1-Tool.bat` or run:
```bash
python tools/a1_manager.py verify-stage1
```
Confirm both checks pass before proceeding to Step 2:
```text
  patch.log : STATUS=STAGE1_PATCH_COMPLETE
[PASS] Stage 1 CP UIPC v4 Base is installed, verified, and live-tested!
```

> **Normal behavior**: After installing Stage 1, the first boot **after removing/reinstalling the battery** takes ~2–3 seconds longer than stock (because the WBI2 hibernate snapshot is cleared so the patched CP image loads cleanly). **Normal power-switch sleep/wake speed is completely unaffected.**

---

## Step 2: Install Card Auto-Loader (One-Time, Zero Stock Binaries Modified)

**Purpose**: Uses Sony's native `bootin.elf 3p` mechanism to safely load `A1PLUGIN.SO` from the memory card root on boot. Split into two steps (**place** then **enable**) with cold-boot checks between them.

### 2a. Place the Loader (Inactive, Zero Impact)
Choose **`8`** in `A1-Tool.bat`, or run:
```bash
python tools/a1_manager.py install-loader
```
Confirm `VERDICT=STEP3_LIBEFENCE_PLACED_RO_VERIFIED` and `/usr` is remounted `ro`.
> **Cold-boot check**: Unplug USB → power off → **battery-pull cold boot** → confirm normal camera startup.

### 2b. Enable the Auto-Loader
Reconnect USB and choose **`9`** in `A1-Tool.bat`, or run:
```bash
python tools/a1_manager.py enable-loader
```
Confirm `VERDICT=STEP4_BOOTIN_3P_ENABLED`.
> **Blank-card safety check (recommended)**: Unplug USB and perform a **battery-pull cold boot** with an empty slot or a card containing no plugin files to verify instant normal startup.

---

## Step 3: Copy V2.60 Plugin & AI Models to Your Card

Insert your memory card into a PC card reader (assuming drive `E:`) and choose either method:

- **Method A (Recommended — Automatic Copy & Verify)**: Choose **`10`** in `A1-Tool.bat` and enter `E`, or run:
  ```bash
  python tools/a1_manager.py install-card E:/
  ```
  *(If you already have V2.00–V2.50 `A1MODELS/` on the card, or do not need on-camera AI Subject Recognition, add `--plugin-only` to update only `A1PLUGIN.SO` and `A1PLUGIN.SHA`. Keep any existing `A1FL23A/B.CFG`, `A1EX2A/B.CFG`, or `A1EX5A/B.CFG` files on the card root to preserve your settings.)*
- **Method B (Manual Copy)**: Copy **`A1PLUGIN.SO`**, **`A1PLUGIN.SHA`**, and **`A1MODELS/`** from [`card-files/`](../../card-files/) (or from `release/Sony-A1-Plugin-v2.60-full.zip`) directly into the **root directory** of your memory card (alongside `DCIM`; do not edit `.SHA` in Notepad):
  ```text
  Memory Card Root/
  ├── DCIM/
  ├── A1PLUGIN.SO      (712,712 bytes)
  ├── A1PLUGIN.SHA     (65 bytes, Unix LF)
  └── A1MODELS/        (19 core .BIN models, 18.25 MiB total)
  ```
  Verify with `python tools/verify.py card E:/ --require-models`.

### Final Boot Check
1. **Safely eject** the card from your PC.
2. With the camera powered off, insert the card (Slot 1 or Slot 2; putting the plugin on only one card is recommended).
3. **Remove and reinsert the battery (cold boot)** and power on without USB connected.
4. Open `MENU → Setup → Extension` to verify all 13 native rows appear, then continue to the **[Usage Guide](Usage-Guide.md)**.
