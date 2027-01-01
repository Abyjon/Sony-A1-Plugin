#!/usr/bin/env python3
"""
Sony Alpha 1 (ILCE-1 Gen-1, Official Firmware 4.00)
Unified Installation, Backup, Card Management & Uninstall Tool.

Run with no arguments (or double-click A1-Tool.bat on Windows) for an interactive
step-by-step wizard starting from a 100% stock ILCE-1 4.00 camera.

CLI Subcommands:
  usb-check          List connected Sony USB devices & driver status
  status             Read-only full inspection (Stage 1 NOR + Card-Loader + card log)
  backup-nor         [Optional] Start read-only 18 MiB OSPI NOR backup on camera
  fetch-nor-backup   Download & verify the 18 MiB OSPI NOR backup to backups/
  clean-nor-backup   Remove /log/a1_nor_backup/* on camera after local verification
  install-stage1     Step 1: Flash 3-sector Stage 1 CP UIPC v4 base (reversible)
  verify-stage1      Verify Stage 1 flash log + RO check + live 5-probe UIPC v4 test
  install-loader     Step 2a: Place /usr/tool/libefence.so (remounts /usr ro)
  enable-loader      Step 2b: Enable /setting/mode/{preload,dmode=3p}
  install-card       Step 3: Copy A1PLUGIN.SO + A1PLUGIN.SHA + A1MODELS/ (19 models) & verify
  verify-card        Verify A1PLUGIN.SO + A1PLUGIN.SHA (+ A1MODELS/) on a memory card
  disable-card       Create A1PLUGIN.OFF on a memory card (temporarily disables plugin)
  enable-card        Remove A1PLUGIN.OFF / PRECAP.OFF on a memory card
  fetch-log          Download & decode runtime Pre-Capture & V2 AI/RT logs from camera RAM
  uninstall-loader   Uninstall Step 1: Remove /setting/mode + /usr/tool/libefence.so
  restore-stage1     Uninstall Step 2: Restore 3 OSPI NOR sectors back to pure stock 4.00
  cleanup            Exact-hash cleanup of any leftover /tmp/jiritsu/libJit.so & tmpfs receipts
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
MANIFEST_PATH = ROOT / "firmware" / "manifest.json"
SESSIONS_DIR = ROOT / "sessions"
BACKUPS_DIR = ROOT / "backups"

if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import a1_transport as transport
import decode_precap
import verify as card_verify

# Camera remote paths (strictly allowlisted per operation)
STAGE1_LOCK = b"../../tmp_wbshd/a1-stage1.lock"
STAGE1_PATCH_ACK = b"../../tmp_wbshd/a1-stage1-patch-ack.bin"
STAGE1_RESTORE_ACK = b"../../tmp_wbshd/a1-stage1-restore-ack.bin"
STAGE1_VERIFY_RO = b"../../tmp_wbshd/a1-stage1-verify-ro.bin"
STAGE1_VERIFY_UIPC = b"../../tmp_wbshd/a1-stage1-verify-uipc.bin"
STAGE1_LOGS = {
    "patch.log": b"../../log/a1_stage1/patch.log",
    "restore.log": b"../../log/a1_stage1/restore.log",
    "wbi2_orig_512.bin": b"../../log/a1_stage1/wbi2_orig_512.bin",
    "wbi2_pre_PATCH_512.bin": b"../../log/a1_stage1/wbi2_pre_PATCH_512.bin",
    "wbi2_pre_RESTORE_512.bin": b"../../log/a1_stage1/wbi2_pre_RESTORE_512.bin",
}

NOR_BKP_PREFLIGHT = b"../../tmp_wbshd/a1-cp-nor-backup-preflight.bin"
NOR_BKP_ACK = b"../../tmp_wbshd/a1-cp-nor-backup.bin"
NOR_BKP_SAMPLES = [
    "sec0_spi_4k.bin",
    "cpapp_spi_4k.bin",
    "rodata_spi_4k.bin",
    "cpapp_octal_4k.bin",
    "rodata_octal_4k.bin",
]
NOR_BKP_PARTS = [f"nor_p{i:02d}.bin" for i in range(18)]
NOR_PART_SIZE = 0x100000
NOR_FULL_SIZE = len(NOR_BKP_PARTS) * NOR_PART_SIZE
NOR_SECTOR_OFFSETS = {"S1": 0x00200000, "S2": 0x00517000, "S3": 0x01039000}
NOR_BKP_FILES = {
    name: f"../../log/a1_nor_backup/{name}".encode("ascii")
    for name in ["backup.log", *NOR_BKP_SAMPLES, *NOR_BKP_PARTS]
}

CL_ADMIN_REPORT = b"../../tmp_wbshd/a1-cl-admin.txt"
CL_CARD_LOG = b"../../tmp_wbshd/a1cardload.log"

PRECAP_LOG = b"../../tmp_wbshd/a1-cp-precap-log.bin"
PRECAP_STATUS = b"../../tmp_wbshd/a1-cp-precap-status.bin"
PRECAP_UNINSTALL = b"../../tmp_wbshd/a1-cp-precap-uninstall.bin"
AI_STEP3_STATUS = b"../../tmp_wbshd/a1-p1-step3-status.bin"
DCAL_DIAG = b"../../tmp_wbshd/a1-dcal-diag.bin"


def sha256(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def md5(raw: bytes) -> str:
    return hashlib.md5(raw).hexdigest()


def load_manifest() -> dict:
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def load_verified_artifact(manifest: dict, key: str) -> bytes:
    meta = manifest["artifacts"][key]
    p = ROOT / meta["path"]
    if not p.is_file():
        raise FileNotFoundError(f"Missing required binary: {meta['path']}")
    raw = p.read_bytes()
    if len(raw) != meta["size"] or sha256(raw) != meta["sha256"]:
        raise RuntimeError(
            f"INTEGRITY ERROR: {meta['path']} does not match firmware/manifest.json!\n"
            f"  Expected: {meta['size']} B, {meta['sha256']}\n"
            f"  Actual:   {len(raw)} B, {sha256(raw)}"
        )
    return raw


def make_session_dir(tag: str) -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S")
    d = SESSIONS_DIR / f"{stamp}-{tag}"
    d.mkdir(parents=True, exist_ok=True)
    return d


def normalize_drive_path(raw: str) -> Path:
    s = raw.strip()
    if len(s) == 1 and s.isalpha():
        return Path(f"{s.upper()}:/")
    if len(s) == 2 and s[0].isalpha() and s[1] == ":":
        return Path(f"{s.upper()}/")
    return Path(s)


def _confirm_flash(prompt_title: str, auto_confirm: bool) -> None:
    if auto_confirm:
        return
    print("\n" + "!" * 68)
    print(f"  WARNING: {prompt_title}")
    print("  - Target MUST be Sony ILCE-1 (Gen-1) Official Firmware 4.00.")
    print("  - Ensure battery is >= 50% charged and USB cable is secure.")
    print("  - NEVER remove the battery while the access LED is blinking!")
    print("!" * 68)
    ans = input('Type "YES" (uppercase) to continue, or press Enter to cancel: ').strip()
    if ans != "YES":
        raise SystemExit("Cancelled by user.")


def _print_led_instructions(mode_label: str) -> None:
    print("\n" + "=" * 68)
    print(f"  [{mode_label}] Worker started on camera! Watch the camera access LED:")
    print("=" * 68)
    print("  1. BLINKING  : Actively writing/verifying 3 NOR sectors (~10-20s).")
    print("                 >>> DO NOT REMOVE THE BATTERY WHILE BLINKING! <<<")
    print("  2. OFF       : Completed & double-synced cleanly!")
    print("                 Wait 3 seconds, disconnect USB, remove & reinsert")
    print("                 the battery (cold boot), power on, reconnect USB.")
    print("  3. SOLID ON  : Error or automatic rollback triggered.")
    print("                 Wait until blinking stops, cold boot, and run")
    print("                 `verify-stage1` to inspect patch.log / restore.log.")
    print("=" * 68 + "\n")


# ---------------------------------------------------------------------------
# Actions
# ---------------------------------------------------------------------------

def cmd_usb_check() -> int:
    devices = transport.list_sony_devices()
    if not devices:
        print("No Sony USB devices detected.")
        print("Make sure camera is ON, plugged in via USB, and set to Mass Storage mode:")
        print("  MENU -> Setup -> USB -> USB Connection Mode -> Mass Storage")
        return 1
    print(f"Found {len(devices)} Sony USB device(s):")
    for idx, d in enumerate(devices, 1):
        print(f"  [{idx}] {d['vendor']}:{d['product']}  bus={d['bus']} addr={d['address']}  -> {d['role']}")
    return 0


def cmd_status() -> int:
    manifest = load_manifest()
    verify_ro_so = load_verified_artifact(manifest, "stage1_verify_ro")
    cl_status_so = load_verified_artifact(manifest, "cardload_status")
    sdir = make_session_dir("status")

    readable = {STAGE1_VERIFY_RO, CL_ADMIN_REPORT, CL_CARD_LOG, STAGE1_LOCK}
    deletable = {STAGE1_VERIFY_RO, CL_ADMIN_REPORT}

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=deletable)
        cf.preflight_ilce1_400()
        print("[OK] Connected camera verified: Sony ILCE-1 (Gen-1) Official Firmware 4.00")

        ro_raw = cf.run_module_once(verify_ro_so, STAGE1_VERIFY_RO, delete_receipt_after=True)
        (sdir / "stage1-verify-ro.txt").write_bytes(ro_raw)
        ro_txt = ro_raw.decode("utf-8", errors="replace")

        cl_raw = cf.run_module_once(cl_status_so, CL_ADMIN_REPORT, delete_receipt_after=True)
        (sdir / "cardload-status.txt").write_bytes(cl_raw)
        cl_txt = cl_raw.decode("utf-8", errors="replace")

        card_log_raw = cf.read(CL_CARD_LOG)
        card_log_txt = ""
        if card_log_raw is not None:
            (sdir / "a1cardload.log").write_bytes(card_log_raw)
            card_log_txt = card_log_raw.decode("utf-8", errors="replace")

    stage1_installed = "VERDICT=STAGE1_BASE_LOADED_RO_WBI2_ZERO" in ro_txt or "VERDICT=STAGE1_BASE_LOADED" in ro_txt
    stage1_stock = "VERDICT=STOCK_CPAPP_PRESENT" in ro_txt
    efence_ok = "EFENCE_EXISTS=1" in cl_txt and "EFENCE_MATCH=1" in cl_txt
    dmode_on = "DMODE_EXISTS=1" in cl_txt and "PRELOAD_EXISTS=1" in cl_txt
    usr_ro = " /usr ext2 ro," in cl_txt

    print("\n================ Camera Status Summary ================")
    if stage1_installed:
        print("  Step 1 · Stage 1 CP Base   : INSTALLED (UIPC v4 ready)")
    elif stage1_stock:
        print("  Step 1 · Stage 1 CP Base   : STOCK 4.00 (not installed yet)")
    else:
        print("  Step 1 · Stage 1 CP Base   : CHECK LOG ->", sdir / "stage1-verify-ro.txt")

    if efence_ok and dmode_on:
        print("  Step 2 · Card Auto-Loader  : INSTALLED & ENABLED (V2 A1PLUGIN)")
    elif efence_ok:
        print("  Step 2 · Card Auto-Loader  : PLACED (not enabled yet -> run enable-loader)")
    elif "EFENCE_EXISTS=0" in cl_txt and "DMODE_EXISTS=0" in cl_txt and "PRELOAD_EXISTS=0" in cl_txt:
        print("  Step 2 · Card Auto-Loader  : STOCK (not installed yet)")
    else:
        print("  Step 2 · Card Auto-Loader  : PARTIAL / CHECK LOG ->", sdir / "cardload-status.txt")

    print(f"  System /usr Mount          : {'ro (healthy)' if usr_ro else 'check cardload-status.txt'}")
    if card_log_txt:
        last_lines = [ln for ln in card_log_txt.splitlines() if ln.strip()][-4:]
        print("  Last Boot Card-Load Log    :")
        for ln in last_lines:
            print(f"    {ln}")
    else:
        print("  Last Boot Card-Load Log    : (none in RAM)")
    print(f"  Saved raw receipts         : {sdir}")
    print("=======================================================")
    return 0


def cmd_backup_nor() -> int:
    manifest = load_manifest()
    preflight_so = load_verified_artifact(manifest, "nor_backup_preflight")
    backup_so = load_verified_artifact(manifest, "nor_backup")
    sdir = make_session_dir("backup-nor")

    readable = {NOR_BKP_PREFLIGHT, NOR_BKP_ACK}
    deletable = {NOR_BKP_PREFLIGHT, NOR_BKP_ACK}

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=deletable)
        cf.preflight_ilce1_400()
        print("[1/2] Running read-only NOR backup preflight...")
        pre_raw = cf.run_module_once(preflight_so, NOR_BKP_PREFLIGHT, delete_receipt_after=True)
        (sdir / "preflight.txt").write_bytes(pre_raw)
        pre_txt = pre_raw.decode("utf-8", errors="replace")
        if "STATUS=OK" not in pre_txt:
            print(pre_txt)
            raise RuntimeError("NOR backup preflight did not return STATUS=OK.")
        print("[2/2] Spawning read-only 18 MiB NOR backup worker...")
        ack_raw = cf.run_module_once(backup_so, NOR_BKP_ACK, delete_receipt_after=False)
        (sdir / "backup-ack.txt").write_bytes(ack_raw)
        ack_txt = ack_raw.decode("utf-8", errors="replace")
        if "STATUS=SPAWNED" not in ack_txt:
            raise RuntimeError(f"NOR backup worker failed to spawn:\n{ack_txt}")

    print("\n[OK] Read-only 18 MiB NOR backup started on camera (ZERO writes to NOR).")
    print("  1. Wait ~35 seconds for the camera to finish dumping 18 MiB to /log/a1_nor_backup/.")
    print("  2. Remove & reinsert the battery (cold boot), power on, and reconnect USB.")
    print("  3. Run: python tools/a1_manager.py fetch-nor-backup")
    return 0


def _nor_parts(image: bytes):
    for idx, name in enumerate(NOR_BKP_PARTS):
        start = idx * NOR_PART_SIZE
        yield name, image[start:start + NOR_PART_SIZE]


def _verify_nor_backup(full_path: Path, manifest: dict) -> tuple[bytes, bytes]:
    """Verify the saved image against 4.00 and the in-camera backup worker's log."""
    if not full_path.is_file() or full_path.stat().st_size != NOR_FULL_SIZE:
        raise ValueError(f"Missing or incomplete 18 MiB NOR image at {full_path}")
    image = full_path.read_bytes()
    if len(image) != NOR_FULL_SIZE:
        raise ValueError(f"Incomplete read of {full_path}")

    print(f"     SHA-256: {sha256(image)}")
    states = set()
    for name, offset in NOR_SECTOR_OFFSETS.items():
        digest = md5(image[offset:offset + 0x1000])
        sector = manifest["stage1_sectors"][name]
        if digest == sector["stock_md5"]:
            state = "STOCK"
        elif digest == sector["patched_md5"]:
            state = "PATCHED"
        else:
            state = "UNEXPECTED"
        states.add(state)
        result = "UNEXPECTED" if state == "UNEXPECTED" else f"MATCH {state}"
        print(f"     Sector {name} (0x{offset:08X}) MD5: {digest} ({result})")
    if "UNEXPECTED" in states:
        raise ValueError("One or more Stage 1 sectors have an unexpected checksum.")
    if len(states) != 1:
        raise ValueError("Mixed STOCK and PATCHED sectors. The backup is not a consistent Stage 1 image.")

    # The worker truncates backup.log on start, then lists all part digests
    # and writes its completion marker only after the last part is copied.
    log = full_path.with_name("backup.log").read_bytes()
    lines = log.splitlines()
    if [line for line in lines if line.startswith(b"STATUS=")] != [b"STATUS=BACKUP_COMPLETE"]:
        raise ValueError("backup.log does not confirm a completed backup.")
    records = [line.split() for line in lines]
    for name, part in _nor_parts(image):
        path = b"/log/a1_nor_backup/" + name.encode("ascii")
        hashes = [fields[0] for fields in records if len(fields) == 2 and fields[1] == path]
        if hashes != [md5(part).encode("ascii")]:
            raise ValueError(f"Missing, duplicate or mismatched checksum for {name} in backup.log.")
    return image, log


