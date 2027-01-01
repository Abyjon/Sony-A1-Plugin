#!/usr/bin/env python3
"""Generate 864-byte DCL3 v3 test DCAL.BIN files for Sony ILCE-1 (Gen-1) 4.00."""
from __future__ import annotations

import struct
import zlib
from pathlib import Path

DCAL_FILE_MAGIC = 0x334C4344
DCAL_FILE_VERSION = 3
DCAL_FILE_SIZE = 864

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


def encode_profile(
    flags: int,
    name: str,
    gain_q8: tuple[int, int, int] = (256, 256, 256),
) -> bytes:
    buf = bytearray(416)
    struct.pack_into("<I", buf, 0, flags)
    struct.pack_into("<3H", buf, 4, *gain_q8)
    mtx = (512, 0, 0, 0, 512, 0, 0, 0, 512)
    struct.pack_into("<9h", buf, 10, *mtx)
    for c in range(3):
        for i in range(49):
            struct.pack_into("<H", buf, 28 + (c * 49 + i) * 2, 1024)
    nb = name.encode("ascii")[:15]
    buf[324 : 324 + len(nb)] = nb
    for i in range(32):
        buf[340 + i] = 0x40 if (i & 15) < 8 else 0x00
    buf[384:388] = bytes((0x00, 0x00, 0x10, 0x20))
    buf[388] = 1
    buf[389:393] = bytes((5, 5, 1, 3))
    bt709 = (256, 256, 256, 0, -48, 475, 403, -120, 0)
    struct.pack_into("<9h", buf, 396, *bt709)
    return bytes(buf)


def build_dcal_file(master_enable: int, lcd_flags: int, name: str, gain_q8=(256, 256, 256)) -> bytes:
    body = bytearray(DCAL_FILE_SIZE)
    struct.pack_into("<III", body, 0, DCAL_FILE_MAGIC, DCAL_FILE_VERSION, DCAL_FILE_SIZE)
    struct.pack_into("<I", body, 16, 1 if master_enable else 0)
    body[32:448] = encode_profile(lcd_flags, name, gain_q8)
    body[448:864] = encode_profile(0, "EVF_STOCK")
    crc = zlib.crc32(body[16:]) & 0xFFFFFFFF
    struct.pack_into("<I", body, 12, crc)
    assert len(body) == DCAL_FILE_SIZE
    return bytes(body)


def main() -> int:
    out_dir = Path(__file__).resolve().parent.parent / "dcal-samples"
    out_dir.mkdir(parents=True, exist_ok=True)

    tint = build_dcal_file(
        master_enable=1,
        lcd_flags=DCAL_F_ENABLE | DCAL_F_GAIN,
        name="A1_TINT_SMOKE",
        gain_q8=(256, 224, 176),
    )
    bypass = build_dcal_file(
        master_enable=1,
        lcd_flags=(
            DCAL_F_ENABLE
            | DCAL_F_CHROMA4Q_BYPASS
            | DCAL_F_ENH8_BYPASS
            | DCAL_F_VPH_CABC_BYPASS
            | DCAL_F_YCC2RGB_BT709
        ),
        name="A1_BYP_CABC_OFF",
    )

    p1 = out_dir / "DCAL_TINT_SMOKE.BIN"
    p2 = out_dir / "DCAL_BYPASS_CABC_OFF.BIN"
    p1.write_bytes(tint)
    p2.write_bytes(bypass)
    print(f"Wrote {p1} ({len(tint)} B)")
    print(f"Wrote {p2} ({len(bypass)} B)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
