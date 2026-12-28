# Disable & Full Stock 4.00 Restore Guide

[Home](../../README_EN.md) · [中文版](../Uninstall-Guide.md) · [Install Guide](Install-Guide.md) · [Usage Guide](Usage-Guide.md) · [Troubleshooting](Troubleshooting.md)

The plugin provides **three reversible exit levels**, from toggling individual features off during a shoot all the way back to a **100% byte-exact stock Sony ILCE-1 4.00** camera.

| Level | Goal | Action | Modifies Camera Flash? |
| :--- | :--- | :--- | :---: |
| **L1 · Menu / C-Key Off** | Turn off individual features while shooting | Toggle Pre-Capture, AI, Full-Time DMF, or 3rd-party 30fps off in `MENU → Setup → Extension`, or press the C key | No |
| **L2 · Disable Entire Plugin** | Temporarily boot pure stock without uninstalling | Place an empty `A1PLUGIN.OFF` file on the card root (or remove card plugin files) and cold-boot | No |
| **L3 · Full Stock Restore** | Selling, servicing, or installing an official Sony firmware update | Run `uninstall-loader` followed by `restore-stage1` | Yes (restores stock) |

---

## L1: Disable Individual Features

- **Pre-Capture**: Press your assigned `Not Set` custom button (`C3 → C1 → C2 → C4`), or set `MENU → Setup → Extension → Pre-Capture` to **`Off`**.
- **Subject AI / Full-Time DMF / 3rd-party 30fps**: Set the matching toggle to **`Off`** in `MENU → Setup → Extension`.
- *(To compare pure stock behavior including FL2/FL3 and Movie Eye AF, use L2 below.)*

---

## L2: Temporarily Disable the Entire Plugin (Zero Flash Changes)

### Method A: Create `A1PLUGIN.OFF` (Keeps Card Files Intact)
- **Using the CLI tool (recommended — avoids hidden `.txt` extensions)**:
  ```bash
  # Disable (assuming card drive E:)
  python tools/a1_manager.py disable-card E:/

  # Re-enable later
  python tools/a1_manager.py enable-card E:/
  ```
- **Or manually**: Enable "File name extensions" in Explorer and create an empty file named **`A1PLUGIN.OFF`** in the card root (no `.txt` suffix).
- Perform a **battery-pull cold boot**. When the loader detects `A1PLUGIN.OFF` on either card slot, it skips loading immediately and the camera runs as stock.

### Method B: Remove Plugin Files from the Card
- Delete or move `A1PLUGIN.SO` and `A1PLUGIN.SHA` from the root of both cards (leave `DCIM` and `PRIVATE` untouched), then perform a battery-pull cold boot.

---

## L3: Full Uninstall Back to Byte-Exact Stock 4.00

> **Order matters**: Always **uninstall the Card Auto-Loader first (Step 1)**, then **restore the Stage 1 CP NOR sectors (Step 2)**.

### Preparation
1. Remove `A1PLUGIN.SO` and `A1PLUGIN.SHA` from your card (or remove both cards completely).
2. Ensure battery ≥ 50%, set USB mode to **`Mass Storage`**, and connect USB to your PC.

### Step 1: Uninstall Card Auto-Loader
Choose **`15`** in `A1-Tool.bat`, or run:
```bash
python tools/a1_manager.py uninstall-loader
```
The tool deletes `/setting/mode/dmode` and `/setting/mode/preload`, calls `sync()`, and then deletes `/usr/tool/libefence.so` and syncs the directory.

- **Both of these outcomes are normal**:
  - `VERDICT=UNINSTALLED_100PCT_STOCK`: All files removed and `/usr` remounted read-only (`ro`) immediately.
  - `REMOUNT_RO_RC=-16` (`-EBUSY`): Expected when the currently running `im.elf` still maps the unlinked `libefence.so`. All files are already deleted and synced to flash — perform **one battery-pull cold boot**, reconnect USB, and run `status` to confirm `Card Auto-Loader: STOCK` and `/usr: ro (healthy)` before proceeding to Step 2.

### Step 2: Restore the 3 Stage 1 CP OSPI NOR Sectors
*(Recommended: keep both card slots empty or use a single card.)*
Choose **`16`** in `A1-Tool.bat`, or run:
```bash
python tools/a1_manager.py restore-stage1
```
Type uppercase **`YES`** to confirm. The tool restores all 3 sectors in safe reverse order (**`S2 (unhook) → S1 (restore .rodata XN=1) → S3 (zero free space)`**) back to byte-exact official 4.00 images and clears WBI2.

- **Watch the camera access LED**:
  - **Blinking**: Do NOT remove the battery!
  - **Blinking → completely OFF**: Wait 3 seconds → unplug USB → **remove and reinsert the battery (cold boot)**.

### Step 3: Verify Pure Stock 4.00
Power back on, reconnect USB, and run:
```bash
python tools/a1_manager.py status
```
Confirm all three lines report stock/healthy:
```text
  Step 1 · Stage 1 CP Base   : STOCK 4.00 (not installed yet)
  Step 2 · Card Auto-Loader  : STOCK (not installed yet)
  System /usr Mount          : ro (healthy)
```
You can now restore your preferred custom button assignments and USB connection mode in camera menus.