def cmd_fetch_nor_backup() -> int:
    manifest = load_manifest()
    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M%S-%f")
    out_dir = BACKUPS_DIR / f"nor-18m-{stamp}"
    out_dir.mkdir(parents=True, exist_ok=False)

    readable = set(NOR_BKP_FILES.values())
    fetched = 0
    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=set())
        cf.preflight_ilce1_400()
        print("Downloading read-only NOR backup files from camera...")
        for name, rpath in NOR_BKP_FILES.items():
            data = cf.read(rpath)
            if data is not None:
                (out_dir / name).write_bytes(data)
                fetched += 1
                if name.startswith("nor_p"):
                    print(f"  fetched {name} ({len(data):,} B)")

    if fetched == 0:
        raise RuntimeError("No backup files found on camera (/log/a1_nor_backup/). Did you run backup-nor first?")

    parts = [out_dir / n for n in NOR_BKP_PARTS]
    if not all(p.is_file() and p.stat().st_size == NOR_PART_SIZE for p in parts):
        print(f"[ERROR] Incomplete NOR backup in {out_dir}. Stop before installation or cleanup.", file=sys.stderr)
        return 2
    full_path = out_dir / "nor_full_18m.bin"
    with full_path.open("xb") as output:
        for part in parts:
            output.write(part.read_bytes())
    try:
        _verify_nor_backup(full_path, manifest)
    except (ValueError, OSError) as exc:
        print(f"[ERROR] NOR backup verification failed: {exc}\n"
              f"Stop before installation or cleanup. Files preserved in {out_dir}", file=sys.stderr)
        return 2
    print(f"\n[OK] Verified 18 MiB NOR backup: {full_path}")
    print("\nNext (optional): free camera /log space with:")
    print(f'  python tools/a1_manager.py clean-nor-backup --verified-dir "{out_dir}"')
    return 0


