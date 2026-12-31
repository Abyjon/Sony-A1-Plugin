#!/usr/bin/env python3
"""
Self-contained open-source build script for Sony-A1-Plugin V2.60 (A1PLUGIN.SO).
Requires only Python 3.9+ (standard library only) and Zig (zig cc / zig ld.lld).
Zero proprietary firmware files or external Python packages required.

Usage:
  python src/unified/build.py
  python src/unified/build.py --zig /path/to/zig --out src/unified/build
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

UNIFIED_DIR = Path(__file__).resolve().parent
SRC_DIR = UNIFIED_DIR.parent
REPO_ROOT = SRC_DIR.parent

AP_DIR = UNIFIED_DIR / "ap"
CP_PRECAP_DIR = SRC_DIR / "precap" / "cp_precap"
CP_PRECAP_AWB_DIR = UNIFIED_DIR / "cp_precap_awb"
CP_AI_DIR = UNIFIED_DIR / "cp_ai_p1"
CP_H10_DIR = UNIFIED_DIR / "cp_h10"
CP_FL23_DIR = UNIFIED_DIR / "cp_fl23"
CP_R21_DIR = UNIFIED_DIR / "cp_r21"
CP_DCAL_DIR = UNIFIED_DIR / "cp_dcal"

# Verified ILCE-1 (Gen-1) Official Firmware 4.00 CP Virtual Addresses & Constants
PRECAP_CODE_VA = 0x0010A000
AI_CODE_VA = 0x0010B000
H10_CODE_VA = 0x00113000
FL23_CODE_VA = 0x00114000
R21_CODE_VA = 0x00118000
DCAL_CODE_VA = 0x0011A000

DCAL_HOOKS = (
    ("CHROMA4Q",    0x004B833E, 0xF64EF20F, "dcal_hook_chroma4q",    True),
    ("ENH_EN",      0x004B7F2A, 0xF10EF210, "dcal_hook_enh_en",      True),
    ("ENH8",        0x004B7F32, 0xF115F210, "dcal_hook_enh8",        True),
    ("YCC2RGB",     0x004B8DDA, 0xF1EEF20F, "dcal_hook_ycc2rgb",     True),
    ("CABC_EN",     0x004B7668, 0xF036F211, "dcal_hook_cabc_en",     True),
    ("CABC_MODE",   0x004B7672, 0xF0A2F211, "dcal_hook_cabc_mode",   True),
    ("CABC_P4",     0x004B767A, 0xF081F211, "dcal_hook_cabc_p4",     True),
    ("CABC_SUB_EN", 0x00AC3402, 0xF974F005, "dcal_hook_cabc_sub_en", True),
    ("CABC_SUB6",   0x00AC3426, 0xF96DF005, "dcal_hook_cabc_sub6",   True),
    ("RGB_GAIN",    0x00AC33EE, 0xFAC4F005, "dcal_hook_gain",        True),
    ("MTX2",        0x004B7EF4, 0xF56AF210, "dcal_hook_mtx2",        True),
    ("GAMMA",       0x004B7F04, 0xF5E2F210, "dcal_hook_gamma",       True),
    ("IPC_RX",      0x0041F006, 0xD1082802, "dcal_hook_ipc_rx",      False),
)

PRECAP_AWB_SITE = 0x006CA5C4
PRECAP_AWB_ORIG = 0xAF03B5F0
PRECAP_AWB_STUB = 0x0010A084
PRECAP_ID_FNVS = (
    0xA68749C8F596278F,
    0x4CC378400B453B96,
    0xA37A80FE8195951B,
    0x8D948E293C21ECE9,
)

PRECAP_HOOKS = (
    ("AWB", PRECAP_AWB_SITE, PRECAP_AWB_ORIG, PRECAP_AWB_STUB, False),
    ("STAGE", 0x003EFB52, 0xF3CFF211, 0x0010A000, True),
    ("LDE", 0x003EC832, 0xF196F223, 0x0010A040, True),
)

AI_HOOKS = (
    ("H1", 0x00287406, 0xFABBF000, "stub_moni", True),
    ("H2", 0x0074AAC4, 0x680168C0, "stub_guide", False),
    ("H3", 0x008D4400, 0x1034F2C0, "stub_ring2_latest", False),
    ("H4", 0x008D441C, 0xF94EF000, "stub_ring2_by_id", True),
    ("H5", 0x008D4510, 0x1002FB00, "stub_human_latest", False),
    ("H6", 0x008D4524, 0xFA5DF000, "stub_human_by_id", True),
    ("H7", 0x0028741C, 0xFBC2F000, "stub_moni_human", True),
    ("H8", 0x00379D78, 0x0034F105, "stub_af", False),
    ("H9", 0x00302BAC, 0xAF02B5B0, "stub_yc", False),
)

H10_SITE_VA = 0x0073F5C8
H10_SITE_ORIG_U32 = 0xAF03B5F0
BUTTON_SITE_VA = 0x003CFC80
BUTTON_SITE_ORIG_U32 = 0xB364D117
FOCUS_SITE_VA = 0x009D3110
FOCUS_SITE_ORIG_U32 = 0x46296820
R6_SITE_VA = 0x0091B58C
R11_SITE_VA = 0x0097CA48
R16_SITE_VA = 0x0090B54C
FTDMF_HOOKS = (
    ("FD1", 0x008A677C, 0xF9F1F0B4, "stub_fd1_m19c"),
    ("FD2", 0x00353220, 0xF278F156, "stub_fd2_hud"),
    ("FD3", 0x008A8AD4, 0xFB46F09F, "stub_fd3_12e"),
    ("FD4", 0x0098F1C4, 0xFA4AF7F7, "stub_fd4_tlv7"),
    ("FD5", 0x00A2A798, 0xFFB9F788, "stub_fd5_snap"),
    ("FD6", 0x008B3358, 0xF6CCF69F, "stub_fd6_pre_3530f4"),
)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def fnv1a_64(data: bytes) -> int:
    h = 14695981039346656037
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def encode_thumb_branch(from_va: int, to_va: int, link: bool) -> int:
    off = to_va - (from_va + 4)
    if not (-(1 << 24) <= off < (1 << 24) and (off & 1) == 0):
        raise ValueError(f"Thumb branch out of range: {from_va:#x} -> {to_va:#x}")
    s = (off >> 24) & 1
    i1 = (off >> 23) & 1
    i2 = (off >> 22) & 1
    j1 = (~(i1 ^ s)) & 1
    j2 = (~(i2 ^ s)) & 1
    imm10 = (off >> 12) & 0x3FF
    imm11 = (off >> 1) & 0x7FF
    hw1 = 0xF000 | (s << 10) | imm10
    hw2 = (0xD000 if link else 0x9000) | (j1 << 13) | (j2 << 11) | imm11
    return hw1 | (hw2 << 16)


def parse_elf32(elf_path: Path) -> tuple[dict[str, tuple[int, bytes]], list[tuple[int, bytes]], dict[str, int]]:
    """Minimal stdlib-only ELF32-LE reader for sections, PT_LOAD segments, and symtab."""
    raw = elf_path.read_bytes()
    if raw[:5] != b"\x7fELF\x01":
        raise RuntimeError(f"Not an ELF32 file: {elf_path}")
    e_phoff, e_shoff = struct.unpack_from("<II", raw, 28)
    e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHHHH", raw, 42)

    sh_entries = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_entries.append(struct.unpack_from("<IIIIIIIIII", raw, off))

    shstr_off = sh_entries[e_shstrndx][4]
    shstr_size = sh_entries[e_shstrndx][5]
    shstr = raw[shstr_off : shstr_off + shstr_size]

    def read_cstr(blob: bytes, idx: int) -> str:
        end = blob.find(b"\x00", idx)
        return blob[idx : (end if end >= 0 else len(blob))].decode("utf-8", errors="replace")

    sections: dict[str, tuple[int, bytes]] = {}
    symbols: dict[str, int] = {}
    for sh_name, sh_type, _flags, sh_addr, sh_offset, sh_size, sh_link, _info, _align, sh_entsize in sh_entries:
        name = read_cstr(shstr, sh_name)
        data = b"" if sh_type == 8 else raw[sh_offset : sh_offset + sh_size]
        sections[name] = (sh_addr, data)
        if sh_type == 2 and sh_entsize >= 16:  # SHT_SYMTAB
            str_off = sh_entries[sh_link][4]
            str_size = sh_entries[sh_link][5]
            strtab = raw[str_off : str_off + str_size]
            for pos in range(sh_offset, sh_offset + sh_size, sh_entsize):
                st_name, st_value, _st_size, _st_info, _st_other, _st_shndx = struct.unpack_from("<IIIBBH", raw, pos)
                sname = read_cstr(strtab, st_name)
                if sname:
                    symbols[sname] = st_value

    loads: list[tuple[int, bytes]] = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_offset, p_vaddr, _p_paddr, p_filesz, _p_memsz, _p_flags, _p_align = struct.unpack_from("<IIIIIIII", raw, off)
        if p_type == 1 and p_filesz > 0:  # PT_LOAD
            loads.append((p_vaddr, raw[p_offset : p_offset + p_filesz]))
    loads.sort(key=lambda x: x[0])
    return sections, loads, symbols


def flatten_loads(loads: list[tuple[int, bytes]], expected_base: int) -> bytes:
    if not loads or loads[0][0] != expected_base:
        got = f"{loads[0][0]:#x}" if loads else "none"
        raise RuntimeError(f"Expected PT_LOAD base {expected_base:#x}, got {got}")
    out = bytearray()
    for va, data in loads:
        gap = va - (expected_base + len(out))
        if gap < 0:
            raise RuntimeError(f"Overlapping PT_LOAD at {va:#x}")
        if gap > 0:
            out.extend(b"\x00" * gap)
        out.extend(data)
    return bytes(out)


def strip_elf64_debug_sections(so_path: Path) -> None:
    """Drop non-allocated .debug_* payloads while preserving .symtab and all PT_LOAD data."""
    raw = so_path.read_bytes()
    if raw[:5] != b"\x7fELF\x02":
        raise RuntimeError(f"Not an ELF64 file: {so_path}")
    e_phoff, e_shoff = struct.unpack_from("<QQ", raw, 32)
    e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHHHH", raw, 54)
    if e_shentsize != 64:
        raise RuntimeError(f"Unexpected ELF64 shdr size: {e_shentsize}")

    shdrs = [
        struct.unpack_from("<IIQQQQIIQQ", raw, e_shoff + i * 64)
        for i in range(e_shnum)
    ]
    shstr_off, shstr_size = shdrs[e_shstrndx][4], shdrs[e_shstrndx][5]
    shstr = raw[shstr_off : shstr_off + shstr_size]

    def read_cstr(blob: bytes, idx: int) -> str:
        end = blob.find(b"\x00", idx)
        return blob[idx : (end if end >= 0 else len(blob))].decode("utf-8", errors="replace")

    names = [read_cstr(shstr, s[0]) for s in shdrs]
    debug_starts = [s[4] for n, s in zip(names, shdrs) if n.startswith(".debug_") and s[5] > 0]
    if not debug_starts:
        return
    symtab_idx = names.index(".symtab")
    lo = min(debug_starts)
    hi = shdrs[symtab_idx][4]
    if not (hi > lo and e_shoff >= hi):
        raise RuntimeError(f"Unexpected .debug_* layout: lo={lo:#x}, hi={hi:#x}, e_shoff={e_shoff:#x}")

    for i in range(e_phnum):
        p_off = e_phoff + i * e_phentsize
        _p_type, _p_flags, p_offset, _p_vaddr, _p_paddr, p_filesz = struct.unpack_from("<IIQQQQ", raw, p_off)
        if p_offset + p_filesz > lo:
            raise RuntimeError(f"Segment {i} overlaps .debug_* region ({p_offset + p_filesz:#x} > {lo:#x})")

    lo8 = (lo + 7) & ~7
    delta = hi - lo8
    out = bytearray(raw[:lo] + bytes(lo8 - lo) + raw[hi:])
    new_shoff = e_shoff - delta
    struct.pack_into("<Q", out, 40, new_shoff)

    for i, (name, sh) in enumerate(zip(names, shdrs)):
        sh_flags, sh_offset, sh_size = sh[2], sh[4], sh[5]
        at = new_shoff + i * 64 + 24
        if lo <= sh_offset < hi:
            if not (name.startswith(".debug_") and (sh_flags & 7) == 0 and sh_offset + sh_size <= hi):
                raise RuntimeError(f"Non-debug section inside stripped span: {name}")
            struct.pack_into("<QQ", out, at, lo8, 0)
        elif sh_offset >= hi:
            struct.pack_into("<Q", out, at, sh_offset - delta)

    so_path.write_bytes(bytes(out))


def audit_elf64_so(so_path: Path) -> dict[str, object]:
    raw = so_path.read_bytes()
    if raw[:5] != b"\x7fELF\x02":
        raise RuntimeError(f"Not an ELF64 file: {so_path}")
    if len(raw) > 1048576:
        raise RuntimeError(f"A1PLUGIN.SO exceeds 1 MiB loader limit: {len(raw)} bytes")
    for bad in (b"nflasha5", b"ud_cp_firmup", b"ud_wbi_drop", b"udtrcp"):
        if bad in raw:
            raise RuntimeError(f"Forbidden flash token {bad!r} found in {so_path}")
    e_phoff = struct.unpack_from("<Q", raw, 32)[0]
    e_phentsize, e_phnum = struct.unpack_from("<HH", raw, 54)
    rwx = 0
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", raw, off)
        if p_type == 1 and (p_flags & 3) == 3:  # PT_LOAD with W+X
            rwx += 1
    if rwx != 0:
        raise RuntimeError(f"ELF64 has {rwx} RWX PT_LOAD segments")
    return {"size": len(raw), "sha256": sha256_hex(raw), "rwx": rwx}


def find_zig(explicit: str | None) -> Path:
    candidates: list[Path] = []
    if explicit:
        candidates.append(Path(explicit))
    if os.environ.get("ZIG"):
        candidates.append(Path(os.environ["ZIG"]))
    which = shutil.which("zig")
    if which:
        candidates.append(Path(which))
    # Workspace development fallback
    candidates.append(REPO_ROOT.parent / "sony-a1-4.00-research" / "build-tools" / "ziglang" / "zig.exe")
    for c in candidates:
        if c.is_file():
            return c.resolve()
    raise FileNotFoundError(
        "Could not find `zig`. Install Zig (https://ziglang.org/download/) and ensure `zig` is in PATH, "
        "or pass `--zig /path/to/zig`."
    )


def run_zig(zig: Path, args: list[str], cache_dir: Path) -> None:
    cache_dir.mkdir(parents=True, exist_ok=True)
    env = dict(
        os.environ,
        ZIG_GLOBAL_CACHE_DIR=str(cache_dir),
        ZIG_LOCAL_CACHE_DIR=str(cache_dir),
        TEMP=str(cache_dir),
        TMP=str(cache_dir),
    )
    res = subprocess.run([str(zig), *args], capture_output=True, text=True, env=env)
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {zig.name} {' '.join(args)}\n"
            f"STDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}"
        )


def fmt_c_array(name: str, data: bytes) -> str:
    lines = [f"static const unsigned char {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i : i + 16]) + ",")
    lines.append("};")
    return "\n".join(lines)


def build_cp_page0(zig: Path, out: Path, cache: Path) -> tuple[bytes, bytes]:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Os", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror",
        "-DPRECAP_AWB_FIRST_KEPT", "-fno-inline-functions", "-fno-strict-aliasing",
        "-I", str(CP_PRECAP_DIR),
    ]
    srcs = [CP_PRECAP_DIR / "stubs.S", CP_PRECAP_AWB_DIR / "awb.S", CP_PRECAP_DIR / "engine.c"]
    objs = []
    for src in srcs:
        obj = out / f"cp0_{src.stem}.o"
        run_zig(zig, flags + ["-c", str(src), "-o", str(obj)], cache)
        objs.append(str(obj))
    elf = out / "cp_precap_awb.elf"
    run_zig(
        zig,
        [
            "ld.lld", "-T", str(CP_PRECAP_DIR / "link.ld"), "-nostdlib", "--gc-sections",
            f"--defsym=cc_awb_resume={PRECAP_AWB_SITE + 5:#x}", "-o", str(elf), *objs,
        ],
        cache,
    )
    sections, _loads, syms = parse_elf32(elf)
    addr, text = sections[".precap"]
    if addr != PRECAP_CODE_VA:
        raise RuntimeError(f"Page 0 .precap base mismatch: {addr:#x}")
    for name, va in (("stub_stage_admit", 0x0010A000), ("stub_lde", 0x0010A040), ("stub_awb_first_kept", PRECAP_AWB_STUB)):
        if syms.get(name) != va + 1:
            raise RuntimeError(f"Page 0 symbol {name} mismatch: {syms.get(name)}")
    raw = text + bytes(-len(text) % 4)
    if not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Page 0 exceeds 4 KiB: {len(raw)}")
    (out / "cp_precap_awb.bin").write_bytes(raw)

    # Assemble Page 0 tail stub (shutter.S -> button.bin + button.h) for BULB timer
    btn_obj = out / "cp0_shutter.o"
    run_zig(
        zig,
        [
            "cc", "-target", "thumb-freestanding-eabi",
            "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb",
            "-c", str(CP_PRECAP_AWB_DIR / "shutter.S"), "-o", str(btn_obj),
        ],
        cache,
    )
    btn_secs, _btn_loads, _btn_syms = parse_elf32(btn_obj)
    if ".rel.text" in btn_secs:
        raise RuntimeError("shutter.S produced unexpected relocations")
    button = btn_secs[".text"][1]
    if not (0 < len(button) <= 4096 - len(raw)):
        raise RuntimeError(f"Page 0 + button.bin exceeds 4 KiB: {len(raw)} + {len(button)}")
    (out / "button.bin").write_bytes(button)

    btn_patch = encode_thumb_branch(BUTTON_SITE_VA, PRECAP_CODE_VA + len(raw), False)
    page0_full = (raw + button).ljust(4096, b"\x00")
    btn_hdr = (
        f"#define A1_BUTTON_SITE 0x{BUTTON_SITE_VA:08x}u\n"
        f"#define A1_BUTTON_ORIG 0x{BUTTON_SITE_ORIG_U32:08x}u\n"
        f"#define A1_BUTTON_PATCH 0x{btn_patch:08x}u\n"
        f"#define A1_PAGE_HASH 0x{fnv1a_64(page0_full):016x}ull\n"
        f"#define A1_BUTTON_CTRL 0x111700u\n"
        f"#define A1_BUTTON_COUNT (A1_BUTTON_CTRL+64u)\n"
        f"#define A1_BUTTON_TAG 0x18424c42u\n"
        f"static const unsigned char a1_button[]={{{','.join(map(str, button))}}};\n"
    )
    (out / "button.h").write_text(btn_hdr, encoding="utf-8", newline="\n")
    return raw, button


def build_cp_page1(zig: Path, out: Path, cache: Path) -> tuple[bytes, dict[str, int]]:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Oz", "-fomit-frame-pointer", "-fno-strict-aliasing", "-ffreestanding", "-fno-builtin",
        "-fno-stack-protector", "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-I", str(CP_AI_DIR),
    ]
    objs = []
    for name in ("stubs.c", "engine.c"):
        obj = out / f"cp1_{Path(name).stem}.o"
        run_zig(zig, flags + ["-c", str(CP_AI_DIR / name), "-o", str(obj)], cache)
        objs.append(str(obj))
    elf = out / "cp_ai_p1.elf"
    run_zig(zig, ["ld.lld", "--omagic", "-T", str(CP_AI_DIR / "link.ld"), "-o", str(elf), *objs], cache)
    _sections, loads, syms = parse_elf32(elf)
    raw = flatten_loads(loads, AI_CODE_VA)
    if not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Page 1 exceeds 4 KiB: {len(raw)}")
    stub_vas = {}
    for _n, _va, _orig, sname, _link in AI_HOOKS:
        sv = syms.get(sname)
        if not sv or (sv & 1) != 1:
            raise RuntimeError(f"Missing/non-Thumb Page 1 stub {sname}")
        stub_vas[sname] = sv & ~1
    (out / "cp_ai_p1.bin").write_bytes(raw)
    return raw, stub_vas


def build_cp_page2(zig: Path, out: Path, cache: Path) -> tuple[bytes, bytes, dict[str, int]]:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Oz", "-fomit-frame-pointer", "-fno-strict-aliasing", "-ffreestanding", "-fno-builtin",
        "-fno-stack-protector", "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-I", str(CP_H10_DIR), "-I", str(CP_AI_DIR),
    ]
    objs = []
    for name in ("h10_stub.c", "h10_proto.c", "ftdmf_stubs.S", "ftdmf_cp.c"):
        obj = out / f"cp2_{Path(name).stem}.o"
        run_zig(zig, flags + ["-c", str(CP_H10_DIR / name), "-o", str(obj)], cache)
        objs.append(str(obj))
    elf = out / "cp_h10.elf"
    run_zig(zig, ["ld.lld", "--omagic", "-T", str(CP_H10_DIR / "h10_link.ld"), "-o", str(elf), *objs], cache)
    _sections, loads, syms = parse_elf32(elf)
    raw = flatten_loads(loads, H10_CODE_VA)
    if not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Page 2 exceeds 4 KiB: {len(raw)}")
    stub_vas = {}
    for sname in ("stub_h10",) + tuple(h[3] for h in FTDMF_HOOKS):
        sv = syms.get(sname)
        if not sv or (sv & 1) != 1:
            raise RuntimeError(f"Missing/non-Thumb Page 2 stub {sname}")
        stub_vas[sname] = sv & ~1
    (out / "cp_h10.bin").write_bytes(raw)

    # Assemble Page 2 tail stub (focus.S -> focus.bin + focus.h) for AF-ON & BULB self-timer
    foc_obj = out / "cp2_focus.o"
    run_zig(
        zig,
        [
            "cc", "-target", "thumb-freestanding-eabi",
            "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb",
            "-c", str(CP_H10_DIR / "focus.S"), "-o", str(foc_obj),
        ],
        cache,
    )
    foc_secs, _foc_loads, _foc_syms = parse_elf32(foc_obj)
    if ".rel.text" in foc_secs:
        raise RuntimeError("focus.S produced unexpected relocations")
    focus = foc_secs[".text"][1]
    pad = (-len(raw)) % 4
    page2_combined = raw + (b"\x00" * pad) + focus
    if len(page2_combined) > 4096:
        raise RuntimeError(f"Page 2 + focus.bin exceeds 4 KiB: {len(page2_combined)}")
    (out / "focus.bin").write_bytes(focus)

    foc_target = H10_CODE_VA + len(raw) + pad
    foc_patch = encode_thumb_branch(FOCUS_SITE_VA, foc_target, False)
    foc_hdr = (
        f"#define A1_FOCUS_SITE 0x{FOCUS_SITE_VA:x}u\n"
        f"#define A1_FOCUS_ORIG 0x{FOCUS_SITE_ORIG_U32:08x}u\n"
        f"#define A1_FOCUS_PATCH 0x{foc_patch:08x}u\n"
        f"#define A1_H10_LEN {len(page2_combined)}u\n"
        f"#define A1_H10_HASH 0x{fnv1a_64(page2_combined):016x}ull\n"
        f"static const unsigned char focus_code[]={{{','.join(map(str, focus))}}};\n"
    )
    (out / "focus.h").write_text(foc_hdr, encoding="utf-8", newline="\n")
    return raw, focus, stub_vas


def build_cp_page3(zig: Path, out: Path, cache: Path) -> bytes:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Oz", "-fomit-frame-pointer", "-ffreestanding", "-fno-builtin",
        "-fno-stack-protector", "-ffunction-sections",
        "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror", "-I", str(CP_FL23_DIR),
    ]
    objs = []
    for name in ("route.S", "gamma.S", "fl_cp.c"):
        obj = out / f"cp3_{Path(name).stem}.o"
        run_zig(zig, flags + ["-c", str(CP_FL23_DIR / name), "-o", str(obj)], cache)
        objs.append(str(obj))
    elf = out / "cp_fl23.elf"
    run_zig(zig, ["ld.lld", "-T", str(CP_FL23_DIR / "layout.ld"), "-nostdlib", "--gc-sections", "-o", str(elf), *objs], cache)
    sections, _loads, _syms = parse_elf32(elf)
    addr, raw = sections[".fl23"]
    if addr != FL23_CODE_VA or not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Unexpected Page 3 .fl23: addr={addr:#x} len={len(raw)}")
    (out / "cp_fl23.bin").write_bytes(raw)
    return raw


def build_cp_page4(zig: Path, out: Path, cache: Path) -> bytes:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Oz", "-fomit-frame-pointer", "-ffreestanding", "-fno-builtin",
        "-fno-stack-protector", "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-I", str(CP_R21_DIR),
    ]
    obj = out / "cp4_plan.o"
    elf = out / "cp_r21.elf"
    run_zig(zig, flags + ["-c", str(CP_R21_DIR / "plan.c"), "-o", str(obj)], cache)
    run_zig(zig, ["ld.lld", "--omagic", "-T", str(CP_R21_DIR / "r12.ld"), "-nostdlib", "-o", str(elf), str(obj)], cache)
    sections, _loads, syms = parse_elf32(elf)
    addr, raw = sections[".text"]
    if addr != R21_CODE_VA or not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Unexpected Page 4 .text: addr={addr:#x} len={len(raw)}")
    (out / "cp_r21.bin").write_bytes(raw)

    for sname in ("entry", "gate11", "check16"):
        if not syms.get(sname) or (syms[sname] & 1) != 1:
            raise RuntimeError(f"Missing/non-Thumb Page 4 symbol {sname}")
    r6_br = encode_thumb_branch(R6_SITE_VA, syms["entry"] & ~1, False)
    r11_br = encode_thumb_branch(R11_SITE_VA, syms["gate11"] & ~1, False)
    r16_br = encode_thumb_branch(R16_SITE_VA, syms["check16"] & ~1, False)
    r12_hash = fnv1a_64(raw.ljust(4096, b"\x00"))
    burst_hdr = (
        f"#define R6_BRANCH 0x{r6_br:08x}u\n"
        f"#define R11_BRANCH 0x{r11_br:08x}u\n"
        f"#define R16_BRANCH 0x{r16_br:08x}u\n"
        f"#define R12_HASH 0x{r12_hash:016x}ull\n"
        f"static const u8 burst12[]={{{','.join(map(str, raw))}}};\n"
    )
    (out / "burst.h").write_text(burst_hdr, encoding="utf-8", newline="\n")
    return raw


def build_cp_page5(zig: Path, out: Path, cache: Path) -> bytes:
    flags = [
        "cc", "-target", "thumb-freestanding-eabi",
        "-mcpu=cortex_a9-neon-vfp3-vfp2", "-mthumb", "-mno-unaligned-access",
        "-Oz", "-fomit-frame-pointer", "-ffreestanding", "-fno-builtin",
        "-fno-stack-protector", "-fno-exceptions", "-fno-asynchronous-unwind-tables",
        "-Wall", "-Wextra", "-Werror", "-I", str(CP_DCAL_DIR),
    ]
    obj_s = out / "cp5_hooks.o"
    obj_c = out / "cp5_dcal.o"
    elf = out / "cp_dcal.elf"
    run_zig(zig, flags + ["-c", str(CP_DCAL_DIR / "dcal_hooks.S"), "-o", str(obj_s)], cache)
    run_zig(zig, flags + ["-c", str(CP_DCAL_DIR / "dcal_cp.c"), "-o", str(obj_c)], cache)
    run_zig(zig, ["ld.lld", "--omagic", "-T", str(CP_DCAL_DIR / "dcal.ld"), "-nostdlib", "-o", str(elf), str(obj_s), str(obj_c)], cache)
    sections, _loads, syms = parse_elf32(elf)
    addr, raw = sections[".text"]
    if addr != DCAL_CODE_VA or not (0 < len(raw) <= 4096):
        raise RuntimeError(f"Unexpected Page 5 .text: addr={addr:#x} len={len(raw)}")
    (out / "cp_dcal.bin").write_bytes(raw)

    lines = [
        "/* Auto-generated by src/unified/build.py — DO NOT EDIT */",
        "#ifndef A1_DCAL_BLOB_H",
        "#define A1_DCAL_BLOB_H",
        "#include <stdint.h>",
        f"#define DCAL_SITE_COUNT     {len(DCAL_HOOKS)}u",
        f"#define DCAL_CP_BIN_LEN     {len(raw)}u",
        f"#define DCAL_CP_BIN_FNV64   0x{fnv1a_64(raw):016X}ull",
        "struct a1_dcal_site { uint32_t pc, expected, branch; };",
        "static const struct a1_dcal_site g_dcal_sites[DCAL_SITE_COUNT] = {",
    ]
    for name, va, orig, sname, link in DCAL_HOOKS:
        if not syms.get(sname) or (syms[sname] & 1) != 1:
            raise RuntimeError(f"Missing/non-Thumb Page 5 symbol {sname}")
        br = encode_thumb_branch(va, syms[sname] & ~1, link)
        lines.append(f"    {{ 0x{va:08X}u, 0x{orig:08X}u, 0x{br:08X}u }}, /* {name} -> {sname} (0x{syms[sname] & ~1:08X}) */")
    lines += [
        "};",
        fmt_c_array("g_dcal_cp_bin", raw),
        "#endif",
        "",
    ]
    (out / "dcal_blob.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")
    return raw


def generate_unified_blobs_h(
    out: Path,
    cp0: bytes,
    cp1: bytes,
    cp1_stubs: dict[str, int],
    cp2: bytes,
    cp2_stubs: dict[str, int],
) -> Path:
    p0_padded = cp0 + b"\x00" * (4096 - len(cp0))
    p0_fnv = fnv1a_64(p0_padded)
    precap_patch = {
        name: encode_thumb_branch(va, stub_va, link)
        for name, va, _orig, stub_va, link in PRECAP_HOOKS
    }
    lines = [
        "/* Auto-generated by src/unified/build.py — DO NOT EDIT */",
        "#ifndef A1_UNIFIED_BLOBS_H",
        "#define A1_UNIFIED_BLOBS_H",
        "#include <stdint.h>",
        "",
        "/* ---- CP Page 0: 30 fps Pre-Capture + AWB (0x0010A000, L2 PTE0 0x015E0028) ---- */",
        f"#define PRECAP_CODE_BIN_LEN          {len(cp0)}u",
        "#define PRECAP_CODE_PAGES            1u",
        f"#define PRECAP_CODE_PAGE0_FNV64      0x{p0_fnv:016X}ull",
        f"#define PRECAP_HOOK_AWB_VA           0x{PRECAP_AWB_SITE:08X}u",
        f"#define PRECAP_HOOK_AWB_ORIG_U32     0x{PRECAP_AWB_ORIG:08X}u",
        f"#define PRECAP_HOOK_AWB_PATCH_U32    0x{precap_patch['AWB']:08X}u",
        f"#define PRECAP_HOOK_STAGE_PATCH_U32  0x{precap_patch['STAGE']:08X}u",
        f"#define PRECAP_HOOK_LDE_PATCH_U32    0x{precap_patch['LDE']:08X}u",
        f"#define PRECAP_ID_FNV0               0x{PRECAP_ID_FNVS[0]:016X}ull",
        f"#define PRECAP_ID_FNV1               0x{PRECAP_ID_FNVS[1]:016X}ull",
        f"#define PRECAP_ID_FNV2               0x{PRECAP_ID_FNVS[2]:016X}ull",
        f"#define PRECAP_ID_FNV3               0x{PRECAP_ID_FNVS[3]:016X}ull",
        "",
        fmt_c_array("g_cp_precap_bin", cp0),
        "",
        "/* ---- CP Page 1: AI Track A-v9 (0x0010B000, L2 PTE1 0x015E002C) ---- */",
        "#define P1S3_STAGE1_UIPC_ROUTE     0x90030001u",
        "#define P1S3_STAGE1_L1_PTR_VA      0x00108F1Cu",
        "#define P1S3_STAGE1_L2_RODATA_OK   0x00F4163Eu",
        "#define P1S3_STAGE1_HOOK_VA        0x0041F000u",
        "#define P1S3_STAGE1_HOOK_U32       0x9DB0F322u",
        "#define P1S3_STAGE1_HANDLER_VA     0x00F41B64u",
        "#define P1S3_STAGE1_HANDLER_U32    0x287EB120u",
        "#define P1S3_STAGE1_STATUS_VA      0x00F41F00u",
        "#define P1S3_STAGE1_STATUS_MAGIC   0x50544348u",
        "",
        "#define P1S3_L2_PTE_VA             0x015E002Cu",
        "#define P1S3_L2_PTE_STOCK          0x0010B41Fu",
        "#define P1S3_L2_PTE_EXEC           0x0010B63Eu",
        "#define P1S3_CODE_SIZE             4096u",
        "#define P1S3_DATA_SIZE             4096u",
        "",
    ]
    for name, va, orig, sname, link in AI_HOOKS:
        patch_u32 = encode_thumb_branch(va, cp1_stubs[sname], link)
        lines.append(f"#define P1S3_SITE_{name}_VA         0x{va:08X}u")
        lines.append(f"#define P1S3_SITE_{name}_ORIG_U32   0x{orig:08X}u")
        lines.append(f"#define P1S3_SITE_{name}_PATCH_U32  0x{patch_u32:08X}u")
    h10_patch_u32 = encode_thumb_branch(H10_SITE_VA, cp2_stubs["stub_h10"], False)
    lines += [
        "",
        f"#define P1S3_CP_BIN_LEN            {len(cp1)}u",
        f"#define P1S3_CP_BIN_FNV64          0x{fnv1a_64(cp1):016X}ull",
        fmt_c_array("p1s3_cp_bin", cp1),
        "",
        "/* ---- CP Page 2: H10 Re-Anchor + Full-Time DMF (0x00113000, L2 PTE 0x015E004C) ---- */",
        f"#define P1S3_SITE_H10_VA           0x{H10_SITE_VA:08X}u",
        f"#define P1S3_SITE_H10_ORIG_U32     0x{H10_SITE_ORIG_U32:08X}u",
        f"#define P1S3_SITE_H10_PATCH_U32    0x{h10_patch_u32:08X}u",
    ]
    for name, va, _orig, sname in FTDMF_HOOKS:
        fd_u32 = encode_thumb_branch(va, cp2_stubs[sname], True)
        lines.append(f"#define P1S3_SITE_{name}_PATCH_U32    0x{fd_u32:08X}u")
    lines += [
        f"#define P1S3_H10_BIN_LEN           {len(cp2)}u",
        f"#define P1S3_H10_BIN_FNV64         0x{fnv1a_64(cp2):016X}ull",
        fmt_c_array("p1s3_h10_bin", cp2),
        "#endif",
        "",
    ]
    gen_dir = out / "build"
    gen_dir.mkdir(parents=True, exist_ok=True)
    header = gen_dir / "unified_blobs.h"
    header.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    return header


def build_libdl_stub(zig: Path, out: Path, cache: Path) -> Path:
    stub_c = out / "libdl_stub.c"
    stub_ver = out / "libdl_stub.ver"
    stub_so = out / "libdl.so.2"
    stub_c.write_text(
        "void *dlopen(const char *f, int fl) { (void)f; (void)fl; return (void *)0; }\n"
        "void *dlsym(void *h, const char *s) { (void)h; (void)s; return (void *)0; }\n"
        "int dladdr(const void *addr, void *info) { (void)addr; (void)info; return 0; }\n",
        encoding="utf-8",
        newline="\n",
    )
    stub_ver.write_text(
        "GLIBC_2.17 {\n  global:\n    dlopen;\n    dlsym;\n    dladdr;\n};\n",
        encoding="utf-8",
        newline="\n",
    )
    run_zig(
        zig,
        [
            "cc", "-target", "aarch64-linux-gnu.2.25", "-mcpu=cortex_a35",
            "-shared", "-nostdlib", "-fPIC", "-Wl,-soname,libdl.so.2",
            f"-Wl,--version-script={stub_ver}",
            str(stub_c), "-o", str(stub_so),
        ],
        cache,
    )
    return stub_so


def build_ap_plugin(zig: Path, out: Path, cache: Path) -> Path:
    for gen_name in ("button.h", "focus.h", "burst.h", "dcal_blob.h", "unified_blobs.h"):
        shadow = AP_DIR / gen_name
        if shadow.exists():
            raise RuntimeError(f"Stale generated header shadows build output: {shadow}")
    if (AP_DIR / "build" / "unified_blobs.h").exists():
        raise RuntimeError(f"Stale generated header shadows build output: {AP_DIR / 'build' / 'unified_blobs.h'}")
    target = ["-target", "aarch64-linux-gnu.2.25", "-mcpu=cortex_a35", "-mno-outline-atomics"]
    common = [
        "-fPIC", "-ffreestanding", "-fno-builtin", "-fno-strict-aliasing",
        "-fno-stack-protector", "-fno-asynchronous-unwind-tables", "-fvisibility=hidden",
    ]
    incs = [
        "-I", str(out),
        "-I", str(out / "build"),
        "-I", str(AP_DIR),
        "-I", str(AP_DIR / "r2_speed"),
        "-I", str(CP_AI_DIR),
        "-I", str(CP_H10_DIR),
        "-I", str(CP_PRECAP_DIR),
        "-I", str(CP_FL23_DIR),
        "-I", str(CP_R21_DIR),
        "-I", str(CP_DCAL_DIR),
    ]

    # 1. Compile core AP + AI detector objects
    ap_units = [
        ("local_fast",        AP_DIR / "local_fast.c",        ["-O3"]),
        ("local_integrity",   AP_DIR / "local_integrity.c",   ["-Os"]),
        ("interp_core",       AP_DIR / "interp_core.c",       ["-O3"]),
        ("yolo_engine",       AP_DIR / "yolo11_engine_v7.c",  ["-O3"]),
        ("yolo_integrity",    AP_DIR / "integrity_yolo.c",    ["-Os"]),
        ("a1s_engine_v8",     AP_DIR / "a1s_engine_v8.c",     ["-O3", "-Wall", "-Wextra"]),
        ("a1s_integrity_v8",  AP_DIR / "a1s_integrity_v8.c",  ["-Os", "-Wall", "-Wextra"]),
        ("v2_engine",         AP_DIR / "engine_v2.c",         ["-O2"]),
        ("v2_integrity",      AP_DIR / "integrity_v2.c",      ["-Os"]),
        ("det_adapter",       AP_DIR / "detector_adapter.c",  ["-Os", "-Wall", "-Wextra"]),
        ("unified_bus",       AP_DIR / "unified_bus.c",       ["-Os", "-Wall", "-Wextra"]),
        ("unified_precap",    AP_DIR / "unified_precap.c",    ["-Os", "-Wall", "-Wextra"]),
        ("unified_ai",        AP_DIR / "unified_ai.c",        ["-Os", "-Wall", "-Wextra"]),
        ("unified_fl23",      AP_DIR / "unified_fl23.c",      ["-Oz", "-Wall", "-Wextra", "-Werror"]),
        ("unified_dcal",      AP_DIR / "unified_dcal.c",      ["-Os", "-Wall", "-Wextra", "-Werror"]),
    ]
    objs: dict[str, Path] = {}
    for stem, src, extra in ap_units:
        obj = out / f"{stem}.o"
        run_zig(zig, ["cc", *target, *common, *extra, *incs, "-c", str(src), "-o", str(obj)], cache)
        objs[stem] = obj

    # 2. Compile FL2/FL3 AP support modules and combine with --wrap=fl_crc
    fl_strict = ["-Oz", "-Wall", "-Wextra", "-Werror", "-mstrict-align", "-fno-vectorize", "-fno-slp-vectorize", "-mgeneral-regs-only"]
    fl_oz = ["-Oz", "-Wall", "-Wextra", "-Werror"]
    fl_objs: list[str] = []
    for name in ("fl_ap", "fl_view", "fl_native", "fl_images", "fl_rt842", "fl_jobs", "fl_bind"):
        obj = out / f"{name}.o"
        fl_flags = fl_oz if name == "fl_rt842" else fl_strict
        run_zig(zig, ["cc", *target, *common, *fl_flags, *incs, "-c", str(CP_FL23_DIR / f"{name}.c"), "-o", str(obj)], cache)
        fl_objs.append(str(obj))

    fl_view_obj = out / "fl_group.o"
    fl_ui_obj = out / "fl_ui.o"
    run_zig(zig, ["ld.lld", "-r", *fl_objs, "-o", str(fl_view_obj)], cache)
    run_zig(zig, ["ld.lld", "-r", "--wrap=fl_crc", str(fl_view_obj), str(objs["unified_fl23"]), "-o", str(fl_ui_obj)], cache)

    # 3. Link final shared object against minimal libdl.so.2 stub
    libdl_stub = build_libdl_stub(zig, out, cache)
    link_order = [
        objs["unified_bus"],
        objs["unified_precap"],
        objs["unified_ai"],
        objs["det_adapter"],
        objs["yolo_engine"],
        objs["yolo_integrity"],
        objs["a1s_engine_v8"],
        objs["a1s_integrity_v8"],
        objs["v2_engine"],
        objs["v2_integrity"],
        objs["local_fast"],
        objs["local_integrity"],
        objs["interp_core"],
        objs["unified_dcal"],
        fl_ui_obj,
    ]
    out_so = out / "A1PLUGIN.SO"
    run_zig(
        zig,
        [
            "cc", *target, "-shared", "-nostdlib",
            "-Wl,-z,now", "-Wl,-z,nodelete", "-Wl,-z,noexecstack", "-Wl,-Bsymbolic",
            "-Wl,--no-undefined",
            "-o", str(out_so), *(str(p) for p in link_order), str(libdl_stub),
        ],
        cache,
    )
    strip_elf64_debug_sections(out_so)
    return out_so


def main() -> int:
    ap = argparse.ArgumentParser(description="Build Sony-A1-Plugin V2.60 (A1PLUGIN.SO) from source")
    ap.add_argument("--zig", help="Path to zig binary (default: auto-detect from PATH or ZIG env)")
    ap.add_argument("--out", default=str(UNIFIED_DIR / "build"), help="Output directory (default: src/unified/build)")
    args = ap.parse_args()

    zig = find_zig(args.zig)
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    cache = out / "zig-cache"

    print(f"[1/6] Building CP Page 0 (Pre-Capture + AWB + BULB Shutter Stub) using {zig}...")
    cp0, btn0 = build_cp_page0(zig, out, cache)
    print(f"      cp_precap_awb.bin : {len(cp0):4d} B + button.bin {len(btn0):3d} B ({len(cp0)+len(btn0):4d} / 4096 B)  sha256={sha256_hex(cp0)[:16]}...")

    print("[2/6] Building CP Page 1 (AI Track A-v9)...")
    cp1, cp1_stubs = build_cp_page1(zig, out, cache)
    print(f"      cp_ai_p1.bin      : {len(cp1):4d} / 4096 B  sha256={sha256_hex(cp1)[:16]}...")

    print("[3/6] Building CP Page 2 (H10 + Full-Time DMF + Focus Stub)...")
    cp2, foc2, cp2_stubs = build_cp_page2(zig, out, cache)
    print(f"      cp_h10.bin        : {len(cp2):4d} B + focus.bin {len(foc2):3d} B  sha256={sha256_hex(cp2)[:16]}...")

    print("[4/6] Building CP Page 3 (FL2/FL3), Page 4 (R21 Burst Unlock) & Page 5 (DCL3 LCD Cal)...")
    cp3 = build_cp_page3(zig, out, cache)
    cp4 = build_cp_page4(zig, out, cache)
    cp5 = build_cp_page5(zig, out, cache)
    print(f"      cp_fl23.bin       : {len(cp3):4d} / 4096 B  sha256={sha256_hex(cp3)[:16]}...")
    print(f"      cp_r21.bin        : {len(cp4):4d} / 4096 B  sha256={sha256_hex(cp4)[:16]}...")
    print(f"      cp_dcal.bin       : {len(cp5):4d} / 4096 B  sha256={sha256_hex(cp5)[:16]}...")

    print("[5/6] Generating build/unified_blobs.h...")
    blobs_h = generate_unified_blobs_h(out, cp0, cp1, cp1_stubs, cp2, cp2_stubs)
    print(f"      {blobs_h.name} : {blobs_h.stat().st_size:,} B")

    print("[6/6] Compiling & linking AArch64 A1PLUGIN.SO...")
    out_so = build_ap_plugin(zig, out, cache)
    audit = audit_elf64_so(out_so)
    sha_line = f"{audit['sha256']}\n"
    out_sha = out / "A1PLUGIN.SHA"
    out_sha.write_bytes(sha_line.encode("ascii"))

    print("\n[PASS] Built A1PLUGIN.SO from clean open source!")
    print(f"  A1PLUGIN.SO  : {out_so} ({audit['size']:,} B, RWX={audit['rwx']})")
    print(f"  A1PLUGIN.SHA : {out_sha} ({out_sha.stat().st_size} B, Unix LF)")
    print(f"  SHA-256      : {audit['sha256']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
