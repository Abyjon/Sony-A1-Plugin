# macOS support

Unofficial macOS support for installing this plugin from a Mac. The project's tools
target Windows; these files add a libusb-based transport and a double-click launcher so
the same official flow runs on macOS.

> **Built with Claude (Anthropic's AI). Tested in simulation and on one real camera
> (Apple Silicon, macOS 27, ILCE-1 Gen-1, firmware 4.00). Not widely tested. No guarantee
> it will work or that it won't harm your camera or computer — it worked for me. A failed
> Stage 1 write can brick the camera, so take the verified NOR backup first and only
> continue if all three sectors verify. Use entirely at your own risk.**

## Files
- `../A1-Tool.command` — double-click launcher. It lives at the repo root so it sits
  beside `tools/`; its menu follows the official steps in order.
- `mac/a1_mac.py` — libusb transport + CLI used by the launcher.
- `mac/requirements-mac.txt` — Python dependencies (installed into a local `.venv` on
  first run).

## Requirements
- Python 3.9+
- macOS, with admin rights (the launcher uses `sudo` for camera-side steps) and the
  **Removable Volumes** permission for Terminal (or Full Disk Access).

## Usage
1. Camera: MENU > Setup > USB > USB Connection Mode > Mass Storage. Plug in directly (no
   hub). Both memory cards out, battery full.
2. Double-click `A1-Tool.command`. The first run creates `.venv` and installs the deps.
3. Work through the menu in order: check files/USB -> NOR backup + verify -> Stage 1 +
   verify -> loader place + enable -> copy plugin to card. Back up and verify before any
   write.

## What the macOS layer handles (vs. Windows)
- macOS auto-mounts the camera's built-in **PMHOME** drive (and any inserted card). The
  built-in drive is identified by size as well as name (a card named `PMHOME` is still
  treated as a card) and is closed gently with `diskutil unmount` (never force-ejected). A
  memory card blocks the install even if it is present but unmounted, and if the drive list
  can't be read the install stops rather than assume the camera is clear.
- Claiming the USB interface needs root plus the Removable Volumes permission.
- Works around the Darwin libusb behaviour where `is_kernel_driver_active` reports the
  tool's own claim, which otherwise triggers a reset mid-session.
- Handles recent macOS reporting the "interface busy" USB error as `-99`
  (LIBUSB_ERROR_OTHER) rather than `-3` (ACCESS), so it waits/retries instead of bailing.

## Safety
- Watch the camera's access LED, not the Terminal: blinking = writing (do not interrupt),
  off = done, solid = failed.
- Never remove the battery while the LED blinks. Keep the battery above 50%.
- Only ever boot with memory cards you prepared yourself.
- If the NOR backup verification reports any sector as `UNEXPECTED`, the backup step stops
  with a non-zero result and tells you not to continue — the camera may not be a stock
  ILCE-1 4.00, or the read was corrupted. Don't install until a backup verifies clean.

## Tests
Offline regression tests (no camera or USB), in the same spirit as `tools/test_repo.py`:

    python -B mac/test_a1_mac.py

They stub `ioreg`/`mount`/`diskutil` and the clock and cover card vs. built-in-drive
detection, the fail-safe behaviour when enumeration can't be trusted, the storage-settle
wait, and the backup `UNEXPECTED` hard stop.
