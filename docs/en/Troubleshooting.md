# FAQ & Troubleshooting

[Home](../../README_EN.md) · [中文版](../Troubleshooting.md) · [Install Guide](Install-Guide.md) · [Usage Guide](Usage-Guide.md) · [Uninstall & Restore](Uninstall-Guide.md)

---

## 1. USB Connection & Drivers

### Q1. `a1_manager.py` says `No Sony USB camera detected`
1. Confirm the camera is **powered ON**, the USB cable supports data transfer (not charge-only), and it is plugged directly into a motherboard USB port.
2. Check `MENU → Setup → USB → USB Connection Mode → Mass Storage`.
3. Do not connect two Sony cameras at the same time.

### Q2. Windows reports `Cannot open Sony Mass Storage` or `054c:0336 did not become ready`
- Bind **`WinUSB`** using **[Zadig](https://zadig.akeo.ie/)**:
  1. Click `Options → List All Devices`.
  2. Replace the driver for the camera's Mass Storage interface (`054C:xxxx`) with **`WinUSB`**.
  3. Re-run `python tools/a1_manager.py status`. When the camera switches to Service Mode (`054C:0336`), if it still fails, return to Zadig and install **`WinUSB`** on **`054C:0336`** as well, then retry.

### Q3. `Connected camera is NOT Sony ILCE-1 (Gen-1) Official Firmware 4.00!`
- The preflight check reads `/usr/share/pmbp/DeviceInfo.xml` and blocks any non-target camera or firmware to prevent bricking.
- Check `MENU → Setup → Setup Option → Version` and verify **Body** is **`4.00`** (α1 II / ILCE-1M2 and other firmware versions are incompatible).

### Q4. `Camera staging RAM is not clean`
- A previous USB session disconnected mid-way and left temporary RAM staging files. Clean them safely (only hash-verified plugin staging files are touched):
  ```bash
  python tools/a1_manager.py cleanup
  ```
  Or simply perform a battery-pull cold boot to clear all RAM state.

---

## 2. Installation & Startup

### Q5. After Stage 1, why does booting after a battery swap take 2–3 seconds longer?
- **Completely normal.** Stage 1 clears the WBI2 hibernate snapshot so the patched CP image loads cleanly, adding ~2–3 seconds only on the **first boot after pulling the battery**. **Normal power-switch sleep/wake speed and shooting performance are unaffected.**

### Q6. Access LED stays solid ON during Stage 1, or `patch.log` reports `FAIL_IM_ELF_ALIVE`
- A solid LED means a pre-write safety check or automatic rollback triggered (**zero NOR writes occurred**).
- Once the LED is no longer blinking, perform a battery-pull cold boot, reconnect USB, run `python tools/a1_manager.py verify-stage1`, and check `STATUS=` in `sessions/<latest>/patch.log`:
  - **`FAIL_IM_ELF_ALIVE`**: `/usr/bin/im.elf` did not exit within the pre-write grace window (commonly caused by dual CFexpress Type A cards, USB power supply, or active wireless threads). Retry with:
    1. **Remove both memory cards** (leave Slot 1 and Slot 2 empty — Stage 1 does not need a card);
    2. Turn **Airplane Mode ON** (disables Wi-Fi / Bluetooth / FTP);
    3. Set `MENU → Setup → USB → USB Connection Mode = Mass Storage` and turn **`USB Power Supply` OFF**;
    4. Perform a **battery-pull cold boot**, wait ~10 seconds after boot, reconnect USB, and re-run `install-stage1`.
  - Other verdicts: camera is not pure stock 4.00 or `/log` is out of space.

### Q7. After copying files to the card, `Extension` menu is missing or the C button does nothing
Check in order:
1. **Did you perform a battery-pull cold boot?** Normal power-off uses Suspend-to-RAM and does not reload card plugins. Always **remove and reinsert the battery** after installing or updating `A1PLUGIN.SO`.
2. **Are files in the card root?** `A1PLUGIN.SO`, `A1PLUGIN.SHA`, and `A1MODELS/` must sit alongside `DCIM`. Run `python tools/verify.py card E:/ --require-models` and confirm `PASS` with no `A1PLUGIN.OFF`.
3. **Are you in still standby?** Exit menus/playback, **fully release the shutter**, and disconnect USB before pressing the C button.
4. **Correct custom button?** The plugin binds the **first `Not Set` button in `C3 → C1 → C2 → C4` order** under **Still** Custom Key settings (not Movie).
5. **Check the boot log**: Connect USB and run `python tools/a1_manager.py status`, then check `Last Boot Card-Load Log`:
   - `CARDLOAD_RESULT OK_LOADED`: Plugin loaded cleanly; recheck menu/button settings.
   - `ABORT_PLUGIN_OFF`: One of the inserted cards contains `A1PLUGIN.OFF` or `PRECAP.OFF`.
   - `ABORT_NO_SHA`: `A1PLUGIN.SHA` is missing from the card root.
   - `ABORT_BAD_SHA_FILE` / `ABORT_SHA_MISMATCH`: Do not edit `.SHA` in Notepad; re-copy via `install-card`.

---

## 3. Shooting & Feature Usage

### Q8. Pre-Capture is enabled, but full-pressing produces no pre-buffered shots
Verify all 5 conditions:
1. **Pre-Capture is ON**: First-boot default is `Off` (`0.5s` preset, auto-saved in `A1EX5A/B.CFG`). Confirm a non-`Off` duration is active (or toggled ON with your C key) and `Pre-Cap Trigger` matches how you trigger AF.
2. **Drive Mode** is **Continuous** (e.g., `Hi+`), not Single / Self-timer / Bracket.
3. **Shutter Type** is **Electronic Shutter** (Mechanical is not supported).
4. **Auto Review** is set to **Off**.
5. **Hold before full-press**: Hold half-press (or `AF-ON`) for at least 0.5–1 s before full-pressing so frames accumulate in the ring buffer.

### Q9. Why isn't the pre-captured frame count always 30?
- Settings define a **time window** (`0.1s–1.0s`). Actual frame count equals `effective burst fps × window`, influenced by lens aperture/AF behavior, RAW format, and available camera buffer.

### Q10. Can I put the plugin on both cards? Do SD cards work?
- Both CFexpress Type A and SD cards work in either Slot 1 or Slot 2.
- Putting the plugin and `A1MODELS/` on **only one primary card** is recommended to avoid version mismatches or forgotten `A1PLUGIN.OFF` files on the second card.

### Q11. Why is `Hi-Res` missing under `AI Speed`?
- **`Hi-Res` (`256×160`) is only shown for the 6 single-class V6 specialists** (`Bird` / `Human` / `Animal` / `Insect` / `Plane` / `Car`).
- In `Auto` (default multi-class `A1YOLO2.BIN`, `192×128`), `Camera`, and `Train` modes, `Hi-Res` is automatically hidden. Switch `Subject` to any of the 6 single classes and `Normal / Hi-Res` appears immediately.

### Q12. Custom electronic shutter sound shows `WAV?` / `WAV!` / `WAV-` or plays no sound
- **`WAV?`**: File not found. Place `A1CLICK.WAV`..`A1CLICK4.WAV` in the **root directory of the card containing the plugin** (RT934 checks the plugin card first and falls back to the other card only if unreadable); remove any browser `(1)` suffixes.
- **`WAV!`**: Unsupported format or size. Must be **24 kHz, mono, signed 16-bit PCM WAV**, up to `49,600` samples (~`2.067 s`, `≤ 128 KiB`). Export with `release/A1-Click-Studio-v4.zip` or `tools/click.py`.
- **`WAV-`**: Camera busy or apply failed; return to idle live view and retry. If `WAV+` appears with no audible click, confirm **Electronic Shutter** and camera **Audio Signals** are enabled, and that the clip does not start with >120 ms of silence.

### Q13. How do I grab runtime logs when reporting a bug?
Do not pull the battery — connect USB directly and run:
```bash
python tools/a1_manager.py fetch-log
```
This downloads and decodes `a1cardload.log`, `ap-log.json`, `cp-status.txt`, and `a1-p1-step3-status.bin` into `sessions/` (no photos or personal data). Attach the session folder/ZIP to a GitHub Issue.