def cmd_clean_nor_backup(verified_dir: Path) -> int:
    full_file = verified_dir / "nor_full_18m.bin"
    image, log = _verify_nor_backup(full_file, load_manifest())
    paths = set(NOR_BKP_FILES.values())
    removed = 0
    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=paths, deletable=paths)
        cf.preflight_ilce1_400()
        log_path = NOR_BKP_FILES["backup.log"]
        if cf.read(log_path) != log:
            raise RuntimeError("Camera backup.log differs from the verified copy. Nothing was deleted.")
        # Keep the log until last so an interrupted cleanup can be retried.
        for name, part in _nor_parts(image):
            removed += int(cf.delete_exact(NOR_BKP_FILES[name], sha256(part)))
        for name in NOR_BKP_SAMPLES:
            sample = verified_dir / name
            if sample.is_file():
                removed += int(cf.delete_exact(NOR_BKP_FILES[name], sha256(sample.read_bytes())))
        removed += int(cf.delete_exact(log_path, sha256(log)))
    print(f"[OK] Removed {removed} temporary NOR backup files from camera /log/a1_nor_backup/.")
    return 0


def cmd_install_stage1(auto_confirm: bool) -> int:
    manifest = load_manifest()
    patch_so = load_verified_artifact(manifest, "stage1_patch")
    _confirm_flash("STEP 1: Flash 3 OSPI NOR sectors (Stage 1 CP UIPC v4 Base)", auto_confirm)
    sdir = make_session_dir("install-stage1")

    readable = {STAGE1_PATCH_ACK, STAGE1_LOCK}
    deletable = {STAGE1_PATCH_ACK}

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=deletable)
        cf.preflight_ilce1_400()
        if cf.read(STAGE1_LOCK) is not None:
            raise RuntimeError("Stage 1 lock already exists in this boot session; battery-pull cold boot first.")
        ack_raw = cf.run_module_once(patch_so, STAGE1_PATCH_ACK, delete_receipt_after=False)
        (sdir / "patch-ack.txt").write_bytes(ack_raw)
        ack_txt = ack_raw.decode("utf-8", errors="replace")
        if "STATUS=SPAWNED" not in ack_txt:
            raise RuntimeError(f"Stage 1 patch refused/failed to spawn:\n{ack_txt}")

    _print_led_instructions("Stage 1 Install")
    return 0


