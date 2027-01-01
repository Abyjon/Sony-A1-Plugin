#!/usr/bin/env python3
"""Zero-dependency colorimeter calibration toolchain for Sony ILCE-1 (4.00) DCL3 v3.

Supports X-Rite / Calibrite i1Display3 (and any ArgyllCMS spotread sensor) directly
with absolute CIE XYZ measurements — no reference display or phone camera needed.

Subcommands:
  probe        Read a single sample via ArgyllCMS spotread and print XYZ/xyY/CCT.
  make-bypass  Generate 864 B DCL3 v3 linear bypass DCAL.BIN (default BT.601).
  gen-patches  Generate 18 Sony-compatible Baseline 4:2:2 EXIF JPEGs (DSC09001..9018).
  measure      Interactive spotread wizard stepping through the 18 patches.
  solve        Open-loop DCL3 v3 solver from DCAL_METER_V1 JSON -> 864 B DCAL.BIN.
  refine       Closed-loop refinement from post-calibration JSON + --prev DCAL.BIN.
  verify       Compute ΔE00 (Full/Chroma), Δu'v', white point, contrast, additivity.
  inspect      Decode and validate any 864 B DCL3 v3 DCAL.BIN.
"""
from __future__ import annotations

import argparse
import ctypes
import datetime as _dt
import hashlib
import json
import math
import os
import queue
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
import zlib
from pathlib import Path
from typing import Any

if sys.platform == "win32":
    import ctypes.wintypes as _wt

# ---------------------------------------------------------------------------
# DCL3 v3 Protocol Constants (must match cp_dcal/dcal_proto.h)
# ---------------------------------------------------------------------------
DCAL_FILE_MAGIC = 0x334C4344  # "DCL3" LE
DCAL_FILE_VERSION = 3
DCAL_FILE_SIZE = 864
DCAL_PROFILE_SIZE = 416

DCAL_F_ENABLE = 1 << 0
DCAL_F_MTX2 = 1 << 1
DCAL_F_GAMMA_DIRECT = 1 << 2
DCAL_F_GAMMA_SCALE = 1 << 3
DCAL_F_GAIN = 1 << 4
DCAL_F_BYPASS = 1 << 5
DCAL_F_CHROMA4Q_BYPASS = 1 << 6
DCAL_F_CHROMA4Q_CUSTOM = 1 << 7
DCAL_F_ENH8_BYPASS = 1 << 8
DCAL_F_ENH8_CUSTOM = 1 << 9
DCAL_F_DSI_WRCABC = 1 << 10
DCAL_F_VPH_CABC_BYPASS = 1 << 11
DCAL_F_VPH_CABC_CUSTOM = 1 << 12
DCAL_F_VPH_CABC_SUB = 1 << 13
DCAL_F_YCC2RGB_BT709 = 1 << 14
DCAL_F_YCC2RGB_CUSTOM = 1 << 15
DCAL_F_VALID_MASK = 0xFFFF

FLAG_NAMES = [
    (DCAL_F_ENABLE, "ENABLE"),
    (DCAL_F_MTX2, "MTX2"),
    (DCAL_F_GAMMA_DIRECT, "GAMMA_DIRECT"),
    (DCAL_F_GAMMA_SCALE, "GAMMA_SCALE"),
    (DCAL_F_GAIN, "GAIN"),
    (DCAL_F_BYPASS, "BYPASS"),
    (DCAL_F_CHROMA4Q_BYPASS, "CHROMA4Q_BYPASS"),
    (DCAL_F_CHROMA4Q_CUSTOM, "CHROMA4Q_CUSTOM"),
    (DCAL_F_ENH8_BYPASS, "ENH8_BYPASS"),
    (DCAL_F_ENH8_CUSTOM, "ENH8_CUSTOM"),
    (DCAL_F_DSI_WRCABC, "DSI_WRCABC"),
    (DCAL_F_VPH_CABC_BYPASS, "VPH_CABC_BYPASS"),
    (DCAL_F_VPH_CABC_CUSTOM, "VPH_CABC_CUSTOM"),
    (DCAL_F_VPH_CABC_SUB, "VPH_CABC_SUB"),
    (DCAL_F_YCC2RGB_BT709, "YCC2RGB_BT709"),
    (DCAL_F_YCC2RGB_CUSTOM, "YCC2RGB_CUSTOM"),
]

CHROMA4Q_UNITY = bytes(([0x40] * 8 + [0x00] * 8) * 2)
VPH_CABC_P4_BYPASS = bytes((0x00, 0x00, 0x10, 0x20))
VPH_CABC_SUB_P4_STOCK = bytes((5, 5, 1, 3))
YCC2RGB_BT601 = [256, 256, 256, 0, -88, 454, 359, -183, 0]
YCC2RGB_BT709 = [256, 256, 256, 0, -48, 475, 403, -120, 0]

# Empirically verified Sony ILCE-1 VPH P1 49-node Gamma LUT input breakpoints
# (0..16: step 1/64 covering 0..0.25; 16..40: step 1/32 covering 0.25..1.00;
#  40..48: HDR headroom kept flat with node 40).
HW_GAMMA_CODE_XS = [0.0, 63.75, 255.0]
HW_GAMMA_NODE_YS = [0.0, 16.0, 40.0]
NODE_WHITE = 40

def _find_default_spotread() -> Path:
    for env_key in ("DCAL_SPOTREAD", "SPOTREAD"):
        val = os.environ.get(env_key, "").strip()
        if val:
            return Path(val)
    exe_names = ("spotread.exe", "spotread") if sys.platform == "win32" else ("spotread", "spotread.exe")
    for name in exe_names:
        found = shutil.which(name)
        if found:
            return Path(found)
    sibling_tools = Path(__file__).resolve().parents[2] / "tools"
    if sibling_tools.is_dir():
        for name in exe_names:
            matches = sorted(sibling_tools.glob(f"Argyll*/bin/{name}"), reverse=True)
            for m in matches:
                if m.is_file():
                    return m
    return Path(exe_names[0])


DEFAULT_SPOTREAD = _find_default_spotread()

# 18 standard sRGB patches matching DisplayCalCam / Sony A7R5 reference order
PATCHES_STD18: list[dict[str, Any]] = [
    {"index": 1, "file": "DSC09001.JPG", "name": "01_Black", "label": "黑 0%", "rgb": [0, 0, 0], "category": "black"},
    {"index": 2, "file": "DSC09002.JPG", "name": "02_Gray_10", "label": "灰 10%", "rgb": [26, 26, 26], "category": "gray"},
    {"index": 3, "file": "DSC09003.JPG", "name": "03_Gray_25", "label": "灰 25%", "rgb": [64, 64, 64], "category": "gray"},
    {"index": 4, "file": "DSC09004.JPG", "name": "04_Gray_40", "label": "灰 40%", "rgb": [102, 102, 102], "category": "gray"},
    {"index": 5, "file": "DSC09005.JPG", "name": "05_Gray_50", "label": "中性灰 50%", "rgb": [128, 128, 128], "category": "gray"},
    {"index": 6, "file": "DSC09006.JPG", "name": "06_Gray_65", "label": "灰 65%", "rgb": [166, 166, 166], "category": "gray"},
    {"index": 7, "file": "DSC09007.JPG", "name": "07_Gray_75", "label": "灰 75%", "rgb": [191, 191, 191], "category": "gray"},
    {"index": 8, "file": "DSC09008.JPG", "name": "08_Gray_90", "label": "灰 90%", "rgb": [230, 230, 230], "category": "gray"},
    {"index": 9, "file": "DSC09009.JPG", "name": "09_White_100", "label": "纯白 100%", "rgb": [255, 255, 255], "category": "gray"},
    {"index": 10, "file": "DSC09010.JPG", "name": "10_Red_255", "label": "红 100%", "rgb": [255, 0, 0], "category": "primary"},
    {"index": 11, "file": "DSC09011.JPG", "name": "11_Green_255", "label": "绿 100%", "rgb": [0, 255, 0], "category": "primary"},
    {"index": 12, "file": "DSC09012.JPG", "name": "12_Blue_255", "label": "蓝 100%", "rgb": [0, 0, 255], "category": "primary"},
    {"index": 13, "file": "DSC09013.JPG", "name": "13_Cyan_255", "label": "青 100%", "rgb": [0, 255, 255], "category": "primary"},
    {"index": 14, "file": "DSC09014.JPG", "name": "14_Magenta_255", "label": "品红 100%", "rgb": [255, 0, 255], "category": "primary"},
    {"index": 15, "file": "DSC09015.JPG", "name": "15_Yellow_255", "label": "黄 100%", "rgb": [255, 255, 0], "category": "primary"},
    {"index": 16, "file": "DSC09016.JPG", "name": "16_SkyBlue", "label": "天空蓝", "rgb": [98, 122, 157], "category": "natural"},
    {"index": 17, "file": "DSC09017.JPG", "name": "17_LightSkin", "label": "浅肤色", "rgb": [194, 150, 130], "category": "natural"},
    {"index": 18, "file": "DSC09018.JPG", "name": "18_Foliage", "label": "树叶绿", "rgb": [87, 108, 67], "category": "natural"},
]

PATCHES_FINE36: list[dict[str, Any]] = PATCHES_STD18 + [
    {"index": 19, "file": "DSC09019.JPG", "name": "19_Gray_05", "label": "灰 5%", "rgb": [13, 13, 13], "category": "gray"},
    {"index": 20, "file": "DSC09020.JPG", "name": "20_Gray_15", "label": "灰 15%", "rgb": [38, 38, 38], "category": "gray"},
    {"index": 21, "file": "DSC09021.JPG", "name": "21_Gray_20", "label": "灰 20%", "rgb": [51, 51, 51], "category": "gray"},
    {"index": 22, "file": "DSC09022.JPG", "name": "22_Gray_33", "label": "灰 33%", "rgb": [84, 84, 84], "category": "gray"},
    {"index": 23, "file": "DSC09023.JPG", "name": "23_Gray_83", "label": "灰 83%", "rgb": [212, 212, 212], "category": "gray"},
    {"index": 24, "file": "DSC09024.JPG", "name": "24_Gray_95", "label": "灰 95%", "rgb": [242, 242, 242], "category": "gray"},
    {"index": 25, "file": "DSC09025.JPG", "name": "25_DarkSkin", "label": "深肤色", "rgb": [115, 82, 68], "category": "natural"},
    {"index": 26, "file": "DSC09026.JPG", "name": "26_BlueFlower", "label": "紫罗兰", "rgb": [130, 128, 176], "category": "natural"},
    {"index": 27, "file": "DSC09027.JPG", "name": "27_BluishGreen", "label": "青绿", "rgb": [103, 189, 170], "category": "natural"},
    {"index": 28, "file": "DSC09028.JPG", "name": "28_Orange", "label": "橙色", "rgb": [214, 126, 44], "category": "natural"},
    {"index": 29, "file": "DSC09029.JPG", "name": "29_PurplishBlue", "label": "靛蓝", "rgb": [80, 91, 166], "category": "natural"},
    {"index": 30, "file": "DSC09030.JPG", "name": "30_ModRed", "label": "柔红", "rgb": [193, 90, 99], "category": "natural"},
    {"index": 31, "file": "DSC09031.JPG", "name": "31_Purple", "label": "紫红", "rgb": [94, 60, 108], "category": "natural"},
    {"index": 32, "file": "DSC09032.JPG", "name": "32_YellowGreen", "label": "黄绿", "rgb": [157, 188, 64], "category": "natural"},
    {"index": 33, "file": "DSC09033.JPG", "name": "33_OrangeYellow", "label": "橙黄", "rgb": [224, 163, 46], "category": "natural"},
    {"index": 34, "file": "DSC09034.JPG", "name": "34_Red_50Sat", "label": "中饱和红", "rgb": [191, 96, 96], "category": "midsat"},
    {"index": 35, "file": "DSC09035.JPG", "name": "35_Green_50Sat", "label": "中饱和绿", "rgb": [96, 191, 96], "category": "midsat"},
    {"index": 36, "file": "DSC09036.JPG", "name": "36_Blue_50Sat", "label": "中饱和蓝", "rgb": [96, 96, 191], "category": "midsat"},
]

PATCHES = PATCHES_STD18


def get_patch_set(name: str) -> list[dict[str, Any]]:
    if name == "std18":
        return PATCHES_STD18
    if name == "fine36":
        return PATCHES_FINE36
    raise ValueError(f"Unknown patch set {name!r} (expected 'std18' or 'fine36')")


def _classify_patch(p: dict[str, Any]) -> str:
    cat = p.get("category")
    if isinstance(cat, str) and cat:
        return cat
    rgb = p.get("targetRGB") or p.get("rgb") or [0, 0, 0]
    if rgb[0] == 0 and rgb[1] == 0 and rgb[2] == 0:
        return "black"
    if rgb[0] == rgb[1] == rgb[2]:
        return "gray"
    if all(v in (0, 255) for v in rgb):
        return "primary"
    name = str(p.get("name", ""))
    idx = int(p.get("index", 0))
    if "50Sat" in name or idx in (34, 35, 36):
        return "midsat"
    return "natural"

# Standard IEC 61966-2-1 sRGB <-> CIE XYZ (D65)
SRGB_TO_XYZ = [
    [0.4124564, 0.3575761, 0.1804375],
    [0.2126729, 0.7151522, 0.0721750],
    [0.0193339, 0.1191920, 0.9503041],
]
XYZ_TO_SRGB = [
    [3.2404542, -1.5371385, -0.4985314],
    [-0.9692660, 1.8760108, 0.0415560],
    [0.0556434, -0.2040259, 1.0572252],
]
XYZ_D65 = [0.95047, 1.00000, 1.08883]
SRGB_PRIMARIES_XY = {
    "R": (0.6400, 0.3300),
    "G": (0.3000, 0.6000),
    "B": (0.1500, 0.0600),
    "W": (0.3127, 0.3290),
}

# ---------------------------------------------------------------------------
# Linear Algebra & Colorimetry Helpers
# ---------------------------------------------------------------------------
def mat3_det(m: list[list[float]]) -> float:
    return (
        m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
        - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
        + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0])
    )


