#!/usr/bin/env python3
"""
Zero-dependency offline verifier for Sony-A1-Plugin (ILCE-1 Gen-1, Firmware 4.00).

Uses only Python 3.9+ standard library. Never accesses USB or modifies any files.

Usage:
  python tools/verify.py manifest
  python tools/verify.py card card-files
  python tools/verify.py card X:/
  python tools/verify.py card X:/ --require-models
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
    ok_art = 0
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
        ok_art += 1

    ok_models = 0
    for name, meta in manifest.get("ai_models", {}).items():
        p = ROOT / meta["path"]
        if not p.is_file():
            raise ValueError(f"Missing AI model [{name}]: {meta['path']}")
        raw = p.read_bytes()
        if len(raw) != meta["size"]:
            raise ValueError(f"AI model size mismatch [{name}]: expected {meta['size']}, got {len(raw)}")
        actual = hashlib.sha256(raw).hexdigest()
        if actual != meta["sha256"]:
            raise ValueError(f"AI model SHA-256 mismatch [{name}]: expected {meta['sha256']}, got {actual}")
        ok_models += 1

    total = ok_art + ok_models
    print(
        f"PASS: All {total}/{total} files match manifest.json "
        f"({ok_art} firmware/plugin artifacts + {ok_models} AI models)."
    )
    return total


def check_card(root: Path, require_models: bool = False) -> None:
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

    ai_models = manifest.get("ai_models", {})
    models_dir = entries.get("A1MODELS")
    if models_dir is not None and models_dir.is_dir():
        model_entries = {p.name.upper(): p for p in models_dir.iterdir() if p.is_file()}
        checked = 0
        for name, meta in ai_models.items():
            fp = model_entries.get(name.upper())
            if fp is None:
                raise ValueError(f"Missing AI model in {models_dir}: {name}")
            raw = fp.read_bytes()
            if len(raw) != meta["size"]:
                raise ValueError(f"AI model {name} size mismatch: expected {meta['size']} B, got {len(raw)} B")
            actual = hashlib.sha256(raw).hexdigest()
            if actual != meta["sha256"]:
                raise ValueError(f"AI model {name} SHA-256 mismatch: expected {meta['sha256']}, got {actual}")
            checked += 1
        print(
            f"PASS: {root} contains valid {manifest['plugin_version']} "
            f"A1PLUGIN.SO + A1PLUGIN.SHA + {checked}/{len(ai_models)} AI models in A1MODELS/ (no disable markers)."
        )
    elif require_models:
        raise ValueError(
            f"Missing A1MODELS/ directory in {root}. "
            "Run `python tools/a1_manager.py install-card <DRIVE>` to install the full AI model pack."
        )
    else:
        print(
            f"PASS: {root} contains valid {manifest['plugin_version']} A1PLUGIN.SO + A1PLUGIN.SHA (no disable markers).\n"
            f"INFO: A1MODELS/ not found in {root} — Pre-Capture, Movie Eye AF & Full-Time DMF work normally; "
            "copy A1MODELS/ (19 models) to enable Subject AI Recognition."
        )


def main() -> int:
    ap = argparse.ArgumentParser(description="Offline integrity checker for Sony-A1-Plugin")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("manifest", help="Verify all prebuilt binaries, card-files, and AI models against firmware/manifest.json")
    p_card = sub.add_parser("card", help="Verify A1PLUGIN.SO + A1PLUGIN.SHA (+ A1MODELS/) in a folder or card root (e.g. X:/)")
    p_card.add_argument("path", type=Path)
    p_card.add_argument("--require-models", action="store_true", help="Fail if A1MODELS/ (19 AI models) is absent")
    args = ap.parse_args()
    try:
        if args.cmd == "manifest":
            check_manifest()
        else:
            check_card(args.path, require_models=args.require_models)
        return 0
    except (OSError, ValueError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