def cmd_verify_stage1() -> int:
    manifest = load_manifest()
    verify_ro_so = load_verified_artifact(manifest, "stage1_verify_ro")
    verify_uipc_so = load_verified_artifact(manifest, "stage1_verify_uipc")
    sdir = make_session_dir("verify-stage1")

    readable = {STAGE1_VERIFY_RO, STAGE1_VERIFY_UIPC, STAGE1_LOCK, *STAGE1_LOGS.values()}
    deletable = {STAGE1_VERIFY_RO, STAGE1_VERIFY_UIPC}

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=deletable)
        cf.preflight_ilce1_400()

        print("[1/3] Fetching Stage 1 flash logs from /log/a1_stage1/...")
        logs_found = {}
        for name, rpath in STAGE1_LOGS.items():
            data = cf.read(rpath)
            if data is not None:
                (sdir / name).write_bytes(data)
                if name.endswith(".log"):
                    logs_found[name] = data.decode("utf-8", errors="replace")

        print("[2/3] Running read-only CP DMA + MMU verification...")
        ro_raw = cf.run_module_once(verify_ro_so, STAGE1_VERIFY_RO, delete_receipt_after=True)
        (sdir / "verify-ro.txt").write_bytes(ro_raw)
        ro_txt = ro_raw.decode("utf-8", errors="replace")

        ro_ok = (
            ("VERDICT=STAGE1_BASE_LOADED_RO_WBI2_ZERO" in ro_txt and "STATUS=OK " in ro_txt)
            or "VERDICT=STAGE1_BASE_LOADED_RO_WBI2_NONZERO" in ro_txt
        )
        uipc_ok = False
        uipc_txt = ""
        if ro_ok:
            print("[3/3] Running live RAM-only 5-probe UIPC v4 smoke test...")
            uipc_raw = cf.run_module_once(verify_uipc_so, STAGE1_VERIFY_UIPC, delete_receipt_after=True)
            (sdir / "verify-uipc.txt").write_bytes(uipc_raw)
            uipc_txt = uipc_raw.decode("utf-8", errors="replace")
            uipc_ok = "VERDICT=STAGE1_UIPC_V4_LIVE_OK" in uipc_txt and "STATUS=OK " in uipc_txt
        else:
            print("[3/3] Skipping live UIPC smoke test because read-only check did not see Stage 1 patched state.")

    print(f"\nSaved verification logs to: {sdir}")
    if "patch.log" in logs_found:
        tail = [ln for ln in logs_found["patch.log"].splitlines() if "STATUS=" in ln][-3:]
        for ln in tail:
            print(f"  patch.log : {ln}")
    if "restore.log" in logs_found:
        tail = [ln for ln in logs_found["restore.log"].splitlines() if "STATUS=" in ln][-3:]
        for ln in tail:
            print(f"  restore.log: {ln}")

    if ro_ok and uipc_ok:
        print("\n[PASS] Stage 1 CP UIPC v4 Base is installed, verified, and live-tested!")
        print("       Next step: python tools/a1_manager.py install-loader")
        return 0
    if "VERDICT=STOCK_CPAPP_PRESENT" in ro_txt:
        print("\n[INFO] Camera CP NOR is currently PURE STOCK 4.00.")
        return 0
    print("\n[FAIL] Stage 1 verification did not pass. Inspect files in:", sdir)
    return 2


def cmd_install_loader(auto_confirm: bool) -> int:
    manifest = load_manifest()
    step3_so = load_verified_artifact(manifest, "cardload_step3_place")
    _confirm_flash("STEP 2a: Place /usr/tool/libefence.so (remounts /usr ro after verification)", auto_confirm)
    sdir = make_session_dir("install-loader")

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable={CL_ADMIN_REPORT}, deletable={CL_ADMIN_REPORT})
        cf.preflight_ilce1_400()
        raw = cf.run_module_once(step3_so, CL_ADMIN_REPORT, delete_receipt_after=True)
        (sdir / "admin-report.txt").write_bytes(raw)
        txt = raw.decode("utf-8", errors="replace")

    print(txt)
    ok = (
        "VERDICT=STEP3_LIBEFENCE_PLACED_RO_VERIFIED" in txt
        or "VERDICT=STEP3_ALREADY_PLACED_OK" in txt
    )
    if not ok:
        raise RuntimeError(f"install-loader did not return expected PASS verdict. Saved report: {sdir}")
    print("\n[PASS] /usr/tool/libefence.so placed and /usr verified read-only!")
    print("  Next:")
    print("    1. Disconnect USB, power off, remove & reinsert battery (cold boot).")
    print("    2. Confirm camera boots normally into live view.")
    print("    3. Reconnect USB and run: python tools/a1_manager.py enable-loader")
    return 0