def mat3_inv(m: list[list[float]]) -> list[list[float]]:
    det = mat3_det(m)
    if abs(det) < 1e-12:
        raise ValueError("Singular 3x3 matrix")
    inv_d = 1.0 / det
    return [
        [
            (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * inv_d,
            (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv_d,
            (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv_d,
        ],
        [
            (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * inv_d,
            (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv_d,
            (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv_d,
        ],
        [
            (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * inv_d,
            (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv_d,
            (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv_d,
        ],
    ]


def mat3_mul(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [
        [sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)]
        for r in range(3)
    ]


def mat3_vec(m: list[list[float]], v: list[float]) -> list[float]:
    return [
        m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
        m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
        m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2],
    ]


def clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def interp1d(xs: list[float], ys: list[float], x: float) -> float:
    if x <= xs[0]:
        return ys[0]
    if x >= xs[-1]:
        return ys[-1]
    for i in range(len(xs) - 1):
        if xs[i] <= x <= xs[i + 1]:
            dx = xs[i + 1] - xs[i]
            if dx <= 1e-12:
                return ys[i + 1]
            t = (x - xs[i]) / dx
            return ys[i] + t * (ys[i + 1] - ys[i])
    return ys[-1]


def _interp_tone_fwd(us: list[float], ls: list[float], u: float) -> float:
    """Power-law (log-log) forward interpolation on a monotonic tone curve (us, ls)."""
    if u <= us[0]:
        return ls[0]
    if u >= us[-1]:
        return ls[-1]
    for i in range(len(us) - 1):
        if us[i] <= u <= us[i + 1]:
            if (
                us[i] > 1e-9
                and ls[i] > 1e-9
                and us[i + 1] > us[i] * 1.0001
                and ls[i + 1] > ls[i] * 1.0001
            ):
                t = math.log(u / us[i]) / math.log(us[i + 1] / us[i])
                return ls[i] * ((ls[i + 1] / ls[i]) ** t)
            if i == 0 and us[1] > 1e-9 and ls[1] > 1e-9:
                g = 2.2
                if len(us) > 2 and us[2] > us[1] * 1.001 and ls[2] > ls[1] * 1.001:
                    g = clamp(math.log(ls[2] / ls[1]) / math.log(us[2] / us[1]), 1.3, 3.0)
                return ls[1] * ((u / us[1]) ** g)
            du = us[i + 1] - us[i]
            return ls[i] + ((u - us[i]) / max(du, 1e-12)) * (ls[i + 1] - ls[i])
    return ls[-1]


def _interp_tone_inv(us: list[float], ls: list[float], target_l: float) -> float:
    """Power-law (log-log) inverse interpolation on a monotonic tone curve (us, ls)."""
    if target_l <= ls[0]:
        return us[0]
    if target_l >= ls[-1]:
        return us[-1]
    for i in range(len(ls) - 1):
        if ls[i] <= target_l <= ls[i + 1]:
            if (
                ls[i] > 1e-9
                and us[i] > 1e-9
                and ls[i + 1] > ls[i] * 1.0001
                and us[i + 1] > us[i] * 1.0001
            ):
                t = math.log(target_l / ls[i]) / math.log(ls[i + 1] / ls[i])
                return us[i] * ((us[i + 1] / us[i]) ** t)
            if i == 0 and ls[1] > 1e-9 and us[1] > 1e-9:
                g = 2.2
                if len(ls) > 2 and ls[2] > ls[1] * 1.001 and us[2] > us[1] * 1.001:
                    g = clamp(math.log(ls[2] / ls[1]) / math.log(us[2] / us[1]), 1.3, 3.0)
                return us[1] * ((target_l / ls[1]) ** (1.0 / g))
            dl = ls[i + 1] - ls[i]
            return us[i] + ((target_l - ls[i]) / max(dl, 1e-12)) * (us[i + 1] - us[i])
    return us[-1]


def smooth_curve(vals: list[float], passes: int = 1) -> list[float]:
    arr = list(vals)
    n = len(arr)
    for _ in range(passes):
        nxt = list(arr)
        for i in range(1, n - 1):
            nxt[i] = 0.25 * arr[i - 1] + 0.50 * arr[i] + 0.25 * arr[i + 1]
        arr = nxt
    return arr


def srgb_eotf(u: float) -> float:
    u = clamp(u, 0.0, 1.0)
    return u / 12.92 if u <= 0.04045 else ((u + 0.055) / 1.055) ** 2.4


def target_eotf(u: float, mode: str = "srgb") -> float:
    u = clamp(u, 0.0, 1.0)
    if mode == "2.2":
        return u ** 2.2
    return srgb_eotf(u)


def rgb_to_xyz_norm(rgb_u8: list[int], eotf: str = "srgb") -> list[float]:
    lin = [target_eotf(v / 255.0, eotf) for v in rgb_u8]
    return mat3_vec(SRGB_TO_XYZ, lin)


def xyz_to_xyy(xyz: list[float]) -> tuple[float, float, float]:
    s = xyz[0] + xyz[1] + xyz[2]
    if s <= 1e-12:
        return (0.0, 0.0, 0.0)
    return (xyz[0] / s, xyz[1] / s, xyz[1])


def xyz_to_uv(xyz: list[float]) -> tuple[float, float]:
    denom = xyz[0] + 15.0 * xyz[1] + 3.0 * xyz[2]
    if denom <= 1e-12:
        return (0.0, 0.0)
    return (4.0 * xyz[0] / denom, 9.0 * xyz[1] / denom)


def xyz_to_cct(xyz: list[float]) -> float:
    x, y, _ = xyz_to_xyy(xyz)
    if abs(0.1858 - y) < 1e-6:
        return 0.0
    n = (x - 0.3320) / (0.1858 - y)
    return 449.0 * (n ** 3) + 3525.0 * (n ** 2) + 6823.3 * n + 5520.33


def xyz_to_lab(xyz: list[float], wp: list[float]) -> tuple[float, float, float]:
    def f(t: float) -> float:
        d = 6.0 / 29.0
        return t ** (1.0 / 3.0) if t > d ** 3 else (t / (3.0 * d * d) + 4.0 / 29.0)

    xr = max(xyz[0] / max(wp[0], 1e-12), 0.0)
    yr = max(xyz[1] / max(wp[1], 1e-12), 0.0)
    zr = max(xyz[2] / max(wp[2], 1e-12), 0.0)
    fx, fy, fz = f(xr), f(yr), f(zr)
    return (116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz))


def ciede2000(lab1: tuple[float, float, float], lab2: tuple[float, float, float]) -> float:
    L1, a1, b1 = lab1
    L2, a2, b2 = lab2
    C1 = math.hypot(a1, b1)
    C2 = math.hypot(a2, b2)
    Cbar = 0.5 * (C1 + C2)
    Cbar7 = Cbar ** 7
    G = 0.5 * (1.0 - math.sqrt(Cbar7 / (Cbar7 + 25.0 ** 7)))
    a1p = (1.0 + G) * a1
    a2p = (1.0 + G) * a2
    C1p = math.hypot(a1p, b1)
    C2p = math.hypot(a2p, b2)

    def hp(a: float, b: float) -> float:
        if abs(a) < 1e-12 and abs(b) < 1e-12:
            return 0.0
        ang = math.degrees(math.atan2(b, a))
        return ang + 360.0 if ang < 0.0 else ang

    h1p = hp(a1p, b1)
    h2p = hp(a2p, b2)
    dLp = L2 - L1
    dCp = C2p - C1p
    if C1p * C2p == 0.0:
        dhp = 0.0
        Hbarp = h1p + h2p
    else:
        dhp = h2p - h1p
        if dhp > 180.0:
            dhp -= 360.0
        elif dhp < -180.0:
            dhp += 360.0
        if abs(h1p - h2p) <= 180.0:
            Hbarp = 0.5 * (h1p + h2p)
        elif h1p + h2p < 360.0:
            Hbarp = 0.5 * (h1p + h2p + 360.0)
        else:
            Hbarp = 0.5 * (h1p + h2p - 360.0)

    dHp = 2.0 * math.sqrt(C1p * C2p) * math.sin(math.radians(0.5 * dhp))
    Lbarp = 0.5 * (L1 + L2)
    Cbarp = 0.5 * (C1p + C2p)
    T = (
        1.0
        - 0.17 * math.cos(math.radians(Hbarp - 30.0))
        + 0.24 * math.cos(math.radians(2.0 * Hbarp))
        + 0.32 * math.cos(math.radians(3.0 * Hbarp + 6.0))
        - 0.20 * math.cos(math.radians(4.0 * Hbarp - 63.0))
    )
    dTheta = 30.0 * math.exp(-(((Hbarp - 275.0) / 25.0) ** 2))
    RC = 2.0 * math.sqrt((Cbarp ** 7) / (Cbarp ** 7 + 25.0 ** 7))
    SL = 1.0 + (0.015 * ((Lbarp - 50.0) ** 2)) / math.sqrt(20.0 + ((Lbarp - 50.0) ** 2))
    SC = 1.0 + 0.045 * Cbarp
    SH = 1.0 + 0.015 * Cbarp * T
    RT = -math.sin(math.radians(2.0 * dTheta)) * RC
    return math.sqrt(
        (dLp / SL) ** 2
        + (dCp / SC) ** 2
        + (dHp / SH) ** 2
        + RT * (dCp / SC) * (dHp / SH)
    )


# ---------------------------------------------------------------------------
# DCL3 v3 Binary Codec
# ---------------------------------------------------------------------------
def format_flags(flags: int) -> str:
    active = [n for bit, n in FLAG_NAMES if flags & bit]
    return "|".join(active) if active else "NONE"


def encode_profile(
    flags: int,
    gain_q8: list[int],
    mtx2_q9: list[int],
    gamma_q10: list[list[int]],
    name: str,
    chroma4q: bytes = CHROMA4Q_UNITY,
    enh_en: int = 0,
    enh8: bytes = bytes(8),
    dsi_wrcabc: int = 0,
    vph_cabc_en: int = 0,
    vph_cabc_mode: int = 0,
    vph_cabc_p4: bytes = VPH_CABC_P4_BYPASS,
    vph_cabc_sub_en: int = 1,
    vph_cabc_sub_p4: bytes = VPH_CABC_SUB_P4_STOCK,
    vph_cabc_sub_thr: int = 0,
    ycc2rgb: list[int] | None = None,
) -> bytes:
    if ycc2rgb is None:
        ycc2rgb = YCC2RGB_BT601
    if flags & ~DCAL_F_VALID_MASK:
        raise ValueError(f"Unsupported DCAL flags bits: 0x{flags:x}")
    if len(gain_q8) != 3 or any(not (1 <= int(v) <= 512) for v in gain_q8):
        raise ValueError(f"gain_q8 out of range: {gain_q8}")
    if len(mtx2_q9) != 9 or any(not (-1024 <= int(v) <= 1023) for v in mtx2_q9):
        raise ValueError(f"mtx2_q9 out of range: {mtx2_q9}")
    if len(gamma_q10) != 3 or any(
        len(row) != 49 or any(not (0 <= int(v) <= 2047) for v in row)
        for row in gamma_q10
    ):
        raise ValueError("gamma_q10 must be 3x49 values in 0..2047")
    if len(chroma4q) != 32 or len(enh8) != 8 or len(vph_cabc_p4) != 4 or len(vph_cabc_sub_p4) != 4:
        raise ValueError("Invalid hardware register buffer length")
    if len(ycc2rgb) != 9 or any(not (-1024 <= int(v) <= 1023) for v in ycc2rgb):
        raise ValueError(f"ycc2rgb out of range: {ycc2rgb}")

    buf = bytearray(DCAL_PROFILE_SIZE)
    struct.pack_into("<I", buf, 0, flags)
    struct.pack_into("<3H", buf, 4, *(int(v) for v in gain_q8))
    struct.pack_into("<9h", buf, 10, *(int(v) for v in mtx2_q9))
    for c in range(3):
        for i in range(49):
            struct.pack_into("<H", buf, 28 + (c * 49 + i) * 2, int(gamma_q10[c][i]))
    nb = name.encode("ascii", errors="ignore")[:15]
    buf[324 : 324 + len(nb)] = nb
    buf[340:372] = chroma4q
    buf[372] = int(enh_en) & 1
    buf[373:381] = enh8
    buf[381] = int(dsi_wrcabc) & 0xFF
    buf[382] = int(vph_cabc_en) & 1
    buf[383] = int(vph_cabc_mode) & 7
    buf[384:388] = vph_cabc_p4
    buf[388] = int(vph_cabc_sub_en) & 1
    buf[389:393] = vph_cabc_sub_p4
    struct.pack_into("<H", buf, 394, int(vph_cabc_sub_thr) & 0x1FF)
    struct.pack_into("<9h", buf, 396, *(int(v) for v in ycc2rgb))
    return bytes(buf)


def encode_dcal_bin(
    gain_q8: list[int],
    mtx2_q9: list[int],
    gamma_q10: list[list[int]],
    name: str,
    flags: int,
    master_enable: int = 1,
    **hw_opts: Any,
) -> bytes:
    lcd_bin = encode_profile(flags, gain_q8, mtx2_q9, gamma_q10, name, **hw_opts)
    evf_bin = encode_profile(
        0,
        [256, 256, 256],
        [512, 0, 0, 0, 512, 0, 0, 0, 512],
        [[1024] * 49 for _ in range(3)],
        "EVF_STOCK",
    )
    body = struct.pack("<4I", 1 if master_enable else 0, 0, 0, 0) + lcd_bin + evf_bin
    crc = zlib.crc32(body) & 0xFFFFFFFF
    hdr = struct.pack("<4I", DCAL_FILE_MAGIC, DCAL_FILE_VERSION, DCAL_FILE_SIZE, crc)
    blob = hdr + body
    if len(blob) != DCAL_FILE_SIZE:
        raise AssertionError(f"Expected {DCAL_FILE_SIZE} B, got {len(blob)}")
    return blob


def decode_dcal_bin(path: Path) -> dict[str, Any]:
    blob = path.read_bytes()
    if len(blob) != DCAL_FILE_SIZE:
        raise ValueError(f"Expected {DCAL_FILE_SIZE} B, got {len(blob)} B in {path}")
    magic, version, size, crc = struct.unpack_from("<4I", blob, 0)
    if magic != DCAL_FILE_MAGIC:
        raise ValueError(f"Bad magic 0x{magic:08x} (expected DCL3 0x{DCAL_FILE_MAGIC:08x})")
    if version != DCAL_FILE_VERSION or size != DCAL_FILE_SIZE:
        raise ValueError(f"Bad version/size: v{version} {size} B")
    calc_crc = zlib.crc32(blob[16:]) & 0xFFFFFFFF
    if calc_crc != crc:
        raise ValueError(f"CRC32 mismatch: file=0x{crc:08x} calc=0x{calc_crc:08x}")
    (master_enable,) = struct.unpack_from("<I", blob, 16)
    lcd = blob[32 : 32 + DCAL_PROFILE_SIZE]
    (flags,) = struct.unpack_from("<I", lcd, 0)
    gain_q8 = list(struct.unpack_from("<3H", lcd, 4))
    mtx2_q9 = list(struct.unpack_from("<9h", lcd, 10))
    gamma_q10 = [
        list(struct.unpack_from("<49H", lcd, 28 + c * 49 * 2))
        for c in range(3)
    ]
    name = lcd[324:340].split(b"\x00", 1)[0].decode("ascii", errors="ignore")
    (vph_cabc_sub_thr,) = struct.unpack_from("<H", lcd, 394)
    ycc2rgb = list(struct.unpack_from("<9h", lcd, 396))
    return {
        "crc32": crc,
        "sha256": hashlib.sha256(blob).hexdigest(),
        "size": len(blob),
        "master_enable": master_enable,
        "flags": flags,
        "gain_q8": gain_q8,
        "mtx2_q9": mtx2_q9,
        "gamma_q10": gamma_q10,
        "name": name,
        "chroma4q": bytes(lcd[340:372]),
        "enh_en": int(lcd[372]),
        "enh8": bytes(lcd[373:381]),
        "dsi_wrcabc": int(lcd[381]),
        "vph_cabc_en": int(lcd[382]),
        "vph_cabc_mode": int(lcd[383]),
        "vph_cabc_p4": bytes(lcd[384:388]),
        "vph_cabc_sub_en": int(lcd[388]),
        "vph_cabc_sub_p4": bytes(lcd[389:393]),
        "vph_cabc_sub_thr": int(vph_cabc_sub_thr),
        "ycc2rgb": ycc2rgb,
    }


def print_dcal_info(path: Path) -> None:
    d = decode_dcal_bin(path)
    m = d["mtx2_q9"]
    row_sums = [sum(m[0:3]), sum(m[3:6]), sum(m[6:9])]
    print(f"File: {path} ({d['size']} B) | Name='{d['name']}' | master={d['master_enable']}")
    print(f"  CRC32=0x{d['crc32']:08x} | SHA256={d['sha256'][:16]}...")
    print(f"  Flags=0x{d['flags']:04x} ({format_flags(d['flags'])})")
    print(f"  gain_q8={d['gain_q8']}")
    print(f"  mtx2_q9={[m[0:3], m[3:6], m[6:9]]} (row_sums={row_sums})")
    print(f"  vph_cabc: en={d['vph_cabc_en']} mode={d['vph_cabc_mode']} p4={[hex(b) for b in d['vph_cabc_p4']]}")
    print(f"  ycc2rgb={d['ycc2rgb']}")
    for c, ch in enumerate("RGB"):
        g = d["gamma_q10"][c]
        print(f"  gamma {ch}: [0]={g[0]} [8]={g[8]} [15]={g[15]} [23]={g[23]} [27]={g[27]} [36]={g[36]} [40..48]={g[40]}..{g[48]}")


# ---------------------------------------------------------------------------
# Pure-Python Baseline DCT (SOF0) 4:2:2 JPEG Encoder + Sony-Compatible EXIF
# ---------------------------------------------------------------------------
_DC_LUM_BITS = [0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0]
_DC_LUM_VALS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]
_DC_CHR_BITS = [0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0]
_DC_CHR_VALS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]
# Standard ISO/IEC 10918-1 Annex K.5 (lum AC) & K.6 (chrom AC) tables
# (verified byte-for-byte against native ILCE-1 DSC09200.JPG).
_AC_LUM_BITS = [0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125]
_AC_LUM_VALS = [1, 2, 3, 0, 4, 17, 5, 18, 33, 49, 65, 6, 19, 81, 97, 7, 34, 113, 20, 50, 129, 145, 161, 8, 35, 66, 177, 193, 21, 82, 209, 240, 36, 51, 98, 114, 130, 9, 10, 22, 23, 24, 25, 26, 37, 38, 39, 40, 41, 42, 52, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250]
_AC_CHR_BITS = [0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119]
_AC_CHR_VALS = [0, 1, 2, 3, 17, 4, 5, 33, 49, 6, 18, 65, 81, 7, 97, 113, 19, 34, 50, 129, 8, 20, 66, 145, 161, 177, 193, 9, 35, 51, 82, 240, 21, 98, 114, 209, 10, 22, 36, 52, 225, 37, 241, 23, 24, 25, 26, 38, 39, 40, 41, 42, 53, 54, 55, 56, 57, 58, 67, 68, 69, 70, 71, 72, 73, 74, 83, 84, 85, 86, 87, 88, 89, 90, 99, 100, 101, 102, 103, 104, 105, 106, 115, 116, 117, 118, 119, 120, 121, 122, 130, 131, 132, 133, 134, 135, 136, 137, 138, 146, 147, 148, 149, 150, 151, 152, 153, 154, 162, 163, 164, 165, 166, 167, 168, 169, 170, 178, 179, 180, 181, 182, 183, 184, 185, 186, 194, 195, 196, 197, 198, 199, 200, 201, 202, 210, 211, 212, 213, 214, 215, 216, 217, 218, 226, 227, 228, 229, 230, 231, 232, 233, 234, 242, 243, 244, 245, 246, 247, 248, 249, 250]


def _build_huff_codes(bits: list[int], vals: list[int]) -> dict[int, tuple[int, int]]:
    table: dict[int, tuple[int, int]] = {}
    code = 0
    idx = 0
    for length_idx, count in enumerate(bits):
        length = length_idx + 1
        for _ in range(count):
            table[vals[idx]] = (code, length)
            code += 1
            idx += 1
        code <<= 1
    return table


_DC_LUM_TBL = _build_huff_codes(_DC_LUM_BITS, _DC_LUM_VALS)
_DC_CHR_TBL = _build_huff_codes(_DC_CHR_BITS, _DC_CHR_VALS)
_AC_LUM_TBL = _build_huff_codes(_AC_LUM_BITS, _AC_LUM_VALS)
_AC_CHR_TBL = _build_huff_codes(_AC_CHR_BITS, _AC_CHR_VALS)


def _rgb_to_ycbcr_u8(rgb: list[int]) -> tuple[int, int, int]:
    r, g, b = rgb
    y = int(clamp(round(0.299 * r + 0.587 * g + 0.114 * b), 0, 255))
    cb = int(clamp(round(128.0 - 0.168736 * r - 0.331264 * g + 0.5 * b), 0, 255))
    cr = int(clamp(round(128.0 + 0.5 * r - 0.418688 * g - 0.081312 * b), 0, 255))
    return (y, cb, cr)


class _BitWriter:
    __slots__ = ("out", "acc", "nbits")

    def __init__(self) -> None:
        self.out = bytearray()
        self.acc = 0
        self.nbits = 0

    def write_bits(self, val: int, length: int) -> None:
        if length <= 0:
            return
        self.acc = (self.acc << length) | (val & ((1 << length) - 1))
        self.nbits += length
        while self.nbits >= 8:
            self.nbits -= 8
            b = (self.acc >> self.nbits) & 0xFF
            self.out.append(b)
            if b == 0xFF:
                self.out.append(0x00)
        self.acc &= (1 << self.nbits) - 1

    def flush(self) -> bytes:
        if self.nbits > 0:
            pad = 8 - self.nbits
            b = ((self.acc << pad) | ((1 << pad) - 1)) & 0xFF
            self.out.append(b)
            if b == 0xFF:
                self.out.append(0x00)
            self.nbits = 0
            self.acc = 0
        return bytes(self.out)


def _seg(marker: int, payload: bytes) -> bytes:
    return struct.pack(">HH", marker, len(payload) + 2) + payload


def _encode_uniform_422_scan(
    width: int,
    height: int,
    fg_rgb: list[int],
    bg_rgb: list[int],
    rect_mcu: tuple[int, int, int, int],
) -> bytes:
    """Encode exact 4:2:2 Baseline DCT JPEG (without APP1) where every 8x8 block is uniform.

    rect_mcu = (mx0, mx1, my0, my1) in 16x8 MCU coordinates.
    """
    if width % 16 != 0 or height % 8 != 0:
        raise ValueError("Dimensions must be multiples of 16x8 for exact 4:2:2 MCU grid")
    mcus_w = width // 16
    mcus_h = height // 8
    mx0, mx1, my0, my1 = rect_mcu
    fg_ycc = _rgb_to_ycbcr_u8(fg_rgb)
    bg_ycc = _rgb_to_ycbcr_u8(bg_rgb)
    # 2D DCT-II DC for uniform 8x8 block with all-1s DQT is exactly 8 * (val - 128).
    fg_dc = (8 * (fg_ycc[0] - 128), 8 * (fg_ycc[1] - 128), 8 * (fg_ycc[2] - 128))
    bg_dc = (8 * (bg_ycc[0] - 128), 8 * (bg_ycc[1] - 128), 8 * (bg_ycc[2] - 128))

    bw = _BitWriter()
    prev_y = 0
    prev_cb = 0
    prev_cr = 0
    eob_lum_code, eob_lum_len = _AC_LUM_TBL[0x00]
    eob_chr_code, eob_chr_len = _AC_CHR_TBL[0x00]

    def emit_block(
        dc: int,
        prev: int,
        dc_tbl: dict[int, tuple[int, int]],
        eob_code: int,
        eob_len: int,
    ) -> int:
        diff = dc - prev
        if diff == 0:
            c, ln = dc_tbl[0]
            bw.write_bits(c, ln)
        else:
            mag = abs(diff)
            cat = mag.bit_length()
            c, ln = dc_tbl[cat]
            bw.write_bits(c, ln)
            bits = diff if diff > 0 else (diff + (1 << cat) - 1)
            bw.write_bits(bits, cat)
        bw.write_bits(eob_code, eob_len)
        return dc

    for my in range(mcus_h):
        in_y = my0 <= my < my1
        for mx in range(mcus_w):
            dc_y, dc_cb, dc_cr = fg_dc if (in_y and mx0 <= mx < mx1) else bg_dc
            prev_y = emit_block(dc_y, prev_y, _DC_LUM_TBL, eob_lum_code, eob_lum_len)
            prev_y = emit_block(dc_y, prev_y, _DC_LUM_TBL, eob_lum_code, eob_lum_len)
            prev_cb = emit_block(dc_cb, prev_cb, _DC_CHR_TBL, eob_chr_code, eob_chr_len)
            prev_cr = emit_block(dc_cr, prev_cr, _DC_CHR_TBL, eob_chr_code, eob_chr_len)

    # Build minimal JFIF-free Baseline DCT 4:2:2 stream (DQT all-1s for exact lossless DC)
    dqt0 = bytes([0x00]) + bytes([1] * 64)
    dqt1 = bytes([0x01]) + bytes([1] * 64)
    sof0 = struct.pack(">BHHB", 8, height, width, 3) + bytes([
        1, 0x21, 0,  # Y:  H=2, V=1, QT=0
        2, 0x11, 1,  # Cb: H=1, V=1, QT=1
        3, 0x11, 1,  # Cr: H=1, V=1, QT=1
    ])
    dht_dc0 = bytes([0x00]) + bytes(_DC_LUM_BITS) + bytes(_DC_LUM_VALS)
    dht_dc1 = bytes([0x01]) + bytes(_DC_CHR_BITS) + bytes(_DC_CHR_VALS)
    dht_ac0 = bytes([0x10]) + bytes(_AC_LUM_BITS) + bytes(_AC_LUM_VALS)
    dht_ac1 = bytes([0x11]) + bytes(_AC_CHR_BITS) + bytes(_AC_CHR_VALS)
    sos = bytes([3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0])

    return b"".join([
        _seg(0xFFDB, dqt0),
        _seg(0xFFDB, dqt1),
        _seg(0xFFC0, sof0),
        _seg(0xFFC4, dht_dc0),
        _seg(0xFFC4, dht_dc1),
        _seg(0xFFC4, dht_ac0),
        _seg(0xFFC4, dht_ac1),
        _seg(0xFFDA, sos),
        bw.flush(),
    ])


def _build_exif_app1(width: int, height: int, thumb_jpeg: bytes, dt_str: str) -> bytes:
    """Build little-endian TIFF EXIF APP1 payload with SONY ILCE-1 tags + IFD1 thumbnail."""
    # Type codes: 2=ASCII, 3=SHORT, 4=LONG, 5=RATIONAL, 7=UNDEFINED
    def make_ifd(entries: list[tuple[int, int, int, bytes]], base_off: int, next_ifd_off: int) -> tuple[bytes, bytes]:
        # entries must be sorted by tag ID ascending
        entries = sorted(entries, key=lambda e: e[0])
        ifd = bytearray()
        ifd += struct.pack("<H", len(entries))
        extra = bytearray()
        extra_off = base_off + 2 + len(entries) * 12 + 4
        for tag, ftype, count, val in entries:
            if len(val) <= 4:
                val_field = val.ljust(4, b"\x00")
            else:
                val_field = struct.pack("<I", extra_off + len(extra))
                extra += val
                if len(extra) & 1:
                    extra += b"\x00"
            ifd += struct.pack("<HHI", tag, ftype, count) + val_field
        ifd += struct.pack("<I", next_ifd_off)
        return bytes(ifd), bytes(extra)

    dt_b = dt_str.encode("ascii") + b"\x00"
    make_b = b"SONY\x00"
    model_b = b"ILCE-1\x00"
    sw_b = b"ILCE-1 v4.00\x00"
    rat_350 = struct.pack("<II", 350, 1)
    rat_72 = struct.pack("<II", 72, 1)

    # First pass to compute exact offsets (TIFF header is 8 bytes)
    ifd0_off = 8
    n_ifd0 = 10
    n_exif = 8
    n_ifd1 = 6

    def build_ifd0_entries(exif_off: int) -> list[tuple[int, int, int, bytes]]:
        return [
            (0x010F, 2, len(make_b), make_b),
            (0x0110, 2, len(model_b), model_b),
            (0x0112, 3, 1, struct.pack("<H", 1)),
            (0x011A, 5, 1, rat_350),
            (0x011B, 5, 1, rat_350),
            (0x0128, 3, 1, struct.pack("<H", 2)),
            (0x0131, 2, len(sw_b), sw_b),
            (0x0132, 2, len(dt_b), dt_b),
            (0x0213, 3, 1, struct.pack("<H", 2)),
            (0x8769, 4, 1, struct.pack("<I", exif_off)),
        ]

    def build_exif_entries() -> list[tuple[int, int, int, bytes]]:
        return [
            (0x9000, 7, 4, b"0232"),
            (0x9003, 2, len(dt_b), dt_b),
            (0x9004, 2, len(dt_b), dt_b),
            (0x9101, 7, 4, b"\x01\x02\x03\x00"),
            (0xA000, 7, 4, b"0100"),
            (0xA001, 3, 1, struct.pack("<H", 1)),
            (0xA002, 4, 1, struct.pack("<I", width)),
            (0xA003, 4, 1, struct.pack("<I", height)),
        ]

    def build_ifd1_entries(thumb_off: int) -> list[tuple[int, int, int, bytes]]:
        return [
            (0x0103, 3, 1, struct.pack("<H", 6)),
            (0x011A, 5, 1, rat_72),
            (0x011B, 5, 1, rat_72),
            (0x0128, 3, 1, struct.pack("<H", 2)),
            (0x0201, 4, 1, struct.pack("<I", thumb_off)),
            (0x0202, 4, 1, struct.pack("<I", len(thumb_jpeg))),
        ]

    # Measure sizes stably (fixed entry counts -> fixed extra lengths)
    _, ifd0_extra = make_ifd(build_ifd0_entries(0), ifd0_off, 0)
    exif_off = ifd0_off + 2 + n_ifd0 * 12 + 4 + len(ifd0_extra)
    _, exif_extra = make_ifd(build_exif_entries(), exif_off, 0)
    ifd1_off = exif_off + 2 + n_exif * 12 + 4 + len(exif_extra)
    _, ifd1_extra = make_ifd(build_ifd1_entries(0), ifd1_off, 0)
    thumb_off = ifd1_off + 2 + n_ifd1 * 12 + 4 + len(ifd1_extra)

    ifd0_bin, ifd0_extra = make_ifd(build_ifd0_entries(exif_off), ifd0_off, ifd1_off)
    exif_bin, exif_extra = make_ifd(build_exif_entries(), exif_off, 0)
    ifd1_bin, ifd1_extra = make_ifd(build_ifd1_entries(thumb_off), ifd1_off, 0)

    tiff = (
        b"II"
        + struct.pack("<HI", 0x002A, ifd0_off)
        + ifd0_bin + ifd0_extra
        + exif_bin + exif_extra
        + ifd1_bin + ifd1_extra
        + thumb_jpeg
    )
    return _seg(0xFFE1, b"Exif\x00\x00" + tiff)


def generate_patch_jpeg(
    fg_rgb: list[int],
    mode: str = "fullscreen",
    width: int = 1440,
    height: int = 960,
    dt_str: str = "2026:12:31 12:00:00",
) -> bytes:
    bg_rgb = [118, 118, 118]
    if mode == "window20":
        # 640x432 centered on 1440x960 = exact 20.00% area, 16x8 MCU aligned
        pw_mcus = max(2, round((width * math.sqrt(0.20)) / 16.0))
        ph_mcus = max(2, round((height * math.sqrt(0.20)) / 8.0))
        mx0 = (width // 16 - pw_mcus) // 2
        my0 = (height // 8 - ph_mcus) // 2
        rect_main = (mx0, mx0 + pw_mcus, my0, my0 + ph_mcus)
        # Matching 160x120 thumbnail (10x15 MCUs)
        rect_thumb = (3, 7, 4, 11)
    else:
        bg_rgb = fg_rgb
        rect_main = (0, width // 16, 0, height // 8)
        rect_thumb = (0, 10, 0, 15)

    thumb_jpeg = b"\xFF\xD8" + _encode_uniform_422_scan(160, 120, fg_rgb, bg_rgb, rect_thumb) + b"\xFF\xD9"
    app1 = _build_exif_app1(width, height, thumb_jpeg, dt_str)
    body = _encode_uniform_422_scan(width, height, fg_rgb, bg_rgb, rect_main)
    return b"\xFF\xD8" + app1 + body + b"\xFF\xD9"


# ---------------------------------------------------------------------------
# ArgyllCMS spotread Wrapper
# ---------------------------------------------------------------------------
_RE_XYZ = re.compile(
    r"Result is XYZ:\s*([+-]?\d+(?:\.\d+)?)\s+([+-]?\d+(?:\.\d+)?)\s+([+-]?\d+(?:\.\d+)?)"
)
_RE_YXY = re.compile(
    r"Yxy:\s*([+-]?\d+(?:\.\d+)?)\s+([+-]?\d+(?:\.\d+)?)\s+([+-]?\d+(?:\.\d+)?)"
)


_RE_ANSI_SEP = re.compile(r"\x1b\[\d*[CD]|\x1b\[\d*;\d*[Hf]")
_RE_ANSI_STRIP = re.compile(r"\x1b\[[0-9;?]*[ -/]*[@-~]|\x1b\][^\x07]*\x07")


def _clean_ansi(text: str) -> str:
    return _RE_ANSI_STRIP.sub("", _RE_ANSI_SEP.sub(" ", text))


def _is_diffuser_error(text_lower: str) -> bool:
    return "wrong position" in text_lower or "ambient filter should be removed" in text_lower


def _parse_spotread_output(output: str, returncode: int | None = None) -> dict[str, Any]:
    if _is_diffuser_error(output.lower()):
        raise RuntimeError(
            "校色仪挡光板/环境光漫射罩未移开！请把 i1Display3 前方的白色漫射罩旋开露出演镜头后再测。"
        )
    m = _RE_XYZ.search(output)
    if not m:
        rc_info = f"（退出码 {returncode}）" if returncode is not None else ""
        raise RuntimeError(f"spotread 未返回有效 XYZ{rc_info}:\n{output}")
    xyz = [float(m.group(1)), float(m.group(2)), float(m.group(3))]
    my = _RE_YXY.search(output)
    if my:
        xyy = [float(my.group(2)), float(my.group(3)), float(my.group(1))]
    else:
        x, y, Y = xyz_to_xyy(xyz)
        xyy = [x, y, Y]
    return {
        "XYZ": xyz,
        "xyY": xyy,
        "Y_nits": xyz[1],
        "CCT": xyz_to_cct(xyz),
        "raw": m.group(0),
    }


def _build_spotread_args(
    spotread: Path,
    mode: str = "e",
    ccss: Path | None = None,
    display_type: str = "n",
    port: int = 1,
    one_shot: bool = True,
) -> list[str]:
    if not spotread.is_file():
        raise FileNotFoundError(f"spotread not found: {spotread}")
    args = [str(spotread), f"-{mode}", "-x"]
    if one_shot:
        args.append("-O")
    args.extend(["-c", str(port)])
    if mode.startswith("e"):
        args.extend(["-y", display_type])
    if ccss is not None:
        args.extend(["-X", str(ccss)])
    return args


def run_spotread_once(
    spotread: Path,
    mode: str = "e",
    ccss: Path | None = None,
    display_type: str = "n",
    port: int = 1,
    timeout_s: float = 20.0,
) -> dict[str, Any]:
    args = _build_spotread_args(
        spotread, mode=mode, ccss=ccss, display_type=display_type, port=port, one_shot=True
    )

    proc = subprocess.Popen(
        args,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )
    lines: list[str] = []
    start = time.monotonic()
    try:
        assert proc.stdout is not None
        while True:
            if time.monotonic() - start > timeout_s:
                proc.kill()
                raise TimeoutError(f"spotread timed out after {timeout_s:.1f}s")
            line = proc.stdout.readline()
            if not line:
                break
            lines.append(line.rstrip("\r\n"))
            low = line.lower()
            if _is_diffuser_error(low):
                proc.kill()
                break
            if "result is xyz:" in low:
                # Let -O exit cleanly
                try:
                    proc.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    proc.kill()
                break
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=2.0)

    return _parse_spotread_output("\n".join(lines), returncode=proc.returncode)


class _SpotreadDiffuserError(RuntimeError):
    """Internal marker so diffuser errors never trigger a one-shot retry."""


class SpotreadSession:
    """Persistent ArgyllCMS spotread session (Win32 ConPTY) to skip repeated USB HID init."""

    _PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x00020016
    _EXTENDED_STARTUPINFO_PRESENT = 0x00080000
    _STARTF_USESTDHANDLES = 0x00000100
    _WAIT_TIMEOUT = 0x00000102

    def __init__(
        self,
        spotread: Path,
        mode: str = "e",
        ccss: Path | None = None,
        display_type: str = "n",
        port: int = 1,
        timeout_s: float = 25.0,
        verbose: bool = False,
    ) -> None:
        self.spotread = spotread
        self.mode = mode
        self.ccss = ccss
        self.display_type = display_type
        self.port = port
        self.timeout_s = timeout_s
        self.verbose = verbose
        self._win_ok = sys.platform == "win32"
        self._started = False
        self._k32: Any = None
        self._hpc: Any = None
        self._in_w: Any = None
        self._out_r: Any = None
        self._h_proc: Any = None
        self._h_thread: Any = None
        self._attr_buf: Any = None
        self._attr_init = False
        self._q: queue.Queue[bytes | None] = queue.Queue()
        self._reader: threading.Thread | None = None
        self._buf = ""

    def __enter__(self) -> SpotreadSession:
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        self.close()

    def _init_kernel32(self) -> Any:
        if self._k32 is not None:
            return self._k32
        k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        k32.CreatePipe.argtypes = [ctypes.POINTER(_wt.HANDLE), ctypes.POINTER(_wt.HANDLE), ctypes.c_void_p, _wt.DWORD]
        k32.CreatePipe.restype = _wt.BOOL
        k32.CreatePseudoConsole.argtypes = [_wt.DWORD, _wt.HANDLE, _wt.HANDLE, _wt.DWORD, ctypes.POINTER(_wt.HANDLE)]
        k32.CreatePseudoConsole.restype = _wt.LONG
        k32.ClosePseudoConsole.argtypes = [_wt.HANDLE]
        k32.InitializeProcThreadAttributeList.argtypes = [ctypes.c_void_p, _wt.DWORD, _wt.DWORD, ctypes.POINTER(ctypes.c_size_t)]
        k32.InitializeProcThreadAttributeList.restype = _wt.BOOL
        k32.UpdateProcThreadAttribute.argtypes = [
            ctypes.c_void_p, _wt.DWORD, ctypes.c_size_t, ctypes.c_void_p,
            ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p,
        ]
        k32.UpdateProcThreadAttribute.restype = _wt.BOOL
        k32.DeleteProcThreadAttributeList.argtypes = [ctypes.c_void_p]
        k32.CreateProcessW.argtypes = [
            _wt.LPCWSTR, _wt.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, _wt.BOOL,
            _wt.DWORD, ctypes.c_void_p, _wt.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p,
        ]
        k32.CreateProcessW.restype = _wt.BOOL
        k32.ReadFile.argtypes = [_wt.HANDLE, ctypes.c_void_p, _wt.DWORD, ctypes.POINTER(_wt.DWORD), ctypes.c_void_p]
        k32.ReadFile.restype = _wt.BOOL
        k32.WriteFile.argtypes = [_wt.HANDLE, ctypes.c_void_p, _wt.DWORD, ctypes.POINTER(_wt.DWORD), ctypes.c_void_p]
        k32.WriteFile.restype = _wt.BOOL
        k32.TerminateProcess.argtypes = [_wt.HANDLE, _wt.UINT]
        k32.WaitForSingleObject.argtypes = [_wt.HANDLE, _wt.DWORD]
        k32.WaitForSingleObject.restype = _wt.DWORD
        k32.CloseHandle.argtypes = [_wt.HANDLE]
        self._k32 = k32
        return k32

    def _is_alive(self) -> bool:
        if not self._started or not self._h_proc or self._k32 is None:
            return False
        return self._k32.WaitForSingleObject(self._h_proc, 0) == self._WAIT_TIMEOUT

    def _drain_queue(self) -> None:
        while True:
            try:
                self._q.get_nowait()
            except queue.Empty:
                break

    def _wait_for(self, needle_lower: str, timeout_s: float, check_diffuser: bool = True) -> bool:
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            remaining = deadline - time.monotonic()
            try:
                chunk = self._q.get(timeout=min(0.05, max(0.005, remaining)))
            except queue.Empty:
                continue
            if chunk is None:
                return False
            self._buf += _clean_ansi(chunk.decode("utf-8", "replace"))
            low = self._buf.lower()
            if check_diffuser and _is_diffuser_error(low):
                raise _SpotreadDiffuserError(
                    "校色仪挡光板/环境光漫射罩未移开！请把 i1Display3 前方的白色漫射罩旋开露出演镜头后再测。"
                )
            if needle_lower in low:
                return True
        return False

    def _send_bytes(self, data: bytes) -> None:
        if not self._in_w or self._k32 is None:
            raise RuntimeError("ConPTY stdin handle closed")
        nw = _wt.DWORD(0)
        if not self._k32.WriteFile(self._in_w, data, len(data), ctypes.byref(nw), None):
            raise RuntimeError(f"ConPTY WriteFile failed: err={ctypes.get_last_error()}")

    def _start(self) -> None:
        if not self._win_ok:
            raise RuntimeError("ConPTY unavailable on non-Windows platform")
        self.close()
        args = _build_spotread_args(
            self.spotread, mode=self.mode, ccss=self.ccss,
            display_type=self.display_type, port=self.port, one_shot=False,
        )
        k32 = self._init_kernel32()

        class _STARTUPINFOEXW(ctypes.Structure):
            _fields_ = [
                ("cb", _wt.DWORD), ("lpReserved", _wt.LPWSTR), ("lpDesktop", _wt.LPWSTR),
                ("lpTitle", _wt.LPWSTR), ("dwX", _wt.DWORD), ("dwY", _wt.DWORD),
                ("dwXSize", _wt.DWORD), ("dwYSize", _wt.DWORD), ("dwXCountChars", _wt.DWORD),
                ("dwYCountChars", _wt.DWORD), ("dwFillAttribute", _wt.DWORD), ("dwFlags", _wt.DWORD),
                ("wShowWindow", _wt.WORD), ("cbReserved2", _wt.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", _wt.HANDLE), ("hStdOutput", _wt.HANDLE), ("hStdError", _wt.HANDLE),
                ("lpAttributeList", ctypes.c_void_p),
            ]

        class _PROCESS_INFORMATION(ctypes.Structure):
            _fields_ = [
                ("hProcess", _wt.HANDLE), ("hThread", _wt.HANDLE),
                ("dwProcessId", _wt.DWORD), ("dwThreadId", _wt.DWORD),
            ]

        in_r, in_w, out_r, out_w = _wt.HANDLE(), _wt.HANDLE(), _wt.HANDLE(), _wt.HANDLE()
        if not k32.CreatePipe(ctypes.byref(in_r), ctypes.byref(in_w), None, 0):
            raise RuntimeError(f"CreatePipe(in) failed: err={ctypes.get_last_error()}")
        if not k32.CreatePipe(ctypes.byref(out_r), ctypes.byref(out_w), None, 0):
            k32.CloseHandle(in_r)
            k32.CloseHandle(in_w)
            raise RuntimeError(f"CreatePipe(out) failed: err={ctypes.get_last_error()}")

        self._in_w = in_w
        self._out_r = out_r
        hpc = _wt.HANDLE()
        try:
            hr = k32.CreatePseudoConsole((40 << 16) | 120, in_r, out_w, 0, ctypes.byref(hpc))
        finally:
            k32.CloseHandle(in_r)
            k32.CloseHandle(out_w)
        if hr != 0:
            self.close()
            raise RuntimeError(f"CreatePseudoConsole failed: hr={hr:#x}")
        self._hpc = hpc

        sz = ctypes.c_size_t(0)
        k32.InitializeProcThreadAttributeList(None, 1, 0, ctypes.byref(sz))
        attr_buf = ctypes.create_string_buffer(sz.value)
        if not k32.InitializeProcThreadAttributeList(attr_buf, 1, 0, ctypes.byref(sz)):
            self.close()
            raise RuntimeError(f"InitializeProcThreadAttributeList failed: err={ctypes.get_last_error()}")
        self._attr_buf = attr_buf
        self._attr_init = True
        if not k32.UpdateProcThreadAttribute(
            attr_buf, 0, self._PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            hpc, ctypes.sizeof(_wt.HANDLE), None, None,
        ):
            self.close()
            raise RuntimeError(f"UpdateProcThreadAttribute failed: err={ctypes.get_last_error()}")

        si = _STARTUPINFOEXW()
        si.cb = ctypes.sizeof(_STARTUPINFOEXW)
        si.dwFlags = self._STARTF_USESTDHANDLES  # NULL stdio handles -> bind to ConPTY even when parent is piped
        si.lpAttributeList = ctypes.addressof(attr_buf)
        pi = _PROCESS_INFORMATION()
        cmd = ctypes.create_unicode_buffer(subprocess.list2cmdline(args))
        t0 = time.monotonic()
        if not k32.CreateProcessW(
            None, cmd, None, None, False, self._EXTENDED_STARTUPINFO_PRESENT,
            None, None, ctypes.byref(si), ctypes.byref(pi),
        ):
            err = ctypes.get_last_error()
            self.close()
            raise RuntimeError(f"CreateProcessW(spotread) failed: err={err}")
        self._h_proc = pi.hProcess
        self._h_thread = pi.hThread
        self._q = queue.Queue()
        self._buf = ""

        out_handle = self._out_r
        q_ref = self._q

        def _reader() -> None:
            buf = ctypes.create_string_buffer(512)
            n = _wt.DWORD(0)
            while k32.ReadFile(out_handle, buf, 512, ctypes.byref(n), None) and n.value > 0:
                q_ref.put(buf.raw[: n.value])
            q_ref.put(None)

        self._reader = threading.Thread(target=_reader, daemon=True)
        self._reader.start()
        self._started = True

        try:
            ok = self._wait_for("take a reading", 10.0, check_diffuser=True)
        except _SpotreadDiffuserError:
            self.close()
            raise
        if not ok:
            tail = self._buf.strip()[-300:]
            self.close()
            raise RuntimeError(f"spotread 常驻会话启动失败:\n{tail}")
        if self.verbose:
            print(f"[OK] i1Display3 常驻会话已就绪 ({time.monotonic() - t0:.1f}s)，无需每色块重连 USB。")

    def read(self) -> dict[str, Any]:
        if not self._win_ok:
            return run_spotread_once(
                self.spotread, mode=self.mode, ccss=self.ccss,
                display_type=self.display_type, port=self.port, timeout_s=self.timeout_s,
            )
        if not self._is_alive():
            try:
                self._start()
            except _SpotreadDiffuserError:
                raise
            except Exception:
                self._win_ok = False
                return run_spotread_once(
                    self.spotread, mode=self.mode, ccss=self.ccss,
                    display_type=self.display_type, port=self.port, timeout_s=self.timeout_s,
                )

        try:
            self._drain_queue()
            self._buf = ""
            self._send_bytes(b" ")
            ok = self._wait_for("result is xyz:", self.timeout_s, check_diffuser=True)
            if not ok:
                raise RuntimeError(f"spotread 常驻读数超时或提前退出:\n{self._buf.strip()[-300:]}")
            # Wait briefly for the trailing Yxy line & next prompt to finish flushing.
            self._wait_for("take a reading", 5.0, check_diffuser=False)
            return _parse_spotread_output(self._buf)
        except _SpotreadDiffuserError:
            self.close()
            raise
        except Exception:
            self.close()
            return run_spotread_once(
                self.spotread, mode=self.mode, ccss=self.ccss,
                display_type=self.display_type, port=self.port, timeout_s=self.timeout_s,
            )

    def close(self) -> None:
        k32 = self._k32
        if k32 is None:
            self._started = False
            return
        if self._h_proc and self._in_w and self._started:
            try:
                nw = _wt.DWORD(0)
                k32.WriteFile(self._in_w, b"q", 1, ctypes.byref(nw), None)
                if k32.WaitForSingleObject(self._h_proc, 1500) == self._WAIT_TIMEOUT:
                    k32.TerminateProcess(self._h_proc, 0)
                    k32.WaitForSingleObject(self._h_proc, 1000)
            except Exception:
                try:
                    k32.TerminateProcess(self._h_proc, 0)
                except Exception:
                    pass
        if self._hpc:
            k32.ClosePseudoConsole(self._hpc)
            self._hpc = None
        if self._attr_init and self._attr_buf is not None:
            k32.DeleteProcThreadAttributeList(self._attr_buf)
            self._attr_init = False
            self._attr_buf = None
        for attr in ("_h_proc", "_h_thread", "_in_w", "_out_r"):
            h = getattr(self, attr)
            if h:
                k32.CloseHandle(h)
                setattr(self, attr, None)
        self._reader = None
        self._started = False
        self._buf = ""


# ---------------------------------------------------------------------------
# Colorimetry Verification & DCL3 v3 Solver
# ---------------------------------------------------------------------------
def load_meter_json(path: Path) -> tuple[dict[str, Any], dict[int, dict[str, Any]]]:
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema") != "DCAL_METER_V1":
        raise ValueError(f"Unexpected schema {data.get('schema')!r} (expected 'DCAL_METER_V1')")
    patches = {int(p["index"]): p for p in data.get("patches", []) if "XYZ" in p and p["XYZ"] is not None}
    for req in (1, 9, 10, 11, 12):
        if req not in patches:
            raise ValueError(f"Measurement JSON missing required patch #{req}; present={sorted(patches)}")
    return data, patches


def _net_xyz_map(patches: dict[int, dict[str, Any]]) -> dict[int, list[float]]:
    blk = patches[1]["XYZ"]
    return {
        idx: [max(p["XYZ"][c] - blk[c], 0.0) for c in range(3)]
        for idx, p in patches.items()
    }


def verify_meter_json(path: Path, eotf: str = "srgb") -> dict[str, Any]:
    data, patches = load_meter_json(path)
    net = _net_xyz_map(patches)
    w_xyz = net[9]
    y_peak_abs = patches[9]["XYZ"][1]
    y_black_abs = patches[1]["XYZ"][1]
    contrast = y_peak_abs / max(y_black_abs, 1e-6)
    y_scale = w_xyz[1]
    wp_d65_scaled = [XYZ_D65[c] * y_scale for c in range(3)]
    wx, wy, _ = xyz_to_xyy(patches[9]["XYZ"])
    u_w, v_w = xyz_to_uv(patches[9]["XYZ"])
    u_d, v_d = xyz_to_uv(XYZ_D65)
    wp_duv = math.hypot(u_w - u_d, v_w - v_d)
    wp_cct = xyz_to_cct(patches[9]["XYZ"])

    print(f"Meter Verify: {path} ({len(patches)} patches | EOTF={eotf} | sensor={data.get('instrument', 'unknown')})")
    print(f"  Peak White: {y_peak_abs:.2f} cd/m^2 | Black: {y_black_abs:.3f} cd/m^2 | Contrast: {contrast:.0f}:1")
    print(f"  White xy=({wx:.4f}, {wy:.4f}) | CCT={wp_cct:.0f}K | D65 Δu'v'={wp_duv:.4f}")
    for lbl, idx in (("R", 10), ("G", 11), ("B", 12)):
        px, py, _ = xyz_to_xyy(net[idx])
        tx, ty = SRGB_PRIMARIES_XY[lbl]
        print(f"  Primary {lbl}: xy=({px:.4f}, {py:.4f}) vs sRGB ({tx:.4f}, {ty:.4f})")

    # Additivity diagnostics (critical for spotting active CABC / clipping / wrong YCC2RGB)
    rgb_sum = [net[10][c] + net[11][c] + net[12][c] for c in range(3)]
    add_w = [rgb_sum[c] / max(w_xyz[c], 1e-9) for c in range(3)]
    print(f"  Additivity (R+G+B)/W: [{add_w[0]:.3f}, {add_w[1]:.3f}, {add_w[2]:.3f}]")
    if 15 in net:
        rg_sum = [net[10][c] + net[11][c] for c in range(3)]
        add_y = [rg_sum[c] / max(net[15][c], 1e-9) for c in range(3)]
        print(f"  Additivity (R+G)/Y  : [{add_y[0]:.3f}, {add_y[1]:.3f}, {add_y[2]:.3f}]")

    # Compare every patch against D65-referenced target sRGB XYZ
    metrics: dict[int, dict[str, Any]] = {}
    for idx in sorted(patches):
        if idx == 1:
            continue
        p = patches[idx]
        tgt_xyz = [v * y_scale for v in rgb_to_xyz_norm(p["targetRGB"], eotf)]
        meas_xyz = net[idx]
        lm = xyz_to_lab(meas_xyz, wp_d65_scaled)
        lt = xyz_to_lab(tgt_xyz, wp_d65_scaled)
        sy = tgt_xyz[1] / max(meas_xyz[1], 1e-12)
        lm_ym = xyz_to_lab([c * sy for c in meas_xyz], wp_d65_scaled)
        u1, v1 = xyz_to_uv(meas_xyz)
        u2, v2 = xyz_to_uv(tgt_xyz)
        metrics[idx] = {
            "name": p["name"],
            "full": ciede2000(lm, lt),
            "chroma": ciede2000(lm_ym, lt),
            "duv": math.hypot(u1 - u2, v1 - v2),
            "y_rat": meas_xyz[1] / max(tgt_xyz[1], 1e-12),
        }

    all_ids = sorted(metrics)
    realistic_ids = [i for i in all_ids if _classify_patch(patches[i]) != "primary"]
    gray_ids = [i for i in all_ids if _classify_patch(patches[i]) == "gray"]
    nat_ids = [i for i in all_ids if _classify_patch(patches[i]) == "natural"]
    midsat_ids = [i for i in all_ids if _classify_patch(patches[i]) == "midsat"]
    prim_ids = [i for i in all_ids if _classify_patch(patches[i]) == "primary"]

    groups: list[tuple[str, list[int]]] = [
        ("All patches", all_ids),
        ("Realistic (no 100% RGBCMY)", realistic_ids),
        ("Grays", gray_ids),
        ("Portrait & Natural", nat_ids),
    ]
    if midsat_ids:
        groups.append(("Mid-Sat 50%", midsat_ids))
    groups.append(("100% RGBCMY", prim_ids))

    print("\n--- Summary vs Standard sRGB D65 ---")
    summary: dict[str, float] = {}
    for label, ids in groups:
        if not ids:
            continue
        mf = sum(metrics[i]["full"] for i in ids) / len(ids)
        xf = max(metrics[i]["full"] for i in ids)
        mc = sum(metrics[i]["chroma"] for i in ids) / len(ids)
        mu = sum(metrics[i]["duv"] for i in ids) / len(ids)
        summary[label] = mf
        if label == "Realistic (no 100% RGBCMY)" and len(ids) == 11:
            summary["11 Realistic (no RGBCMY)"] = mf
        extra = ""
        if label == "Grays":
            ccts = [xyz_to_cct(net[i]) for i in ids]
            max_gduv = max(metrics[i]["duv"] for i in ids)
            extra = f" | CCT {min(ccts):.0f}..{max(ccts):.0f}K | max Δu'v'={max_gduv:.4f}"
        tag = f"{label} ({len(ids)})"
        print(f"  {tag:30s} | Full ΔE00: {mf:5.2f} (max {xf:5.2f}) | Chroma: {mc:5.2f} | Δu'v': {mu:.4f}{extra}")

    spread_y = [
        float(p["spread_Y_pct"])
        for p in patches.values()
        if p.get("spread_Y_pct") is not None and float(p.get("Y_nits", p["XYZ"][1])) > 5.0
    ]
    spread_uv = [
        float(p["spread_duv"])
        for p in patches.values()
        if p.get("spread_duv") is not None
    ]
    if spread_y or spread_uv:
        y_txt = f"{max(spread_y):.2f}%" if spread_y else "n/a"
        uv_txt = f"{max(spread_uv):.4f}" if spread_uv else "n/a"
        print(f"  Repeatability (multi-sample)   | max spread_Y_pct (>5 nits): {y_txt} | max spread_duv: {uv_txt}")

    print("\n--- Per-Patch Breakdown ---")
    for idx in sorted(metrics):
        m = metrics[idx]
        print(
            f"  #{idx:2d} {m['name']:15s} | Full={m['full']:5.2f} | Chroma={m['chroma']:5.2f} "
            f"| Δu'v'={m['duv']:.4f} | Y_rat={m['y_rat']:.3f}"
        )
    return {"summary": summary, "metrics": metrics, "wp_cct": wp_cct, "wp_duv": wp_duv}


def _build_panel_tone_curves(
    patches: dict[int, dict[str, Any]],
    net: dict[int, list[float]],
    p_inv: list[list[float]],
) -> tuple[list[list[float]], list[list[float]]]:
    """Return monotonic (u_points, lin_points) per channel in panel-RGB space (0..1)."""
    gray_ids = sorted(
        (
            i for i in patches
            if i >= 2
            and patches[i]["targetRGB"][0] == patches[i]["targetRGB"][1] == patches[i]["targetRGB"][2]
        ),
        key=lambda i: patches[i]["targetRGB"][0],
    )
    w_lin = mat3_vec(p_inv, net[9])
    u_lists: list[list[float]] = []
    l_lists: list[list[float]] = []
    for c in range(3):
        us = [0.0]
        ls = [0.0]
        denom = max(w_lin[c], 1e-9)
        for idx in gray_ids:
            u = patches[idx]["targetRGB"][0] / 255.0
            lv = clamp(mat3_vec(p_inv, net[idx])[c] / denom, 0.0, 1.0)
            if u <= us[-1] + 1e-6:
                continue
            if lv < ls[-1]:
                lv = ls[-1]
            us.append(u)
            ls.append(lv)
        if us[-1] < 1.0 - 1e-6:
            us.append(1.0)
            ls.append(1.0)
        else:
            ls[-1] = 1.0
        u_lists.append(us)
        l_lists.append(ls)
    return u_lists, l_lists


def _parse_stock_gain(spec: str | None) -> list[int] | None:
    if spec is None or not spec.strip():
        return None
    parts = [p.strip() for p in spec.split(",")]
    if len(parts) != 3:
        raise ValueError(f"--stock-gain must be 3 comma-separated ints R,G,B (got {spec!r})")
    vals = [int(p) for p in parts]
    if any(not (1 <= v <= 255) for v in vals):
        raise ValueError(f"--stock-gain values must be in 1..255 (got {vals})")
    return vals


def _hw_gain_out(stock_g: int, gain_q8: int) -> int:
    return max(1, min(255, (int(stock_g) * int(gain_q8) + 128) >> 8))


def _pick_gain_q8_for_hw(stock_g: int, target_ghw: float, max_hw: int = 128) -> tuple[int, int]:
    t_hw = max(1, min(max_hw, int(round(target_ghw))))
    gq = int(clamp(round(t_hw * 256.0 / max(stock_g, 1)), 128, 320))
    while gq > 1 and _hw_gain_out(stock_g, gq) > max_hw:
        gq -= 1
    return gq, _hw_gain_out(stock_g, gq)


def _build_unclipped_tone_curves(
    patches: dict[int, dict[str, Any]],
    net: dict[int, list[float]],
    p_inv: list[list[float]],
    stock_gain: list[int],
) -> tuple[list[list[float]], list[list[float]], list[float], list[float]]:
    """Build unclipped (v_panel, lin) tone curves using factory VPH RGB gain (128 = 1.0)."""
    gray_ids = sorted(
        (
            i for i in patches
            if i >= 2
            and patches[i]["targetRGB"][0] == patches[i]["targetRGB"][1] == patches[i]["targetRGB"][2]
        ),
        key=lambda i: patches[i]["targetRGB"][0],
    )
    w_meas = [max(v, 1e-6) for v in mat3_vec(p_inv, net[9])]
    ref_c = 1 if stock_gain[1] <= 128 else min(range(3), key=lambda c: stock_gain[c])
    u_ref = [0.0]
    g_ref = [0.0]
    for idx in gray_ids:
        u = patches[idx]["targetRGB"][0] / 255.0
        if u <= u_ref[-1] + 1e-6:
            continue
        lv_ref = clamp(mat3_vec(p_inv, net[idx])[ref_c] / w_meas[ref_c], 0.0, 1.0)
        gv = lv_ref ** (1.0 / 2.2)
        if gv < g_ref[-1]:
            gv = g_ref[-1]
        u_ref.append(u)
        g_ref.append(gv)
    if u_ref[-1] < 1.0 - 1e-6:
        u_ref.append(1.0)
        g_ref.append(1.0)
    else:
        g_ref[-1] = 1.0

    v_lists: list[list[float]] = []
    l_lists: list[list[float]] = []
    for c in range(3):
        vs = [0.0]
        ls = [0.0]
        scale_c = stock_gain[c] / 128.0
        for idx in gray_ids:
            u = patches[idx]["targetRGB"][0] / 255.0
            lv = clamp(mat3_vec(p_inv, net[idx])[c] / w_meas[c], 0.0, 1.0)
            v = min(interp1d(u_ref, g_ref, u) * scale_c, 1.0)
            if v <= vs[-1] + 1e-6:
                if v >= 1.0 - 1e-6:
                    ls[-1] = max(ls[-1], lv)
                continue
            if lv < ls[-1]:
                lv = ls[-1]
            vs.append(v)
            ls.append(lv)
        if vs[-1] < 1.0 - 1e-6:
            g_hi = 2.2
            if len(vs) >= 2 and vs[-2] > 0.0 and ls[-2] > 0.0 and ls[-1] > ls[-2] and vs[-1] > vs[-2]:
                g_hi = clamp(math.log(ls[-1] / ls[-2]) / math.log(vs[-1] / vs[-2]), 1.5, 3.2)
            l_top = ls[-1] * ((1.0 / vs[-1]) ** g_hi)
            vs.append(1.0)
            ls.append(max(l_top, ls[-1]))
        v_lists.append(vs)
        l_lists.append(ls)
    return v_lists, l_lists, u_ref, g_ref


def _forward_model_xyz(
    rgb_u8: list[int],
    gain_q8: list[int],
    mtx2_q9: list[int],
    gamma_q10: list[list[int]],
    p_lcd: list[list[float]],
    u_lists: list[list[float]],
    l_lists: list[list[float]],
    stock_gain: list[int] | None = None,
    g_ref_curve: tuple[list[float], list[float]] | None = None,
) -> list[float]:
    c_in = [v / 255.0 for v in rgb_u8]
    c1 = [
        clamp(
            (mtx2_q9[r * 3] * c_in[0] + mtx2_q9[r * 3 + 1] * c_in[1] + mtx2_q9[r * 3 + 2] * c_in[2]) / 512.0,
            0.0,
            1.0,
        )
        for r in range(3)
    ]
    nodes = [float(i) for i in range(49)]
    lin = [0.0, 0.0, 0.0]
    for ch in range(3):
        node_x = interp1d(HW_GAMMA_CODE_XS, HW_GAMMA_NODE_YS, c1[ch] * 255.0)
        g_scale = interp1d(nodes, [v / 1024.0 for v in gamma_q10[ch]], node_x)
        if stock_gain is not None:
            g_hw = _hw_gain_out(stock_gain[ch], gain_q8[ch])
            g_base = interp1d(g_ref_curve[0], g_ref_curve[1], c1[ch]) if g_ref_curve is not None else c1[ch]
            c2 = clamp(g_base * g_scale * (g_hw / 128.0), 0.0, 1.0)
        else:
            c2 = clamp(c1[ch] * g_scale * (gain_q8[ch] / 256.0), 0.0, 1.0)
        lin[ch] = _interp_tone_fwd(u_lists[ch], l_lists[ch], c2)
    return mat3_vec(p_lcd, lin)


def _mtx2_weights(patches: dict[int, dict[str, Any]], fit_ids: list[int], profile: str) -> dict[int, float]:
    weights: dict[int, float] = {}
    for i in fit_ids:
        cat = _classify_patch(patches[i])
        if profile == "portrait":
            if i in (17, 25) or patches[i].get("name") in ("17_LightSkin", "25_DarkSkin"):
                weights[i] = 4.0
            elif cat == "natural":
                weights[i] = 3.0
            elif cat == "midsat":
                weights[i] = 2.5
            else:
                weights[i] = 0.4
        else:
            weights[i] = 2.0 if cat in ("natural", "midsat") else 1.0
    return weights


def _eval_mtx2_cost(
    m: list[int],
    patches: dict[int, dict[str, Any]],
    fit_ids: list[int],
    weights: dict[int, float],
    tgt_labs: dict[int, tuple[float, float, float]],
    wp: list[float],
    gain_q8: list[int],
    gamma_q10: list[list[int]],
    p_lcd: list[list[float]],
    u_lists: list[list[float]],
    l_lists: list[list[float]],
    stock_gain: list[int] | None = None,
    g_ref_curve: tuple[list[float], list[float]] | None = None,
) -> float:
    total = 0.0
    wsum = 0.0
    for i in fit_ids:
        xyz_pred = _forward_model_xyz(
            patches[i]["targetRGB"], gain_q8, m, gamma_q10, p_lcd, u_lists, l_lists,
            stock_gain=stock_gain, g_ref_curve=g_ref_curve,
        )
        de = ciede2000(xyz_to_lab(xyz_pred, wp), tgt_labs[i])
        w = weights[i]
        total += w * de * de
        wsum += w
    off = (m[1], m[2], m[3], m[5], m[6], m[7])
    reg = 1e-5 * sum(v * v for v in off)
    return math.sqrt(total / max(wsum, 1e-9)) + reg


def _print_pred_breakdown(
    prefix: str,
    patches: dict[int, dict[str, Any]],
    gain_q8: list[int],
    mtx2_q9: list[int],
    gamma_q10: list[list[int]],
    p_basis: list[list[float]],
    u_lists: list[list[float]],
    l_lists: list[list[float]],
    y_target_scale: float,
    eotf: str,
    stock_gain: list[int] | None = None,
    g_ref_curve: tuple[list[float], list[float]] | None = None,
) -> None:
    wp = [XYZ_D65[c] * y_target_scale for c in range(3)]
    pred_des: list[tuple[int, float]] = []
    for i in sorted(patches):
        if i == 1:
            continue
        xyz_p = _forward_model_xyz(
            patches[i]["targetRGB"], gain_q8, mtx2_q9, gamma_q10, p_basis, u_lists, l_lists,
            stock_gain=stock_gain, g_ref_curve=g_ref_curve,
        )
        xyz_t = [v * y_target_scale for v in rgb_to_xyz_norm(patches[i]["targetRGB"], eotf)]
        pred_des.append((i, ciede2000(xyz_to_lab(xyz_p, wp), xyz_to_lab(xyz_t, wp))))
    de_all = sum(d for _, d in pred_des) / len(pred_des)
    real_des = [d for i, d in pred_des if _classify_patch(patches[i]) != "primary"]
    nat_des = [d for i, d in pred_des if _classify_patch(patches[i]) == "natural"]
    de_real = sum(real_des) / max(len(real_des), 1)
    de_nat = sum(nat_des) / max(len(nat_des), 1)
    xyz_w_pred = _forward_model_xyz(
        [255, 255, 255], gain_q8, mtx2_q9, gamma_q10, p_basis, u_lists, l_lists,
        stock_gain=stock_gain, g_ref_curve=g_ref_curve,
    )
    wx, wy, wy_n = xyz_to_xyy(xyz_w_pred)
    print(
        f"  {prefix} D65 white: {wy_n:.2f} cd/m^2 xy=({wx:.4f}, {wy:.4f}) CCT={xyz_to_cct(xyz_w_pred):.1f}K | "
        f"Pred ΔE00: All({len(pred_des)})={de_all:.2f}, Realistic({len(real_des)})={de_real:.2f}, "
        f"Nat({len(nat_des)})={de_nat:.2f}"
    )


def _optimize_mtx2(
    patches: dict[int, dict[str, Any]],
    gain_q8: list[int],
    gamma_q10: list[list[int]],
    p_lcd: list[list[float]],
    u_lists: list[list[float]],
    l_lists: list[list[float]],
    y_target_scale: float,
    eotf: str,
    init_mtx: list[int] | None = None,
    profile: str = "portrait",
    stock_gain: list[int] | None = None,
    g_ref_curve: tuple[list[float], list[float]] | None = None,
) -> list[int]:
    """Deterministic coordinate descent for row-sum=512 coding-domain MTX2."""
    wp = [XYZ_D65[c] * y_target_scale for c in range(3)]
    fit_ids = [i for i in sorted(patches) if _classify_patch(patches[i]) not in ("black", "gray")]
    tgt_labs = {
        i: xyz_to_lab([v * y_target_scale for v in rgb_to_xyz_norm(patches[i]["targetRGB"], eotf)], wp)
        for i in fit_ids
    }
    weights = _mtx2_weights(patches, fit_ids, profile)

    def pack_mtx(off: list[int]) -> list[int]:
        m01, m02, m10, m12, m20, m21 = off
        return [
            512 - m01 - m02, m01, m02,
            m10, 512 - m10 - m12, m12,
            m20, m21, 512 - m20 - m21,
        ]

    def valid(m: list[int]) -> bool:
        for r in range(3):
            diag = m[r * 3 + r]
            if not (256 <= diag <= 640):
                return False
            if sum(m[r * 3 : (r + 1) * 3]) != 512:
                return False
        return all(-1024 <= v <= 1023 for v in m)

    def cost(off: list[int]) -> float:
        m = pack_mtx(off)
        if not valid(m):
            return 1e9
        return _eval_mtx2_cost(
            m, patches, fit_ids, weights, tgt_labs, wp, gain_q8, gamma_q10, p_lcd, u_lists, l_lists,
            stock_gain=stock_gain, g_ref_curve=g_ref_curve,
        )

    if init_mtx is not None:
        best = [init_mtx[1], init_mtx[2], init_mtx[3], init_mtx[5], init_mtx[6], init_mtx[7]]
    else:
        best = [0, 0, 0, 0, 0, 0]
    best_c = cost(best)

    # Multi-scale coordinate descent (fast, deterministic, zero external deps)
    for step in (32, 16, 8, 4, 2, 1):
        improved = True
        iters = 0
        while improved and iters < 24:
            improved = False
            iters += 1
            for k in range(6):
                for delta in (-step, step):
                    cand = list(best)
                    nv = cand[k] + delta
                    if nv < -64 or nv > 180:
                        continue
                    cand[k] = nv
                    c = cost(cand)
                    if c < best_c - 1e-7:
                        best = cand
                        best_c = c
                        improved = True

    mtx = pack_mtx(best)
    for r in range(3):
        assert sum(mtx[r * 3 : (r + 1) * 3]) == 512
    return mtx


def _build_hw_flags(ycc: str, extra_bypass: bool = True) -> tuple[int, dict[str, Any]]:
    flags = 0
    hw_opts: dict[str, Any] = {}
    if extra_bypass:
        flags |= DCAL_F_CHROMA4Q_BYPASS | DCAL_F_ENH8_BYPASS | DCAL_F_VPH_CABC_BYPASS
    if ycc == "bt601":
        flags |= DCAL_F_YCC2RGB_CUSTOM
        hw_opts["ycc2rgb"] = list(YCC2RGB_BT601)
    elif ycc == "bt709":
        flags |= DCAL_F_YCC2RGB_BT709
        hw_opts["ycc2rgb"] = list(YCC2RGB_BT709)
    return flags, hw_opts


def solve_open_loop(
    json_path: Path,
    out_path: Path,
    name: str,
    eotf: str = "srgb",
    ycc: str = "bt601",
    no_mtx2: bool = False,
    profile: str = "portrait",
    stock_gain: list[int] | None = None,
) -> bytes:
    _, patches = load_meter_json(json_path)
    net = _net_xyz_map(patches)

    # Panel primary matrix P_lcd columns = measured R, G, B (black-subtracted),
    # then scaled to white-measured basis p_basis so p_basis @ [1,1,1] == net[9] exactly
    # (matching _build_panel_tone_curves's l_lists[c](1.0) == 1.0 normalization).
    p_lcd = [[net[10][r], net[11][r], net[12][r]] for r in range(3)]
    p_inv = mat3_inv(p_lcd)
    g_ref_curve: tuple[list[float], list[float]] | None = None
    if stock_gain is not None:
        u_lists_model, l_lists_model, u_ref, g_ref = _build_unclipped_tone_curves(
            patches, net, p_inv, stock_gain
        )
        g_ref_curve = (u_ref, g_ref)
    else:
        u_lists_model, l_lists_model = _build_panel_tone_curves(patches, net, p_inv)

    w_meas = [max(v, 1e-6) for v in mat3_vec(p_inv, net[9])]
    p_basis = [[p_lcd[r][c] * w_meas[c] for c in range(3)] for r in range(3)]
    p_basis_inv = mat3_inv(p_basis)

    # D65 white balance in panel linear-RGB space
    w_raw = mat3_vec(p_basis_inv, XYZ_D65)
    w_raw = [max(v, 1e-6) for v in w_raw]
    w_max = max(w_raw)
    w_lin = [v / w_max for v in w_raw]

    # Target peak D65 luminance achievable without boosting any channel > 1.0
    d65_max_xyz = mat3_vec(p_basis, w_lin)
    y_target_scale = d65_max_xyz[1] / XYZ_D65[1]

    # Coding-domain gain_q8 for exact D65 white point
    g_hw: list[int] | None = None
    if stock_gain is not None:
        v_white_need = [_interp_tone_inv(u_lists_model[c], l_lists_model[c], w_lin[c]) for c in range(3)]
        gain_q8 = []
        g_hw = []
        for c in range(3):
            gq, ghw = _pick_gain_q8_for_hw(stock_gain[c], v_white_need[c] * 128.0, max_hw=128)
            gain_q8.append(gq)
            g_hw.append(ghw)
    else:
        w_code = [_interp_tone_inv(u_lists_model[c], l_lists_model[c], w_lin[c]) for c in range(3)]
        max_wc = max(w_code)
        gain_q8 = [int(clamp(round(256.0 * (w_code[c] / max_wc)), 160, 256)) for c in range(3)]
    gain_f = [g / 256.0 for g in gain_q8]

    # Per-channel 49-node gamma_q10 using measured monotonic panel tone curves
    gray_ids = sorted(
        (
            i for i in patches
            if i >= 2
            and patches[i]["targetRGB"][0] == patches[i]["targetRGB"][1] == patches[i]["targetRGB"][2]
        ),
        key=lambda i: patches[i]["targetRGB"][0],
    )
    gamma_q10: list[list[int]] = []
    for c in range(3):
        xs = [0.0]
        ys = [1024.0]
        for idx in gray_ids:
            u_t = patches[idx]["targetRGB"][0] / 255.0
            node_x = interp1d(HW_GAMMA_CODE_XS, HW_GAMMA_NODE_YS, u_t * 255.0)
            target_lin = w_lin[c] * target_eotf(u_t, eotf)
            c2_need = _interp_tone_inv(u_lists_model[c], l_lists_model[c], target_lin)
            if stock_gain is not None and g_hw is not None and g_ref_curve is not None:
                denom = max(interp1d(g_ref_curve[0], g_ref_curve[1], u_t) * (g_hw[c] / 128.0), 1e-6)
                need_scale = c2_need / denom
            else:
                need_scale = c2_need / max(u_t * gain_f[c], 1e-6)
            xs.append(node_x)
            ys.append(clamp(1024.0 * need_scale, 700.0, 1400.0))
        if len(ys) > 1:
            ys[0] = ys[1] if patches[gray_ids[0]]["targetRGB"][0] <= 15 else 0.5 * 1024.0 + 0.5 * ys[1]
        curve = [interp1d(xs, ys, float(n)) for n in range(NODE_WHITE + 1)]
        curve = smooth_curve(curve, passes=1)
        row = [int(clamp(round(v), 700, 1400)) for v in curve]
        if g_hw is not None:
            row[NODE_WHITE] = min(row[NODE_WHITE], int(1024 * 128 // max(g_hw[c], 1)))
        row.extend([row[NODE_WHITE]] * (49 - len(row)))
        gamma_q10.append(row)

    # Initial MTX2 seed from power-domain linear contraction matrix, then optimize
    if no_mtx2:
        mtx2_q9 = [512, 0, 0, 0, 512, 0, 0, 0, 512]
    else:
        p_wb = [[p_basis[r][c] * w_lin[c] for c in range(3)] for r in range(3)]
        srgb_scaled = [[SRGB_TO_XYZ[r][c] * y_target_scale for c in range(3)] for r in range(3)]
        m_lin = mat3_mul(mat3_inv(p_wb), srgb_scaled)
        # Convert linear-domain matrix into a conservative coding-domain starting seed
        def seed_off(val: float) -> int:
            return int(clamp(round((max(val, 0.0) ** (1.0 / 2.2) if val > 0 else -((-val) ** (1.0 / 2.2))) * 512.0 * 0.45), -40, 120))
        init_off = [
            seed_off(m_lin[0][1]), seed_off(m_lin[0][2]),
            seed_off(m_lin[1][0]), seed_off(m_lin[1][2]),
            seed_off(m_lin[2][0]), seed_off(m_lin[2][1]),
        ]
        m01, m02, m10, m12, m20, m21 = init_off
        seed_mtx = [512 - m01 - m02, m01, m02, m10, 512 - m10 - m12, m12, m20, m21, 512 - m20 - m21]
        mtx2_q9 = _optimize_mtx2(
            patches, gain_q8, gamma_q10, p_basis, u_lists_model, l_lists_model, y_target_scale, eotf,
            init_mtx=seed_mtx, profile=profile, stock_gain=stock_gain, g_ref_curve=g_ref_curve,
        )

    hw_flags, hw_opts = _build_hw_flags(ycc, extra_bypass=True)
    flags = DCAL_F_ENABLE | DCAL_F_GAIN | DCAL_F_GAMMA_SCALE | hw_flags
    if not no_mtx2:
        flags |= DCAL_F_MTX2
    blob = encode_dcal_bin(gain_q8, mtx2_q9, gamma_q10, name, flags=flags, **hw_opts)
    out_path.write_bytes(blob)

    print(f"Solved DCL3 v3 (open-loop, EOTF={eotf}, YCC={ycc}, profile={profile}) -> {out_path} ({len(blob)} B)")
    if stock_gain is not None and g_hw is not None:
        print(f"  Hardware gain (stock_gain={stock_gain} * gain_q8/256): g_hw={g_hw} (all <= 128, zero highlight clip)")
    _print_pred_breakdown(
        "Predicted", patches, gain_q8, mtx2_q9, gamma_q10, p_basis, u_lists_model, l_lists_model,
        y_target_scale, eotf, stock_gain=stock_gain, g_ref_curve=g_ref_curve,
    )
    print_dcal_info(out_path)
    return blob


def _recover_p_eff(
    patches: dict[int, dict[str, Any]],
    net: dict[int, list[float]],
    prev_mtx: list[int],
) -> tuple[list[list[float]], list[list[float]], list[list[float]], list[list[float]]]:
    """Recover effective un-mixed panel primary matrix P_eff after inverting prev_mtx."""
    p_raw_meas = [[net[10][r], net[11][r], net[12][r]] for r in range(3)]
    p_eff = [list(row) for row in p_raw_meas]
    p_inv = mat3_inv(p_eff)
    w = [max(v, 1e-6) for v in mat3_vec(p_inv, net[9])]
    p_eff = [[p_eff[r][c] * w[c] for c in range(3)] for r in range(3)]
    for _ in range(5):
        p_inv = mat3_inv(p_eff)
        u_lists, l_lists = _build_panel_tone_curves(patches, net, p_inv)
        a_rgb = [[0.0] * 3 for _ in range(3)]
        for k in range(3):
            c1 = [clamp(prev_mtx[r * 3 + k] / 512.0, 0.0, 1.0) for r in range(3)]
            for ch in range(3):
                a_rgb[ch][k] = _interp_tone_fwd(u_lists[ch], l_lists[ch], c1[ch])
        p_eff = mat3_mul(p_raw_meas, mat3_inv(a_rgb))
        p_inv = mat3_inv(p_eff)
        w = [max(v, 1e-6) for v in mat3_vec(p_inv, net[9])]
        p_eff = [[p_eff[r][c] * w[c] for c in range(3)] for r in range(3)]
    p_inv = mat3_inv(p_eff)
    u_lists, l_lists = _build_panel_tone_curves(patches, net, p_inv)
    return p_eff, p_inv, u_lists, l_lists


def solve_refine(
    json_path: Path,
    prev_bin: Path,
    out_path: Path,
    name: str,
    eotf: str = "srgb",
    damping: float = 0.80,
    refine_mtx2: bool = False,
    profile: str = "portrait",
    stock_gain: list[int] | None = None,
) -> bytes:
    prev = decode_dcal_bin(prev_bin)
    if prev["master_enable"] == 0 or (prev["flags"] & DCAL_F_ENABLE) == 0 or (prev["flags"] & DCAL_F_BYPASS) != 0:
        raise ValueError(f"Cannot refine disabled/bypassed DCAL.BIN: {prev_bin}")
    if (prev["flags"] & DCAL_F_GAMMA_DIRECT) != 0 or (prev["flags"] & DCAL_F_GAMMA_SCALE) == 0:
        raise ValueError(f"refine requires GAMMA_SCALE profile (got flags=0x{prev['flags']:04x})")

    _, patches = load_meter_json(json_path)
    net = _net_xyz_map(patches)
    prev_gam = prev["gamma_q10"]
    prev_gain = list(prev["gain_q8"])
    prev_mtx = list(prev["mtx2_q9"]) if (prev["flags"] & DCAL_F_MTX2) else [512, 0, 0, 0, 512, 0, 0, 0, 512]

    # Recover effective un-mixed panel basis after accounting for prev_mtx in coding domain
    p_eff, p_eff_inv, u_lists, l_lists = _recover_p_eff(patches, net, prev_mtx)

    # D65 target direction in recovered post-cal basis
    w_raw = [max(v, 1e-6) for v in mat3_vec(p_eff_inv, XYZ_D65)]
    w_max = max(w_raw)
    w_d65_lin = [v / w_max for v in w_raw]
    y_target_scale = mat3_vec(p_eff, w_d65_lin)[1] / XYZ_D65[1]

    gray_ids = sorted(
        (
            i for i in patches
            if i >= 2
            and patches[i]["targetRGB"][0] == patches[i]["targetRGB"][1] == patches[i]["targetRGB"][2]
        ),
        key=lambda i: patches[i]["targetRGB"][0],
    )

    # Compute total damped coding-domain multipliers per channel & gray anchor
    total_by_ch: list[list[tuple[float, float, float]]] = []
    r_white: list[float] = [1.0, 1.0, 1.0]
    for c in range(3):
        anchors: list[tuple[float, float, float]] = []
        for idx in gray_ids:
            u_t = patches[idx]["targetRGB"][0] / 255.0
            node_x = interp1d(HW_GAMMA_CODE_XS, HW_GAMMA_NODE_YS, u_t * 255.0)
            target_lin = w_d65_lin[c] * target_eotf(u_t, eotf)
            u_need = _interp_tone_inv(u_lists[c], l_lists[c], target_lin)
            total_mult = clamp((u_need / max(u_t, 1e-6)) ** damping, 0.78, 1.28)
            anchors.append((u_t, node_x, total_mult))
            if patches[idx]["targetRGB"][0] == 255:
                r_white[c] = total_mult
        total_by_ch.append(anchors)

    # Split gain_q8 vs gamma_q10 keeping peak white anchored at gain=256 (or g_hw<=128) and gamma[40]~=1024
    g_hw_new: list[int] | None = None
    if stock_gain is not None:
        g_hw_prev = [_hw_gain_out(stock_gain[c], prev_gain[c]) for c in range(3)]
        eff_hw_white = [g_hw_prev[c] * (prev_gam[c][NODE_WHITE] / 1024.0) * r_white[c] for c in range(3)]
        s = 128.0 / max(eff_hw_white)
        gain_q8 = []
        g_hw_new = []
        for c in range(3):
            gq, ghw = _pick_gain_q8_for_hw(stock_gain[c], eff_hw_white[c] * s, max_hw=128)
            gain_q8.append(gq)
            g_hw_new.append(ghw)
        gain_ratio_rel = [(g_hw_new[c] / s) / max(g_hw_prev[c], 1) for c in range(3)]
    else:
        eff_white = [prev_gain[c] * (prev_gam[c][NODE_WHITE] / 1024.0) * r_white[c] for c in range(3)]
        s = 256.0 / max(eff_white)
        gain_q8 = [int(clamp(round(eff_white[c] * s), 160, 256)) for c in range(3)]
        gain_ratio_rel = [(gain_q8[c] / s) / max(prev_gain[c], 1) for c in range(3)]

    min_gray_u8 = patches[gray_ids[0]]["targetRGB"][0] if gray_ids else 255
    new_gam: list[list[int]] = []
    for c in range(3):
        xs = [0.0]
        mults = [1.0]
        for _u_t, node_x, total_mult in total_by_ch[c]:
            gamma_mult = clamp(total_mult / max(gain_ratio_rel[c], 1e-6), 0.75, 1.30)
            xs.append(node_x)
            mults.append(gamma_mult)
        if len(mults) > 1:
            mults[0] = mults[1] if min_gray_u8 <= 15 else 0.5 + 0.5 * mults[1]
        # Smooth only the incremental multiplier curve so prev_gam features stay crisp
        m_curve = [interp1d(xs, mults, float(n)) for n in range(NODE_WHITE + 1)]
        m_curve = smooth_curve(m_curve, passes=1)
        row = [int(clamp(round(prev_gam[c][n] * m_curve[n]), 700, 1400)) for n in range(NODE_WHITE + 1)]
        if g_hw_new is not None:
            row[NODE_WHITE] = min(row[NODE_WHITE], int(1024 * 128 // max(g_hw_new[c], 1)))
        row.extend([row[NODE_WHITE]] * (49 - len(row)))
        new_gam.append(row)

    # Incremental gain/gamma ratios relative to prev profile for forward-model evaluation against p_eff
    gain_ratio_q8 = [int(clamp(round(256.0 * gain_ratio_rel[c]), 128, 384)) for c in range(3)]
    gamma_ratio_q10 = [
        [int(clamp(round(1024.0 * new_gam[c][n] / max(prev_gam[c][n], 1)), 512, 1600)) for n in range(49)]
        for c in range(3)
    ]

    mtx2_q9 = list(prev_mtx)
    mtx_accepted = False
    if refine_mtx2:
        # Optimize TOTAL MTX2 directly from prev_mtx against p_eff (zero double-contraction)
        cand_mtx = _optimize_mtx2(
            patches, gain_ratio_q8, gamma_ratio_q10, p_eff, u_lists, l_lists, y_target_scale, eotf,
            init_mtx=prev_mtx, profile=profile,
        )
        wp = [XYZ_D65[c] * y_target_scale for c in range(3)]
        fit_ids = [i for i in sorted(patches) if _classify_patch(patches[i]) not in ("black", "gray")]
        tgt_labs = {
            i: xyz_to_lab([v * y_target_scale for v in rgb_to_xyz_norm(patches[i]["targetRGB"], eotf)], wp)
            for i in fit_ids
        }
        weights = _mtx2_weights(patches, fit_ids, profile)
        cost_prev = _eval_mtx2_cost(
            prev_mtx, patches, fit_ids, weights, tgt_labs, wp, gain_ratio_q8, gamma_ratio_q10, p_eff, u_lists, l_lists
        )
        cost_cand = _eval_mtx2_cost(
            cand_mtx, patches, fit_ids, weights, tgt_labs, wp, gain_ratio_q8, gamma_ratio_q10, p_eff, u_lists, l_lists
        )
        if cost_cand < cost_prev - 1e-6:
            mtx2_q9 = cand_mtx
            mtx_accepted = True

    hw_opts = {
        "chroma4q": prev["chroma4q"],
        "enh_en": prev["enh_en"],
        "enh8": prev["enh8"],
        "dsi_wrcabc": prev["dsi_wrcabc"],
        "vph_cabc_en": prev["vph_cabc_en"],
        "vph_cabc_mode": prev["vph_cabc_mode"],
        "vph_cabc_p4": prev["vph_cabc_p4"],
        "vph_cabc_sub_en": prev["vph_cabc_sub_en"],
        "vph_cabc_sub_p4": prev["vph_cabc_sub_p4"],
        "vph_cabc_sub_thr": prev["vph_cabc_sub_thr"],
        "ycc2rgb": prev["ycc2rgb"],
    }
    blob = encode_dcal_bin(gain_q8, mtx2_q9, new_gam, name, flags=prev["flags"], **hw_opts)
    out_path.write_bytes(blob)
    print(
        f"Refined DCL3 v3 (prev={prev_bin.name}, damping={damping}, profile={profile}, "
        f"mtx2={refine_mtx2}{'/accepted' if refine_mtx2 and mtx_accepted else ('/kept' if refine_mtx2 else '')}) "
        f"-> {out_path} ({len(blob)} B)"
    )
    if stock_gain is not None and g_hw_new is not None:
        print(f"  Hardware gain (stock_gain={stock_gain} * gain_q8/256): g_hw={g_hw_new} (all <= 128, zero highlight clip)")
    _print_pred_breakdown(
        "Predicted", patches, gain_ratio_q8, mtx2_q9, gamma_ratio_q10, p_eff, u_lists, l_lists, y_target_scale, eotf
    )
    print_dcal_info(out_path)
    return blob


# ---------------------------------------------------------------------------
# CLI Commands
# ---------------------------------------------------------------------------
def _cmd_probe(args: argparse.Namespace) -> int:
    ccss = Path(args.ccss) if args.ccss else None
    res = run_spotread_once(Path(args.spotread), mode=args.mode, ccss=ccss, display_type=args.display_type)
    print(
        f"XYZ=[{res['XYZ'][0]:.4f}, {res['XYZ'][1]:.4f}, {res['XYZ'][2]:.4f}]  "
        f"xyY=({res['xyY'][0]:.4f}, {res['xyY'][1]:.4f}, {res['Y_nits']:.2f} cd/m^2)  "
        f"CCT={res['CCT']:.0f}K"
    )
    return 0


def _cmd_make_bypass(args: argparse.Namespace) -> int:
    flags, hw_opts = _build_hw_flags(args.ycc, extra_bypass=True)
    blob = encode_dcal_bin(
        [256, 256, 256],
        [512, 0, 0, 0, 512, 0, 0, 0, 512],
        [[1024] * 49 for _ in range(3)],
        args.name,
        flags=DCAL_F_ENABLE | flags,
        **hw_opts,
    )
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(blob)
    print(f"Wrote bypass DCAL.BIN ({args.ycc}) -> {out} ({len(blob)} B)")
    print_dcal_info(out)
    return 0


def _cmd_gen_patches(args: argparse.Namespace) -> int:
    patch_list = get_patch_set(args.set)
    out_dir = Path(args.out)
    if out_dir.exists() and not getattr(args, "force", False):
        existing = {p.name.lower(): p.name for p in out_dir.iterdir() if p.is_file()}
        conflicts = [existing[p["file"].lower()] for p in patch_list if p["file"].lower() in existing]
        if conflicts:
            preview = ", ".join(conflicts[:5])
            more = f" (+{len(conflicts) - 5} more)" if len(conflicts) > 5 else ""
            print(
                f"ERROR: Refusing to overwrite {len(conflicts)} existing file(s) in {out_dir}: "
                f"{preview}{more}.\n"
                f"Use a dedicated folder (e.g. DCIM/199DCAL) or pass --force to overwrite.",
                file=sys.stderr,
            )
            return 2
    out_dir.mkdir(parents=True, exist_ok=True)
    dt_str = _dt.datetime.now().strftime("%Y:%m:%d %H:%M:%S")
    for p in patch_list:
        jpg = generate_patch_jpeg(p["rgb"], mode=args.mode, width=args.width, height=args.height, dt_str=dt_str)
        dst = out_dir / p["file"]
        dst.write_bytes(jpg)
    print(f"Generated {len(patch_list)} Baseline 4:2:2 EXIF JPEGs (set={args.set}, {args.mode}, {args.width}x{args.height}) -> {out_dir}")
    return 0


def _cmd_measure(args: argparse.Namespace) -> int:
    patch_list = get_patch_set(args.set)
    total = len(patch_list)
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    spotread = Path(args.spotread)
    ccss = Path(args.ccss) if args.ccss else None

    if args.resume and out_path.is_file():
        doc = json.loads(out_path.read_text(encoding="utf-8"))
        done = {int(p["index"]): p for p in doc.get("patches", [])}
        print(f"Resuming {out_path} ({len(done)}/{total} patches already measured).")
    else:
        doc = {
            "schema": "DCAL_METER_V1",
            "patch_set": args.set,
            "instrument": "i1Display3 (ArgyllCMS spotread)",
            "ccss": str(ccss) if ccss else None,
            "display_type": args.display_type,
            "avg": args.avg,
            "avg_mode": args.avg_mode,
            "note": args.note,
            "created_at": _dt.datetime.now().astimezone().isoformat(),
            "patches": [],
        }
        done = {}

    def save() -> None:
        doc["patches"] = [done[k] for k in sorted(done)]
        out_path.write_text(json.dumps(doc, indent=2, ensure_ascii=False), encoding="utf-8")

    print(f"=== Sony α1 屏幕校色仪测量向导（{total} 色块, set={args.set}, avg={args.avg}, mode={args.avg_mode}）===")
    print("准备：1) 相机回放 DSC09001.JPG 并按 DISP 隐藏全部图标  2) 锁定屏幕亮度、关闭晴朗天气")
    print("      3) 旋开 i1Display3 漫射罩，暗室轻贴屏幕中央（勿压出 IPS 水波纹）")
    print("操作：[回车] 测量当前色块 | r 重测上一张 | s 跳过 | q 保存退出\n")

    i = 0
    with SpotreadSession(
        spotread, mode="e", ccss=ccss, display_type=args.display_type, verbose=True
    ) as meter:
        while i < total:
            p = patch_list[i]
            idx = p["index"]
            tag = f"#{idx:02d}/{total} {p['file']} {p['label']} sRGB{tuple(p['rgb'])}"
            if idx in done and not args.remeasure_all:
                print(f"[已有] {tag} -> Y={done[idx]['Y_nits']:.2f} cd/m^2")
                i += 1
                continue
            cmd = input(f"请切换至 {tag}，按回车测量 > ").strip().lower()
            if cmd == "q":
                save()
                print(f"已保存进度 ({len(done)}/{total}) -> {out_path}")
                return 0
            if cmd == "s":
                i += 1
                continue
            if cmd == "r":
                if i > 0:
                    prev_idx = patch_list[i - 1]["index"]
                    done.pop(prev_idx, None)
                    i -= 1
                continue
            try:
                samples = []
                for k in range(args.avg):
                    res = meter.read()
                    samples.append(res)
                    if args.avg > 1:
                        print(f"  sample {k + 1}/{args.avg}: XYZ={[round(v, 3) for v in res['XYZ']]} Y={res['Y_nits']:.2f}")
                    if args.avg_mode == "smart" and args.avg >= 2:
                        if k == 0 and res["Y_nits"] < 1.0:
                            break
                        if k == 1 and args.avg >= 3:
                            ys2 = [samples[0]["Y_nits"], samples[1]["Y_nits"]]
                            my2 = sum(ys2) / 2.0
                            sy2 = (max(ys2) - min(ys2)) / max(my2, 1e-6) * 100.0
                            uv0 = xyz_to_uv(samples[0]["XYZ"])
                            uv1 = xyz_to_uv(samples[1]["XYZ"])
                            suv2 = math.hypot(uv0[0] - uv1[0], uv0[1] - uv1[1])
                            if sy2 <= 1.0 and suv2 <= 0.0010:
                                break

                used_samples = samples
                spread_y_pct: float | None = None
                spread_duv: float | None = None
                if len(samples) >= 2:
                    ys = [s["Y_nits"] for s in samples]
                    mean_y = sum(ys) / len(ys)
                    spread_y_pct = (max(ys) - min(ys)) / max(mean_y, 1e-6) * 100.0
                    uvs = [xyz_to_uv(s["XYZ"]) for s in samples]
                    spread_duv = max(
                        math.hypot(uvs[a][0] - uvs[b][0], uvs[a][1] - uvs[b][1])
                        for a in range(len(uvs))
                        for b in range(a + 1, len(uvs))
                    )
                    if len(samples) >= 3 and mean_y > 5.0 and (spread_y_pct > 2.5 or spread_duv > 0.0025):
                        best_pair = (0, 1)
                        best_dist = float("inf")
                        for a in range(len(samples)):
                            for b in range(a + 1, len(samples)):
                                dist = sum(
                                    ((samples[a]["XYZ"][c] - samples[b]["XYZ"][c]) / max(mean_y, 1e-6)) ** 2
                                    for c in range(3)
                                )
                                if dist < best_dist:
                                    best_dist = dist
                                    best_pair = (a, b)
                        used_samples = [samples[best_pair[0]], samples[best_pair[1]]]
                        dropped = [k + 1 for k in range(len(samples)) if k not in best_pair]
                        print(
                            f"  [WARN] 离散度偏大 (spread_Y={spread_y_pct:.2f}%, spread_duv={spread_duv:.4f})，"
                            f"已剔除异常采样 #{dropped} 取最接近的一对均值；如不确定可按 r 重测。"
                        )

                avg_xyz = [sum(s["XYZ"][c] for s in used_samples) / len(used_samples) for c in range(3)]
                x, y, Y = xyz_to_xyy(avg_xyz)
                entry: dict[str, Any] = {
                    "index": idx,
                    "file": p["file"],
                    "name": p["name"],
                    "label": p["label"],
                    "category": p["category"],
                    "targetRGB": p["rgb"],
                    "XYZ": [round(v, 6) for v in avg_xyz],
                    "xyY": [round(x, 6), round(y, 6), round(Y, 6)],
                    "Y_nits": round(Y, 4),
                    "CCT": round(xyz_to_cct(avg_xyz), 1),
                    "samples": len(samples),
                    "used_samples": len(used_samples),
                    "measured_at": _dt.datetime.now().astimezone().isoformat(),
                }
                if spread_y_pct is not None and spread_duv is not None:
                    entry["spread_Y_pct"] = round(spread_y_pct, 3)
                    entry["spread_duv"] = round(spread_duv, 5)
                done[idx] = entry
                save()
                print(f"  OK: XYZ=[{avg_xyz[0]:.3f}, {avg_xyz[1]:.3f}, {avg_xyz[2]:.3f}]  Y={Y:.2f} cd/m^2  CCT={xyz_to_cct(avg_xyz):.0f}K\n")
                i += 1
            except Exception as exc:
                print(f"  [ERROR] {exc}\n")

    save()
    print(f"测量完成 ({len(done)}/{total}) -> {out_path}")
    if all(req in done for req in (1, 9, 10, 11, 12)):
        verify_meter_json(out_path)
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Sony ILCE-1 4.00 DCL3 v3 colorimeter calibration CLI")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_probe = sub.add_parser("probe", help="Take one reading from spotread")
    p_probe.add_argument("--spotread", default=str(DEFAULT_SPOTREAD))
    p_probe.add_argument("--mode", default="e", choices=("e", "a"))
    p_probe.add_argument("--display-type", default="n", choices=("n", "r"))
    p_probe.add_argument("--ccss", default=None)

    p_byp = sub.add_parser("make-bypass", help="Generate 864 B DCL3 v3 bypass DCAL.BIN")
    p_byp.add_argument("--ycc", default="bt601", choices=("bt601", "bt709", "stock"))
    p_byp.add_argument("--name", default="A1_BYP_601")
    p_byp.add_argument("-o", "--out", required=True)

    p_gen = sub.add_parser("gen-patches", help="Generate Baseline 4:2:2 EXIF JPEG patch set")
    p_gen.add_argument("--set", default="std18", choices=("std18", "fine36"))
    p_gen.add_argument("--mode", default="fullscreen", choices=("fullscreen", "window20"))
    p_gen.add_argument("--width", type=int, default=1440)
    p_gen.add_argument("--height", type=int, default=960)
    p_gen.add_argument("--force", action="store_true", help="Overwrite existing patch JPEG files in --out")
    p_gen.add_argument("-o", "--out", required=True)

    p_meas = sub.add_parser("measure", help="Interactive spotread measurement wizard")
    p_meas.add_argument("--set", default="std18", choices=("std18", "fine36"))
    p_meas.add_argument("--spotread", default=str(DEFAULT_SPOTREAD))
    p_meas.add_argument("--display-type", default="n", choices=("n", "r"))
    p_meas.add_argument("--ccss", default=None)
    p_meas.add_argument("--avg", type=int, default=1)
    p_meas.add_argument(
        "--avg-mode",
        default="smart",
        choices=("smart", "fixed"),
        help="smart: stop dark (<1 nit) after 1 read & bright after 2 reads if consistent; fixed: always take --avg reads",
    )
    p_meas.add_argument("--resume", action="store_true")
    p_meas.add_argument("--remeasure-all", action="store_true")
    p_meas.add_argument("--note", default="")
    p_meas.add_argument("-o", "--out", required=True)

    p_solve = sub.add_parser("solve", help="Solve open-loop DCL3 v3 DCAL.BIN from XYZ JSON")
    p_solve.add_argument("input", type=Path)
    p_solve.add_argument("--eotf", default="srgb", choices=("srgb", "2.2"))
    p_solve.add_argument("--ycc", default="bt601", choices=("bt601", "bt709", "stock"))
    p_solve.add_argument("--profile", default="portrait", choices=("portrait", "balanced"))
    p_solve.add_argument("--name", default="A1_METER_R1")
    p_solve.add_argument("--no-mtx2", action="store_true")
    p_solve.add_argument(
        "--stock-gain",
        default=None,
        help="Comma-separated factory VPH RGB gain R,G,B from fetch-log (e.g. 125,128,136) to unclip >128 channels",
    )
    p_solve.add_argument("-o", "--out", type=Path, required=True)

    p_ref = sub.add_parser("refine", help="Refine previous DCL3 v3 DCAL.BIN from post-cal JSON")
    p_ref.add_argument("input", type=Path)
    p_ref.add_argument("--prev", type=Path, required=True)
    p_ref.add_argument("--eotf", default="srgb", choices=("srgb", "2.2"))
    p_ref.add_argument("--damping", type=float, default=0.80)
    p_ref.add_argument("--profile", default="portrait", choices=("portrait", "balanced"))
    p_ref.add_argument("--refine-mtx2", action="store_true")
    p_ref.add_argument("--name", default="A1_METER_R2")
    p_ref.add_argument(
        "--stock-gain",
        default=None,
        help="Comma-separated factory VPH RGB gain R,G,B from fetch-log (e.g. 125,128,136) to unclip >128 channels",
    )
    p_ref.add_argument("-o", "--out", type=Path, required=True)

    p_ver = sub.add_parser("verify", help="Print colorimetry and ΔE00 summary for XYZ JSON")
    p_ver.add_argument("input", type=Path)
    p_ver.add_argument("--eotf", default="srgb", choices=("srgb", "2.2"))

    p_ins = sub.add_parser("inspect", help="Decode and verify 864 B DCL3 v3 DCAL.BIN")
    p_ins.add_argument("input", type=Path)

    args = ap.parse_args(argv)
    if args.cmd == "probe":
        return _cmd_probe(args)
    if args.cmd == "make-bypass":
        return _cmd_make_bypass(args)
    if args.cmd == "gen-patches":
        return _cmd_gen_patches(args)
    if args.cmd == "measure":
        return _cmd_measure(args)
    if args.cmd == "solve":
        solve_open_loop(
            args.input, args.out, args.name, eotf=args.eotf, ycc=args.ycc,
            no_mtx2=args.no_mtx2, profile=args.profile,
            stock_gain=_parse_stock_gain(args.stock_gain),
        )
        return 0
    if args.cmd == "refine":
        solve_refine(
            args.input, args.prev, args.out, args.name,
            eotf=args.eotf, damping=args.damping, refine_mtx2=args.refine_mtx2,
            profile=args.profile, stock_gain=_parse_stock_gain(args.stock_gain),
        )
        return 0
    if args.cmd == "verify":
        verify_meter_json(args.input, eotf=args.eotf)
        return 0
    if args.cmd == "inspect":
        print_dcal_info(args.input)
        return 0
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
