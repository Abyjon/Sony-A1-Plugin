#!/usr/bin/env python3
"""Verify all 13 DCAL hook preimages against real ILCE-1 4.00 NOR and decode all 13 Thumb-2 branches."""
from __future__ import annotations

import os
import re
import struct
import sys
from pathlib import Path

BASE_OFF = 0x200000
BASE_VA = 0x108000
DEFAULT_HDR = Path(__file__).resolve().parent.parent / "src" / "unified" / "build" / "dcal_blob.h"


def _find_default_nor() -> Path | None:
    env_val = os.environ.get("A1_NOR_BIN", "").strip()
    if env_val:
        return Path(env_val)
    repo_root = Path(__file__).resolve().parent.parent
    candidates: list[Path] = []
    for base in (repo_root, repo_root.parent / "Sony-A1-Plugin"):
        bdir = base / "backups"
        if bdir.is_dir():
            candidates.extend(bdir.glob("nor-18m-*/nor_full_18m.bin"))
    matches = sorted((p for p in candidates if p.is_file()), key=lambda p: p.parent.name)
    return matches[-1] if matches else None


def decode_thumb_branch(from_va: int, word: int) -> tuple[bool, int]:
    hw1 = word & 0xFFFF
    hw2 = (word >> 16) & 0xFFFF
    if (hw1 & 0xF800) != 0xF000 or (hw2 & 0x9000) != 0x9000:
        raise ValueError(f"Not a Thumb-2 BL/B.W at {from_va:#x}: {word:#010x}")
    link = (hw2 & 0x4000) != 0
    s = (hw1 >> 10) & 1
    imm10 = hw1 & 0x3FF
    j1 = (hw2 >> 13) & 1
    j2 = (hw2 >> 11) & 1
    imm11 = hw2 & 0x7FF
    i1 = 1 ^ (j1 ^ s)
    i2 = 1 ^ (j2 ^ s)
    imm = (s << 24) | (i1 << 23) | (i2 << 22) | (imm10 << 12) | (imm11 << 1)
    if s:
        imm -= 1 << 25
    return link, (from_va + 4 + imm) & 0xFFFFFFFF


def main() -> int:
    nor_path = Path(sys.argv[1]) if len(sys.argv) > 1 else _find_default_nor()
    if nor_path is None or not nor_path.is_file():
        raise SystemExit(
            "Usage: verify_dcal_build.py <path/to/nor_full_18m.bin> [dcal_blob.h] (or set A1_NOR_BIN)"
        )
    hdr_path = Path(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_HDR
    nor = nor_path.read_bytes()
    hdr = hdr_path.read_text(encoding="utf-8")

    pat = re.compile(
        r"\{\s*0x([0-9A-Fa-f]+)u,\s*0x([0-9A-Fa-f]+)u,\s*0x([0-9A-Fa-f]+)u\s*\},\s*/\*\s*(\S+)\s*->\s*(\S+)\s*\(0x([0-9A-Fa-f]+)\)\s*\*/"
    )
    entries = pat.findall(hdr)
    if len(entries) != 13:
        raise RuntimeError(f"Expected 13 hook entries in {hdr_path}, got {len(entries)}")

    for va_s, exp_s, br_s, name, sym, sym_s in entries:
        va = int(va_s, 16)
        exp = int(exp_s, 16)
        br = int(br_s, 16)
        sym_va = int(sym_s, 16)

        off = BASE_OFF + (va - BASE_VA)
        actual = struct.unpack_from("<I", nor, off)[0]
        if actual != exp:
            raise RuntimeError(f"NOR mismatch {name} @ {va:#x}: header={exp:#010x} nor={actual:#010x}")

        link, tgt = decode_thumb_branch(va, br)
        want_link = (name != "IPC_RX")
        if link != want_link:
            raise RuntimeError(f"Branch link mismatch {name}: got link={link} want={want_link}")
        if tgt != sym_va:
            raise RuntimeError(f"Branch target mismatch {name}: decoded={tgt:#010x} sym={sym_va:#010x}")
        if not (0x0011A000 <= tgt < 0x0011B000):
            raise RuntimeError(f"Branch target out of Page 5 range {name}: {tgt:#010x}")

        kind = "BL " if link else "B.W"
        print(f"OK {name:12s} @ {va:#010x}: preimage={exp:#010x} -> {kind} {tgt:#010x} ({sym})")

    print(f"\nPASS: All {len(entries)}/13 preimages match NOR and all branches decode cleanly into Page 5.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
