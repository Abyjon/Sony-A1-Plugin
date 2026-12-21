#!/usr/bin/env python3
"""
Zero-dependency offline verifier for Sony-A1-PreCapture (ILCE-1 Gen-1, Firmware 4.00).

Uses only Python 3.9+ standard library. Never accesses USB or modifies any files.

Usage:
  python tools/verify.py manifest
  python tools/verify.py card card-files
  python tools/verify.py card X:/
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST_PATH = ROOT / "firmware" / "manifest.json"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def load_manifest() -> dict:
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def check_manifest() -> int:
    manifest = load_manifest()
    ok = 0
    for key, meta in manifest["artifacts"].items():
        p = ROOT / meta["path"]
        if not p.is_file():
            raise ValueError(f"Missing artifact [{key}]: {meta['path']}")
        raw = p.read_bytes()
        if len(raw) != meta["size"]:
            raise ValueError(f"Size mismatch [{key}]: expected {meta['size']}, got {len(raw)}")
        actual = hashlib.sha256(raw).hexdigest()
        if actual != meta["sha256"]:
            raise ValueError(f"SHA-256 mismatch [{key}]: expected {meta['sha256']}, got {actual}")
        ok += 1
    print(f"PASS: All {ok}/{ok} firmware & card-files artifacts match manifest.json.")
    return ok


def check_card(root: Path) -> None:
    if not root.is_dir():
        raise ValueError(f"Card root directory does not exist: {root}")
    manifest = load_manifest()
    so_meta = manifest["artifacts"]["card_plugin_so"]
    sha_meta = manifest["artifacts"]["card_plugin_sha"]
    expected_so_hash = so_meta["sha256"]

    entries = {p.name.upper(): p for p in root.iterdir()}
    for marker in ("A1PLUGIN.OFF", "PRECAP.OFF"):
        if marker in entries:
            raise ValueError(
                f"Disable marker found on card: {marker}. "
                "Remove it (or run `python tools/a1_manager.py enable-card <DRIVE>`) to re-enable the plugin."
            )

    for fname, expected_size in (("A1PLUGIN.SO", so_meta["size"]), ("A1PLUGIN.SHA", sha_meta["size"])):
        fp = entries.get(fname)
        if fp is None or not fp.is_file():
            raise ValueError(f"Missing {fname} in {root}")
        raw = fp.read_bytes()
        if len(raw) != expected_size:
            raise ValueError(f"{fname} size mismatch: expected {expected_size} B, got {len(raw)} B")
        if fname == "A1PLUGIN.SO":
            actual = hashlib.sha256(raw).hexdigest()
            if actual != expected_so_hash:
                raise ValueError(f"A1PLUGIN.SO SHA-256 mismatch: expected {expected_so_hash}, got {actual}")
        else:
            expected_bytes = (expected_so_hash + "\n").encode("ascii")
            if raw != expected_bytes:
                raise ValueError(
                    "A1PLUGIN.SHA content mismatch (must be exact 64 lowercase hex chars + single Unix LF, 65 bytes total)."
                )

    print(f"PASS: {root} contains valid {manifest['plugin_version']} A1PLUGIN.SO + A1PLUGIN.SHA (no disable markers).")


def main() -> int:
    ap = argparse.ArgumentParser(description="Offline integrity checker for Sony-A1-PreCapture")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("manifest", help="Verify all prebuilt binaries and card-files against firmware/manifest.json")
    p_card = sub.add_parser("card", help="Verify A1PLUGIN.SO + A1PLUGIN.SHA in a folder or card root (e.g. X:/)")
    p_card.add_argument("path", type=Path)
    args = ap.parse_args()
    try:
        if args.cmd == "manifest":
            check_manifest()
        else:
            check_card(args.path)
        return 0
    except (OSError, ValueError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