def cmd_enable_loader(auto_confirm: bool) -> int:
    manifest = load_manifest()
    step4_so = load_verified_artifact(manifest, "cardload_step4_enable")
    _confirm_flash("STEP 2b: Enable bootin.elf single-process card loader (/setting/mode/{preload,dmode})", auto_confirm)
    sdir = make_session_dir("enable-loader")

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable={CL_ADMIN_REPORT}, deletable={CL_ADMIN_REPORT})
        cf.preflight_ilce1_400()
        raw = cf.run_module_once(step4_so, CL_ADMIN_REPORT, delete_receipt_after=True)
        (sdir / "admin-report.txt").write_bytes(raw)
        txt = raw.decode("utf-8", errors="replace")

    print(txt)
    if "VERDICT=STEP4_BOOTIN_3P_ENABLED" not in txt:
        raise RuntimeError(f"enable-loader did not return STEP4_BOOTIN_3P_ENABLED. Saved report: {sdir}")
    print("\n[PASS] Card Auto-Loader is now ENABLED!")
    print("  Recommended quick sanity check:")
    print("    1. Disconnect USB, power off, remove & reinsert battery with NO plugin on card.")
    print("    2. Confirm camera boots cleanly as normal.")
    print("    3. Copy plugin files to your CFexpress/SD card using:")
    print("         python tools/a1_manager.py install-card X:/")
    print("    4. Insert the card and perform one battery-pull cold boot. Enjoy!")
    return 0


def cmd_install_card(drive_str: str, plugin_only: bool = False) -> int:
    manifest = load_manifest()
    root = normalize_drive_path(drive_str)
    if not root.is_dir():
        raise RuntimeError(f"Target card path does not exist: {root}")

    so_bytes = load_verified_artifact(manifest, "card_plugin_so")
    sha_bytes = load_verified_artifact(manifest, "card_plugin_sha")

    # Never silently delete user's .OFF marker; warn instead.
    for marker in ("A1PLUGIN.OFF", "PRECAP.OFF"):
        if (root / marker).exists():
            print(f"[WARN] {root / marker} exists! The plugin will stay disabled until you remove it.")

    (root / "A1PLUGIN.SO").write_bytes(so_bytes)
    (root / "A1PLUGIN.SHA").write_bytes(sha_bytes)
    print(f"Copied A1PLUGIN.SO ({len(so_bytes):,} B) and A1PLUGIN.SHA ({len(sha_bytes)} B) to {root}")

    if not plugin_only and manifest.get("ai_models"):
        models_dir = root / "A1MODELS"
        models_dir.mkdir(parents=True, exist_ok=True)
        copied = 0
        skipped = 0
        for name, meta in manifest["ai_models"].items():
            src = ROOT / meta["path"]
            if not src.is_file():
                raise FileNotFoundError(f"Missing required AI model: {meta['path']}")
            raw = src.read_bytes()
            if len(raw) != meta["size"] or sha256(raw) != meta["sha256"]:
                raise RuntimeError(f"INTEGRITY ERROR: local AI model {meta['path']} does not match manifest.json!")
            dst = models_dir / name
            if dst.is_file() and dst.stat().st_size == meta["size"] and sha256(dst.read_bytes()) == meta["sha256"]:
                skipped += 1
            else:
                dst.write_bytes(raw)
                copied += 1
        print(f"Synced A1MODELS/ ({len(manifest['ai_models'])} models: {copied} copied, {skipped} already up-to-date)")
        obsolete = [p.name for p in models_dir.iterdir() if p.is_file() and p.name.upper().endswith("_160.BIN")]
        if obsolete:
            print(f"[INFO] Obsolete *_160.BIN models detected in {models_dir} (no longer used by V2.00+): {', '.join(sorted(obsolete))}")
        card_verify.check_card(root, require_models=True)
    else:
        card_verify.check_card(root, require_models=False)

    print("Safely eject the card, insert into your ILCE-1, and perform one battery-pull cold boot.")
    return 0


def cmd_verify_card(drive_str: str, require_models: bool = False) -> int:
    card_verify.check_card(normalize_drive_path(drive_str), require_models=require_models)
    return 0


def cmd_toggle_card_off(drive_str: str, disable: bool) -> int:
    root = normalize_drive_path(drive_str)
    if not root.is_dir():
        raise RuntimeError(f"Target card path does not exist: {root}")
    off_file = root / "A1PLUGIN.OFF"
    legacy_off = root / "PRECAP.OFF"
    if disable:
        off_file.write_bytes(b"")
        print(f"[OK] Created {off_file} (0 bytes). Cold-booting with this card will skip loading the plugin.")
    else:
        removed = []
        for f in (off_file, legacy_off):
            if f.exists():
                f.unlink()
                removed.append(f.name)
        if removed:
            print(f"[OK] Removed disable marker(s): {', '.join(removed)}.")
        else:
            print(f"[INFO] No A1PLUGIN.OFF or PRECAP.OFF found in {root}.")
    return 0


def cmd_fetch_log() -> int:
    sdir = make_session_dir("fetch-log")
    readable = {PRECAP_LOG, PRECAP_STATUS, CL_CARD_LOG, AI_STEP3_STATUS, DCAL_DIAG}
    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=set())
        cf.preflight_ilce1_400()
        card_log = cf.read(CL_CARD_LOG)
        ap_log = cf.read(PRECAP_LOG)
        cp_stat = cf.read(PRECAP_STATUS)
        ai_stat = cf.read(AI_STEP3_STATUS)
        dcal_diag = cf.read(DCAL_DIAG)

    if card_log is not None:
        (sdir / "a1cardload.log").write_bytes(card_log)
        print("---- /tmp_wbshd/a1cardload.log ----")
        print(card_log.decode("utf-8", errors="replace").strip())

    if ap_log is not None:
        (sdir / "a1-cp-precap-log.bin").write_bytes(ap_log)
        decoded = decode_precap.decode_ap_log_bytes(ap_log)
        (sdir / "ap-log.json").write_text(json.dumps(decoded, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        recs = decoded.get("records", [])
        rounds = sum(1 for r in recs if r.get("kind") == "ROUND_END")
        commits = sum(1 for r in recs if r.get("kind") == "ROUND_END" and r.get("is_commit"))
        print(f"\n[OK] Decoded AP log ({len(ap_log):,} B, {len(recs)} records, {rounds} rounds / {commits} commits) -> {sdir / 'ap-log.json'}")
    else:
        print("\n[INFO] No /tmp_wbshd/a1-cp-precap-log.bin in RAM (plugin not loaded yet this boot).")

    if cp_stat is not None:
        (sdir / "a1-cp-precap-status.bin").write_bytes(cp_stat)
        decoded_st = decode_precap.decode_status_bytes(cp_stat)
        (sdir / "cp-status.json").write_text(json.dumps(decoded_st, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        status_txt = decode_precap.format_status_text(decoded_st)
        (sdir / "cp-status.txt").write_text(status_txt, encoding="utf-8")
        print("\n" + status_txt.strip())

    if ai_stat is not None:
        (sdir / "a1-p1-step3-status.bin").write_bytes(ai_stat)
        print(f"\n[OK] Saved V2 AI/RT runtime telemetry ({len(ai_stat):,} B) -> {sdir / 'a1-p1-step3-status.bin'}")

    if dcal_diag is not None:
        (sdir / "a1-dcal-diag.bin").write_bytes(dcal_diag)
        if len(dcal_diag) in (128, 212):
            import struct as _st
            def _s11(v: int) -> int:
                v &= 0x7FF
                return v - 0x800 if (v & 0x400) else v
            magic, ver, card_done, card_n, valid, enabled, cp_inst, fault, step, obs_pte, obs_site, ipc_seq, cp_ok, evf_act, sv_mask, app_seq, ipc_hits, dbg_732c, dbg_7328 = _st.unpack_from("<IIIiIIIIiIIIIIIIIII", dcal_diag, 0)
            sg = tuple(dcal_diag[76:79])
            hh = _st.unpack_from("<12I", dcal_diag, 80)
            print("\n---- /tmp_wbshd/a1-dcal-diag.bin ----")
            print(f"  magic=0x{magic:08x} v{ver} | card_done={card_done} card_n={card_n} valid={valid} enabled={enabled}")
            print(f"  cp_installed={cp_inst} fault={fault} install_step={step} obs_pte=0x{obs_pte:08x} obs_site={obs_site} ipc_seq={ipc_seq}")
            print(f"  cp_read_ok={cp_ok} evf_active={evf_act} stock_valid_mask=0x{sv_mask:04x} applied_seq={app_seq} ipc_hits={ipc_hits}")
            print(f"  dbg_lcd_732c=0x{dbg_732c:08x} dbg_mmio_7328=0x{dbg_7328:08x} stock_gain(R,G,B)={sg}")
            print(f"  hook_hits={list(hh)}")
            if len(dcal_diag) == 212:
                sm = _st.unpack_from("<9H", dcal_diag, 128)
                sm_cm = [[_s11(sm[col * 3 + row]) for col in range(3)] for row in range(3)]
                print(f"  stock_mtx2 raw={[f'0x{v:03x}' for v in sm]}")
                print(f"  stock_mtx2 s11(col-major M[row][col])={sm_cm}")
                gk = _st.unpack_from("<21H", dcal_diag, 146)
                for c, ch in enumerate("RGB"):
                    print(f"  stock_gam_key {ch} [0,8,15,23,27,36,40]={list(gk[c*7:(c+1)*7])}")
                m300 = _st.unpack_from("<6I", dcal_diag, 188)
                print(f"  dbg_mmio_7300..7314={[f'0x{v:08x}' for v in m300]}")
                mw = [
                    (m300[0] >> 16) & 0x7FF, m300[0] & 0x7FF,
                    (m300[1] >> 16) & 0x7FF, m300[1] & 0x7FF,
                    (m300[2] >> 16) & 0x7FF, m300[2] & 0x7FF,
                    (m300[3] >> 16) & 0x7FF, m300[3] & 0x7FF,
                    m300[4] & 0x7FF,
                ]
                mw_cm = [[_s11(mw[col * 3 + row]) for col in range(3)] for row in range(3)]
                print(f"  live_mtx2  s11(col-major M[row][col])={mw_cm} | 0xF42A7314=0x{m300[5]:08x}")
        else:
            print(f"\n[WARN] Saved unexpected a1-dcal-diag.bin ({len(dcal_diag)} B)")

    print(f"All files saved to: {sdir}")
    return 0


def cmd_uninstall_loader(auto_confirm: bool) -> int:
    manifest = load_manifest()
    uninst_so = load_verified_artifact(manifest, "cardload_uninstall")
    _confirm_flash("UNINSTALL 1/2: Remove Card Auto-Loader (/setting/mode + /usr/tool/libefence.so)", auto_confirm)
    sdir = make_session_dir("uninstall-loader")

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable={CL_ADMIN_REPORT}, deletable={CL_ADMIN_REPORT})
        cf.preflight_ilce1_400()
        raw = cf.run_module_once(uninst_so, CL_ADMIN_REPORT, delete_receipt_after=True)
        (sdir / "admin-report.txt").write_bytes(raw)
        txt = raw.decode("utf-8", errors="replace")

    print(txt)
    if "VERDICT=UNINSTALLED_100PCT_STOCK" in txt:
        print("\n[PASS] Card Auto-Loader completely removed and /usr verified read-only!")
        print("  To also restore the 3 Stage 1 CP NOR sectors to pure stock 4.00, run:")
        print("    python tools/a1_manager.py restore-stage1")
        return 0
    unlinked_ok = (
        ("UNLINK_DMODE_RC=0\n" in txt or "UNLINK_DMODE_RC=-2\n" in txt)
        and ("UNLINK_PRELOAD_RC=0\n" in txt or "UNLINK_PRELOAD_RC=-2\n" in txt)
        and "UNLINK_EFENCE_RC=0\n" in txt
        and "EFENCE_DIR_FSYNC_RC=0\n" in txt
        and "REMOUNT_RO_RC=-16\n" in txt
    )
    if unlinked_ok:
        print("\n[OK — COLD BOOT REQUIRED TO VERIFY /usr RO]")
        print("  All loader files (/setting/mode/{dmode,preload} & /usr/tool/libefence.so)")
        print("  were unlinked and synced to flash. REMOUNT_RO_RC=-16 (-EBUSY) is expected")
        print("  because the currently running im.elf still has libefence.so mapped in memory.")
        print("  Next:")
        print("    1. Disconnect USB, power off, remove & reinsert battery (cold boot).")
        print("    2. Reconnect USB and run `python tools/a1_manager.py status` to confirm")
        print("       Card Auto-Loader = STOCK and /usr = ro (healthy).")
        print("    3. Then run `python tools/a1_manager.py restore-stage1` if you also want")
        print("       to restore the 3 Stage 1 CP NOR sectors to pure stock 4.00.")
        return 0
    raise RuntimeError(f"uninstall-loader did not complete cleanly. Inspect: {sdir}")


def cmd_restore_stage1(auto_confirm: bool) -> int:
    manifest = load_manifest()
    restore_so = load_verified_artifact(manifest, "stage1_restore")
    _confirm_flash("UNINSTALL 2/2: Restore 3 OSPI NOR sectors back to PURE STOCK Sony 4.00", auto_confirm)
    sdir = make_session_dir("restore-stage1")

    readable = {STAGE1_RESTORE_ACK, STAGE1_LOCK}
    deletable = {STAGE1_RESTORE_ACK}

    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=readable, deletable=deletable)
        cf.preflight_ilce1_400()
        if cf.read(STAGE1_LOCK) is not None:
            raise RuntimeError("Stage 1 lock already exists in this boot session; battery-pull cold boot first.")
        ack_raw = cf.run_module_once(restore_so, STAGE1_RESTORE_ACK, delete_receipt_after=False)
        (sdir / "restore-ack.txt").write_bytes(ack_raw)
        ack_txt = ack_raw.decode("utf-8", errors="replace")
        if "STATUS=SPAWNED" not in ack_txt:
            raise RuntimeError(f"Stage 1 restore refused/failed to spawn:\n{ack_txt}")

    _print_led_instructions("Stage 1 Restore to Pure Stock 4.00")
    return 0


def cmd_cleanup() -> int:
    manifest = load_manifest()
    known_hashes = {meta["sha256"] for meta in manifest["artifacts"].values()}
    deletable = {
        transport.LIBRARY,
        STAGE1_VERIFY_RO,
        STAGE1_VERIFY_UIPC,
        CL_ADMIN_REPORT,
        NOR_BKP_PREFLIGHT,
        PRECAP_UNINSTALL,
    }
    with transport.live_camera() as cam:
        cf = transport.CameraFiles(cam, readable=deletable, deletable=deletable)
        cf.preflight_ilce1_400()
        cur = cf.read(transport.LIBRARY)
        removed_lib = False
        if cur is not None:
            h = sha256(cur)
            if h not in known_hashes:
                raise RuntimeError(f"Foreign /tmp/jiritsu/libJit.so ({h}) left untouched.")
            cf.delete_exact(transport.LIBRARY, h)
            removed_lib = True
        removed_receipts = [
            p.decode("ascii", "replace")
            for p in (STAGE1_VERIFY_RO, STAGE1_VERIFY_UIPC, CL_ADMIN_REPORT, NOR_BKP_PREFLIGHT)
            if cf.delete_path(p)
        ]
    print(f"[OK] Cleanup done. staging_removed={removed_lib}, receipts_removed={removed_receipts}")
    return 0


# ---------------------------------------------------------------------------
# Interactive Guided Wizard
# ---------------------------------------------------------------------------

def interactive_menu() -> int:
    manifest = load_manifest()
    while True:
        print("\n================================================================")
        print(f"  Sony ILCE-1 (4.00) All-in-One Plugin Manager ({manifest['plugin_version']})")
        print("  Pre-Capture · AI Subject AF · Full-Time DMF · Movie Eye AF")
        print("================================================================")
        print("  [Inspection & Preparation]")
        print("    1. Check USB connection / driver (usb-check)")
        print("    2. Check camera status (Stage 1 + Card-Loader) (status)")
        print("    3. Verify all local binaries & 19 AI models (manifest check)")
        print("  [Installation — Stock ILCE-1 4.00 in Order]")
        print("    4. (Optional) Start 18 MiB read-only NOR backup (backup-nor)")
        print("    5. (Optional) Download & verify NOR backup (fetch-nor-backup)")
        print("    6. Step 1  : Install Stage 1 CP Base (3 NOR sectors)")
        print("    7. Step 1b : Verify Stage 1 (after cold boot)")
        print("    8. Step 2a : Install Card Auto-Loader (/usr/tool/libefence.so)")
        print("    9. Step 2b : Enable Card Auto-Loader (after cold boot)")
        print(f"   10. Step 3  : Copy & verify {manifest['plugin_version']} plugin + 19 AI models to card")
        print("  [Card & Diagnostics]")
        print("   11. Verify plugin & AI models on memory card")
        print("   12. Temporarily disable plugin on card (create A1PLUGIN.OFF)")
        print("   13. Re-enable plugin on card (remove A1PLUGIN.OFF)")
        print("   14. Fetch & decode runtime logs from camera RAM")
        print("  [Full Uninstall -> Pure Stock 4.00]")
        print("   15. Uninstall 1/2 : Remove Card Auto-Loader")
        print("   16. Uninstall 2/2 : Restore Stage 1 NOR back to pure stock 4.00")
        print("   17. Clean temporary RAM staging files (cleanup)")
        print("    0. Exit")
        print("----------------------------------------------------------------")
        choice = input("Select option [0-17]: ").strip()
        if choice == "0" or choice.lower() in ("q", "quit", "exit"):
            return 0
        try:
            if choice == "1":
                cmd_usb_check()
            elif choice == "2":
                cmd_status()
            elif choice == "3":
                card_verify.check_manifest()
            elif choice == "4":
                cmd_backup_nor()
            elif choice == "5":
                result = cmd_fetch_nor_backup()
                if result:
                    return result
            elif choice == "6":
                cmd_install_stage1(auto_confirm=False)
            elif choice == "7":
                cmd_verify_stage1()
            elif choice == "8":
                cmd_install_loader(auto_confirm=False)
            elif choice == "9":
                cmd_enable_loader(auto_confirm=False)
            elif choice == "10":
                drv = input("Enter memory card drive letter or path (e.g. E or E:/): ").strip()
                cmd_install_card(drv)
            elif choice == "11":
                drv = input("Enter memory card drive letter or path (e.g. E or E:/): ").strip()
                cmd_verify_card(drv)
            elif choice == "12":
                drv = input("Enter memory card drive letter or path (e.g. E or E:/): ").strip()
                cmd_toggle_card_off(drv, disable=True)
            elif choice == "13":
                drv = input("Enter memory card drive letter or path (e.g. E or E:/): ").strip()
                cmd_toggle_card_off(drv, disable=False)
            elif choice == "14":
                cmd_fetch_log()
            elif choice == "15":
                cmd_uninstall_loader(auto_confirm=False)
            elif choice == "16":
                cmd_restore_stage1(auto_confirm=False)
            elif choice == "17":
                cmd_cleanup()
            else:
                print("Invalid selection.")
        except SystemExit as exc:
            print(f"[INFO] {exc}")
        except Exception as exc:
            print(f"\n[ERROR] {exc}")
            if choice in ("4", "5"):
                return 1


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        prog="a1_manager.py",
        description="Sony ILCE-1 (Gen-1, 4.00) All-in-One Plugin Manager (Pre-Capture · AI Subject AF · Full-Time DMF · Movie Eye AF)",
    )
    sub = ap.add_subparsers(dest="cmd")

    sub.add_parser("usb-check", help="List connected Sony USB devices")
    sub.add_parser("status", help="Read-only inspection of Stage 1 NOR & Card-Loader status")
    sub.add_parser("backup-nor", help="Start optional read-only 18 MiB NOR backup on camera")
    sub.add_parser("fetch-nor-backup", help="Download & verify 18 MiB NOR backup into backups/")

    p_cnb = sub.add_parser("clean-nor-backup", help="Delete camera /log/a1_nor_backup/* after local verification")
    p_cnb.add_argument("--verified-dir", type=Path, required=True)

    for name, help_txt in (
        ("install-stage1", "Step 1: Flash 3-sector Stage 1 CP UIPC v4 base"),
        ("install-loader", "Step 2a: Place /usr/tool/libefence.so"),
        ("enable-loader", "Step 2b: Enable /setting/mode/{preload,dmode=3p}"),
        ("uninstall-loader", "Uninstall 1/2: Remove Card Auto-Loader"),
        ("restore-stage1", "Uninstall 2/2: Restore 3 OSPI NOR sectors back to pure stock 4.00"),
    ):
        p = sub.add_parser(name, help=help_txt)
        p.add_argument("--yes-i-accept-flash-risk", action="store_true", help="Skip interactive YES confirmation")

    sub.add_parser("verify-stage1", help="Fetch Stage 1 logs + run RO & live UIPC v4 verification")

    p_ic = sub.add_parser("install-card", help="Step 3: Copy A1PLUGIN.SO + A1PLUGIN.SHA + A1MODELS/ (19 models) to card & verify")
    p_ic.add_argument("drive", help="Card drive letter or mount path (e.g. E: or /Volumes/UNTITLED)")
    p_ic.add_argument("--plugin-only", action="store_true", help="Copy only A1PLUGIN.SO + A1PLUGIN.SHA (skip A1MODELS/)")

    p_vc = sub.add_parser("verify-card", help="Verify A1PLUGIN.SO + A1PLUGIN.SHA (+ A1MODELS/) on a memory card")
    p_vc.add_argument("drive", help="Card drive letter or mount path (e.g. E: or /Volumes/UNTITLED)")
    p_vc.add_argument("--require-models", action="store_true", help="Fail if A1MODELS/ is missing")

    for name, help_txt in (
        ("disable-card", "Create A1PLUGIN.OFF on a memory card"),
        ("enable-card", "Remove A1PLUGIN.OFF / PRECAP.OFF on a memory card"),
    ):
        p = sub.add_parser(name, help=help_txt)
        p.add_argument("drive", help="Card drive letter or mount path (e.g. E: or /Volumes/UNTITLED)")

    sub.add_parser("fetch-log", help="Download & decode runtime logs from camera RAM")
    sub.add_parser("cleanup", help="Exact-hash cleanup of temporary RAM staging files")
    return ap


def main(argv: list[str] | None = None) -> int:
    ap = build_parser()
    args = ap.parse_args(argv)
    if args.cmd is None:
        return interactive_menu()
    try:
        if args.cmd == "usb-check":
            return cmd_usb_check()
        if args.cmd == "status":
            return cmd_status()
        if args.cmd == "backup-nor":
            return cmd_backup_nor()
        if args.cmd == "fetch-nor-backup":
            return cmd_fetch_nor_backup()
        if args.cmd == "clean-nor-backup":
            return cmd_clean_nor_backup(args.verified_dir)
        if args.cmd == "install-stage1":
            return cmd_install_stage1(args.yes_i_accept_flash_risk)
        if args.cmd == "verify-stage1":
            return cmd_verify_stage1()
        if args.cmd == "install-loader":
            return cmd_install_loader(args.yes_i_accept_flash_risk)
        if args.cmd == "enable-loader":
            return cmd_enable_loader(args.yes_i_accept_flash_risk)
        if args.cmd == "install-card":
            return cmd_install_card(args.drive, plugin_only=args.plugin_only)
        if args.cmd == "verify-card":
            return cmd_verify_card(args.drive, require_models=args.require_models)
        if args.cmd == "disable-card":
            return cmd_toggle_card_off(args.drive, disable=True)
        if args.cmd == "enable-card":
            return cmd_toggle_card_off(args.drive, disable=False)
        if args.cmd == "fetch-log":
            return cmd_fetch_log()
        if args.cmd == "uninstall-loader":
            return cmd_uninstall_loader(args.yes_i_accept_flash_risk)
        if args.cmd == "restore-stage1":
            return cmd_restore_stage1(args.yes_i_accept_flash_risk)
        if args.cmd == "cleanup":
            return cmd_cleanup()
        return 1
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
