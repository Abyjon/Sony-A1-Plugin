#!/usr/bin/env python3
"""Synthetic end-to-end test for dcal_meter.py (DCL3 v3 solver + refine + codec)."""
from __future__ import annotations

import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dcal_meter as dm


# Simulated distorted Sony LCD:
# - Cool ~7800K white point (R weaker, B stronger)
# - Wide-gamut primaries (wider green/red than sRGB)
# - Gamma ~2.35 with slight RGB channel skew (2.30, 2.35, 2.45)
SIM_PRIMARIES = [
    [0.440, 0.310, 0.165],  # X from R,G,B
    [0.210, 0.690, 0.068],  # Y from R,G,B
    [0.015, 0.105, 1.090],  # Z from R,G,B
]
SIM_GAIN = [225.0, 290.0, 340.0]  # Peak cd/m^2 contribution weights
SIM_GAMMA = [2.30, 2.35, 2.45]
SIM_BLACK = [0.22, 0.23, 0.28]


def sim_panel_xyz(rgb_u8: list[int], dcal: dict | None = None) -> list[float]:
    c = [v / 255.0 for v in rgb_u8]
    if dcal is not None:
        if dcal["flags"] & dm.DCAL_F_MTX2:
            m = dcal["mtx2_q9"]
            c = [
                dm.clamp((m[r * 3] * c[0] + m[r * 3 + 1] * c[1] + m[r * 3 + 2] * c[2]) / 512.0, 0.0, 1.0)
                for r in range(3)
            ]
        nodes = [float(i) for i in range(49)]
        out = []
        for ch in range(3):
            v = c[ch]
            if dcal["flags"] & dm.DCAL_F_GAMMA_SCALE:
                nx = dm.interp1d(dm.HW_GAMMA_CODE_XS, dm.HW_GAMMA_NODE_YS, v * 255.0)
                gs = dm.interp1d(nodes, [g / 1024.0 for g in dcal["gamma_q10"][ch]], nx)
                v *= gs
            if dcal["flags"] & dm.DCAL_F_GAIN:
                v *= dcal["gain_q8"][ch] / 256.0
            out.append(dm.clamp(v, 0.0, 1.0))
        c = out
    lin = [(c[ch] ** SIM_GAMMA[ch]) * SIM_GAIN[ch] for ch in range(3)]
    xyz = dm.mat3_vec(SIM_PRIMARIES, lin)
    return [xyz[ch] + SIM_BLACK[ch] for ch in range(3)]


def make_json(
    path: Path,
    dcal: dict | None,
    patch_list: list[dict] | None = None,
    sim_fn=None,
) -> None:
    if patch_list is None:
        patch_list = dm.PATCHES
    if sim_fn is None:
        sim_fn = sim_panel_xyz
    doc = {
        "schema": "DCAL_METER_V1",
        "instrument": "SYNTHETIC_TEST",
        "patches": [
            {
                "index": p["index"],
                "file": p["file"],
                "name": p["name"],
                "category": p.get("category"),
                "targetRGB": p["rgb"],
                "XYZ": sim_fn(p["rgb"], dcal),
            }
            for p in patch_list
        ],
    }
    path.write_text(json.dumps(doc, indent=2), encoding="utf-8")


def sim_ilce1_like_xyz(rgb_u8: list[int], dcal: dict | None = None) -> list[float]:
    """ILCE-1-like wide-gamut panel (~98% P3) with sRGB toe and 90%->100% warm-to-cool shift."""
    prim = [
        [127.5, 65.8, 42.7],
        [61.3, 167.8, 17.7],
        [0.0, 12.3, 223.3],
    ]
    blk = [0.16, 0.16, 0.27]
    c = [v / 255.0 for v in rgb_u8]
    if dcal is not None:
        if dcal["flags"] & dm.DCAL_F_MTX2:
            m = dcal["mtx2_q9"]
            c = [
                dm.clamp((m[r * 3] * c[0] + m[r * 3 + 1] * c[1] + m[r * 3 + 2] * c[2]) / 512.0, 0.0, 1.0)
                for r in range(3)
            ]
        nodes = [float(i) for i in range(49)]
        out = []
        for ch in range(3):
            v = c[ch]
            if dcal["flags"] & dm.DCAL_F_GAMMA_SCALE:
                nx = dm.interp1d(dm.HW_GAMMA_CODE_XS, dm.HW_GAMMA_NODE_YS, v * 255.0)
                gs = dm.interp1d(nodes, [g / 1024.0 for g in dcal["gamma_q10"][ch]], nx)
                v *= gs
            if dcal["flags"] & dm.DCAL_F_GAIN:
                v *= dcal["gain_q8"][ch] / 256.0
            out.append(dm.clamp(v, 0.0, 1.0))
        c = out
    skew = [0.97, 1.01, 1.05]
    lin = []
    for ch in range(3):
        u = c[ch]
        base = dm.srgb_eotf(u) ** skew[ch]
        if ch == 0:
            base *= 0.94 + 0.06 * (u ** 8)
        elif ch == 2:
            base *= 0.88 + 0.12 * (u ** 10)
        lin.append(dm.clamp(base, 0.0, 1.0))
    xyz = dm.mat3_vec(prim, lin)
    return [xyz[ch] + blk[ch] for ch in range(3)]


def sim_ilce1_stock_gain_xyz(rgb_u8: list[int], dcal: dict | None = None) -> list[float]:
    """Sony ILCE-1 real factory hardware sim: stock_gain=[125,128,136] Post-Gamma clip + live stock_gam_key."""
    stock_gain = [125, 128, 136]
    key_nodes = [0.0, 8.0, 15.0, 23.0, 27.0, 36.0, 40.0]
    stock_gam = [
        [0, 141, 234, 462, 576, 844, 1024],
        [0, 145, 238, 472, 589, 860, 1024],
        [0, 141, 241, 472, 586, 864, 1024],
    ]
    prim = [
        [122.55, 67.42, 45.44],
        [58.84, 170.30, 18.70],
        [0.0, 12.23, 238.09],
    ]
    blk = [0.163, 0.166, 0.276]
    c = [v / 255.0 for v in rgb_u8]
    if dcal is not None and (dcal["flags"] & dm.DCAL_F_MTX2):
        m = dcal["mtx2_q9"]
        c = [
            dm.clamp((m[r * 3] * c[0] + m[r * 3 + 1] * c[1] + m[r * 3 + 2] * c[2]) / 512.0, 0.0, 1.0)
            for r in range(3)
        ]
    nodes = [float(i) for i in range(49)]
    lin = []
    for ch in range(3):
        g_hw = stock_gain[ch]
        if dcal is not None and (dcal["flags"] & dm.DCAL_F_GAIN):
            g_hw = dm._hw_gain_out(stock_gain[ch], dcal["gain_q8"][ch])
        nx = dm.interp1d(dm.HW_GAMMA_CODE_XS, dm.HW_GAMMA_NODE_YS, c[ch] * 255.0)
        gs = dm.interp1d(key_nodes, stock_gam[ch], nx) / 1024.0
        if dcal is not None and (dcal["flags"] & dm.DCAL_F_GAMMA_SCALE):
            gs *= dm.interp1d(nodes, [g / 1024.0 for g in dcal["gamma_q10"][ch]], nx)
        v = dm.clamp(gs * (g_hw / 128.0), 0.0, 1.0)
        lin.append(v ** [2.20, 2.22, 2.24][ch])
    xyz = dm.mat3_vec(prim, lin)
    return [xyz[ch] + blk[ch] for ch in range(3)]


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        j0 = d / "uncal.json"
        b1 = d / "DCAL_R1.BIN"
        j1 = d / "after_r1.json"
        b2 = d / "DCAL_R2.BIN"
        j2 = d / "after_r2.json"

        make_json(j0, None)
        print("=== UNCALIBRATED (EOTF=2.2, SIM_GAMMA=[2.30, 2.35, 2.45]) ===")
        v0 = dm.verify_meter_json(j0, eotf="2.2")

        print("\n=== SOLVE R1 ===")
        blob1 = dm.solve_open_loop(j0, b1, "SYN_R1", eotf="2.2", ycc="bt601", profile="balanced")
        assert len(blob1) == 864
        d1 = dm.decode_dcal_bin(b1)
        for r in range(3):
            assert sum(d1["mtx2_q9"][r * 3 : (r + 1) * 3]) == 512, "mtx2 row sum != 512"

        make_json(j1, d1)
        print("\n=== AFTER R1 ===")
        v1 = dm.verify_meter_json(j1, eotf="2.2")

        print("\n=== REFINE R2 ===")
        blob2 = dm.solve_refine(
            j1, b1, b2, "SYN_R2", eotf="2.2", damping=0.80, refine_mtx2=False, profile="balanced"
        )
        assert len(blob2) == 864
        d2 = dm.decode_dcal_bin(b2)
        for r in range(3):
            assert sum(d2["mtx2_q9"][r * 3 : (r + 1) * 3]) == 512, "mtx2 row sum != 512"

        make_json(j2, d2)
        print("\n=== AFTER R2 ===")
        v2 = dm.verify_meter_json(j2, eotf="2.2")

        r0_de = v0["summary"]["11 Realistic (no RGBCMY)"]
        r1_de = v1["summary"]["11 Realistic (no RGBCMY)"]
        r2_de = v2["summary"]["11 Realistic (no RGBCMY)"]
        r2_grays = v2["summary"]["Grays"]
        print(f"\nEOTF=2.2 Realistic-11 mean Full ΔE00: uncal={r0_de:.2f} -> R1={r1_de:.2f} -> R2={r2_de:.2f} (Grays={r2_grays:.2f})")
        assert r1_de < r0_de * 0.25, f"R1 did not converge well enough: {r1_de:.2f}"
        assert r2_de < 0.50, f"R2 mean Realistic-11 ΔE00 >= 0.50: {r2_de:.2f}"
        assert r2_grays < 0.30, f"R2 mean Grays ΔE00 >= 0.30: {r2_grays:.2f}"

        # Also test sRGB EOTF on a ~2.22 LCD (within 700..1400 Q10 gamma_scale range)
        global SIM_GAMMA
        saved_gamma = SIM_GAMMA
        try:
            SIM_GAMMA = [2.18, 2.22, 2.25]
            js0 = d / "srgb_u.json"
            bs1 = d / "DCAL_SRGB_R1.BIN"
            js1 = d / "srgb_r1.json"
            bs2 = d / "DCAL_SRGB_R2.BIN"
            js2 = d / "srgb_r2.json"
            make_json(js0, None)
            dm.solve_open_loop(js0, bs1, "SYN_SRGB_R1", eotf="srgb", ycc="bt601", profile="portrait")
            make_json(js1, dm.decode_dcal_bin(bs1))
            dm.solve_refine(
                js1, bs1, bs2, "SYN_SRGB_R2", eotf="srgb", damping=0.80, refine_mtx2=False, profile="portrait"
            )
            make_json(js2, dm.decode_dcal_bin(bs2))
            vs2 = dm.verify_meter_json(js2, eotf="srgb")
            sr2_de = vs2["summary"]["11 Realistic (no RGBCMY)"]
            sr2_grays = vs2["summary"]["Grays"]
            print(f"EOTF=srgb (γ≈2.22) Realistic-11 mean Full ΔE00 R2={sr2_de:.2f} (Grays={sr2_grays:.2f})")
            assert sr2_de < 0.50, f"sRGB R2 mean Realistic-11 ΔE00 >= 0.50: {sr2_de:.2f}"
            assert sr2_grays < 0.30, f"sRGB R2 mean Grays ΔE00 >= 0.30: {sr2_grays:.2f}"
        finally:
            SIM_GAMMA = saved_gamma

        # Third suite: fine36 + profile="portrait" + refine_mtx2=True on realistic ILCE-1-like panel
        # with unclipped R1 perturbation -> R2 -> R3 fixed-point / anti-double-contraction guard.
        print("\n=== FINE36 PORTRAIT + REFINE_MTX2 (ILCE-1 realistic sRGB toe, R1p -> R2 -> R3) ===")
        jf0 = d / "fine36_u.json"
        bf1 = d / "DCAL_F36_R1.BIN"
        jf1 = d / "fine36_r1.json"
        bf2 = d / "DCAL_F36_R2.BIN"
        jf2 = d / "fine36_r2.json"
        bf3 = d / "DCAL_F36_R3.BIN"
        jf3 = d / "fine36_r3.json"
        make_json(jf0, None, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_like_xyz)
        dm.solve_open_loop(jf0, bf1, "SYN_F36_R1", eotf="srgb", ycc="bt601", profile="portrait")
        df1 = dm.decode_dcal_bin(bf1)

        pg = [
            int(dm.clamp(df1["gain_q8"][0] - 5, 160, 256)),
            int(dm.clamp(df1["gain_q8"][1] + 3, 160, 256)),
            int(df1["gain_q8"][2]),
        ]
        pgam = [
            [
                int(
                    dm.clamp(
                        df1["gamma_q10"][c][n]
                        + (int((-18 if c == 0 else (14 if c == 2 else 0)) * (1.0 - n / 40.0)) if n < 40 else 0),
                        700,
                        1400,
                    )
                )
                for n in range(49)
            ]
            for c in range(3)
        ]
        pmtx = [470, 30, 12, 24, 500, -12, 28, 13, 471]
        bf1_p = d / "DCAL_F36_P1.BIN"
        bf1_p.write_bytes(dm.encode_dcal_bin(pg, pmtx, pgam, "SYN_F36_P1", flags=df1["flags"]))
        make_json(jf1, dm.decode_dcal_bin(bf1_p), patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_like_xyz)
        vf1 = dm.verify_meter_json(jf1, eotf="srgb")

        dm.solve_refine(
            jf1, bf1_p, bf2, "SYN_F36_R2", eotf="srgb", damping=0.90, refine_mtx2=True, profile="portrait"
        )
        df2 = dm.decode_dcal_bin(bf2)
        assert max(df2["gain_q8"]) == 256, f"Expected max(gain_q8)==256, got {df2['gain_q8']}"
        for c in range(3):
            assert 1018 <= df2["gamma_q10"][c][40] <= 1030, f"Highlight gamma[40] out of range ch={c}: {df2['gamma_q10'][c][40]}"
        for r in range(3):
            assert sum(df2["mtx2_q9"][r * 3 : (r + 1) * 3]) == 512, "fine36 R2 mtx2 row sum != 512"
        assert df2["mtx2_q9"] != pmtx, "Expected refine_mtx2 to actually refine mtx2 from perturbed R1"

        make_json(jf2, df2, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_like_xyz)
        vf2 = dm.verify_meter_json(jf2, eotf="srgb")
        f2_cct = vf2["wp_cct"]
        f2_duv = vf2["wp_duv"]
        f2_grays = vf2["summary"]["Grays"]
        f2_nat = vf2["summary"]["Portrait & Natural"]
        f2_real = vf2["summary"]["Realistic (no 100% RGBCMY)"]
        print(
            f"FINE36 Portrait R1p->R2: CCT={vf1['wp_cct']:.1f}K->{f2_cct:.1f}K | "
            f"D65 Δu'v'={vf1['wp_duv']:.4f}->{f2_duv:.4f} | "
            f"Grays={vf1['summary']['Grays']:.2f}->{f2_grays:.2f} | "
            f"Nat={vf1['summary']['Portrait & Natural']:.2f}->{f2_nat:.2f} | "
            f"Real={vf1['summary']['Realistic (no 100% RGBCMY)']:.2f}->{f2_real:.2f}"
        )
        assert abs(f2_cct - 6504.0) <= 35.0, f"FINE36 R2 CCT out of range: {f2_cct:.1f}K"
        assert f2_duv < 0.0006, f"FINE36 R2 D65 Δu'v' >= 0.0006: {f2_duv:.4f}"
        assert f2_grays < 0.45, f"FINE36 R2 Grays ΔE00 >= 0.45: {f2_grays:.2f}"
        assert f2_nat < 1.0, f"FINE36 R2 Portrait & Natural ΔE00 >= 1.0: {f2_nat:.2f}"
        assert f2_real < 0.75, f"FINE36 R2 Realistic ΔE00 >= 0.75: {f2_real:.2f}"

        dm.solve_refine(
            jf2, bf2, bf3, "SYN_F36_R3", eotf="srgb", damping=0.90, refine_mtx2=True, profile="portrait"
        )
        df3 = dm.decode_dcal_bin(bf3)
        make_json(jf3, df3, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_like_xyz)
        vf3 = dm.verify_meter_json(jf3, eotf="srgb")
        f3_cct = vf3["wp_cct"]
        f3_grays = vf3["summary"]["Grays"]
        f3_nat = vf3["summary"]["Portrait & Natural"]
        f3_real = vf3["summary"]["Realistic (no 100% RGBCMY)"]
        print(
            f"FINE36 Portrait R2->R3 : CCT={f3_cct:.1f}K | Grays={f3_grays:.2f} | "
            f"Nat={f3_nat:.2f} | Real={f3_real:.2f}"
        )
        assert abs(f3_cct - 6504.0) <= 20.0, f"FINE36 R3 CCT out of range: {f3_cct:.1f}K"
        assert f3_grays < 0.20, f"FINE36 R3 Grays ΔE00 >= 0.20: {f3_grays:.2f}"
        assert f3_nat <= f2_nat + 0.05, f"FINE36 R3 Nat regressed: {f2_nat:.2f} -> {f3_nat:.2f}"
        assert f3_real <= f2_real, f"FINE36 R3 Real regressed: {f2_real:.2f} -> {f3_real:.2f}"

        # Fourth suite: Sony ILCE-1 factory stock_gain=[125,128,136] Post-Gamma highlight clip + unclipping guard.
        print("\n=== SUITE 4: STOCK_GAIN=[125,128,136] HIGHLIGHT-UNCLIPPING (R1 -> R2) ===")
        sg = [125, 128, 136]
        jsg0 = d / "sg_uncal.json"
        bsg1 = d / "DCAL_SG_R1.BIN"
        jsg1 = d / "sg_r1.json"
        bsg2 = d / "DCAL_SG_R2.BIN"
        jsg2 = d / "sg_r2.json"
        make_json(jsg0, None, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_stock_gain_xyz)
        _, sg0_patches = dm.load_meter_json(jsg0)
        sg0_net = dm._net_xyz_map(sg0_patches)
        sg0_cct95 = dm.xyz_to_cct(sg0_net[24])
        sg0_cctw = dm.xyz_to_cct(sg0_net[9])
        print(f"UNCAL cliff check: Gray_95={sg0_cct95:.0f}K -> White_100={sg0_cctw:.0f}K (drop={sg0_cct95 - sg0_cctw:.0f}K)")
        assert sg0_cct95 - sg0_cctw > 600.0, f"Expected >600K cliff, got {sg0_cct95 - sg0_cctw:.0f}K"

        dm.solve_open_loop(
            jsg0, bsg1, "SYN_SG_R1", eotf="srgb", ycc="bt601", profile="portrait", stock_gain=sg
        )
        dsg1 = dm.decode_dcal_bin(bsg1)
        ghw1 = [dm._hw_gain_out(sg[c], dsg1["gain_q8"][c]) for c in range(3)]
        assert all(v <= 128 for v in ghw1), f"R1 g_hw clipped > 128: {ghw1}"
        assert dsg1["gain_q8"][2] <= 241, f"R1 Blue gain_q8 > 241: {dsg1['gain_q8'][2]}"
        for c in range(3):
            assert dsg1["gamma_q10"][c][40] * ghw1[c] <= 1024 * 128, (
                f"R1 white DAC clip ch={c}: gam40={dsg1['gamma_q10'][c][40]} g_hw={ghw1[c]}"
            )
        for r in range(3):
            assert sum(dsg1["mtx2_q9"][r * 3 : (r + 1) * 3]) == 512, "SG R1 mtx2 row sum != 512"

        make_json(jsg1, dsg1, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_stock_gain_xyz)
        vsg1 = dm.verify_meter_json(jsg1, eotf="srgb")
        _, sg1_patches = dm.load_meter_json(jsg1)
        sg1_net = dm._net_xyz_map(sg1_patches)
        sg1_cct95 = dm.xyz_to_cct(sg1_net[24])
        sg1_cctw = dm.xyz_to_cct(sg1_net[9])
        print(
            f"SG R1: g_hw={ghw1} | 95%={sg1_cct95:.0f}K W={sg1_cctw:.0f}K (|Δ|={abs(sg1_cct95 - sg1_cctw):.0f}K) | "
            f"Grays={vsg1['summary']['Grays']:.2f} | Nat={vsg1['summary']['Portrait & Natural']:.2f} | "
            f"Real={vsg1['summary']['Realistic (no 100% RGBCMY)']:.2f}"
        )
        assert abs(sg1_cct95 - sg1_cctw) < 80.0, f"SG R1 highlight cliff remains: {sg1_cct95:.0f} vs {sg1_cctw:.0f}"
        assert abs(sg1_cctw - 6504.0) <= 45.0, f"SG R1 W CCT out of range: {sg1_cctw:.1f}K"
        assert vsg1["summary"]["Grays"] < 0.45, f"SG R1 Grays >= 0.45: {vsg1['summary']['Grays']:.2f}"
        assert vsg1["summary"]["Portrait & Natural"] < 1.15, f"SG R1 Nat >= 1.15: {vsg1['summary']['Portrait & Natural']:.2f}"
        assert vsg1["summary"]["Realistic (no 100% RGBCMY)"] < 0.85, f"SG R1 Real >= 0.85: {vsg1['summary']['Realistic (no 100% RGBCMY)']:.2f}"

        dm.solve_refine(
            jsg1, bsg1, bsg2, "SYN_SG_R2", eotf="srgb", damping=0.90, refine_mtx2=True,
            profile="portrait", stock_gain=sg,
        )
        dsg2 = dm.decode_dcal_bin(bsg2)
        ghw2 = [dm._hw_gain_out(sg[c], dsg2["gain_q8"][c]) for c in range(3)]
        assert all(v <= 128 for v in ghw2), f"R2 g_hw re-clipped > 128: {ghw2}"
        assert dsg2["gain_q8"][2] <= 241, f"R2 Blue gain_q8 re-clipped > 241: {dsg2['gain_q8'][2]}"
        for c in range(3):
            assert dsg2["gamma_q10"][c][40] * ghw2[c] <= 1024 * 128, (
                f"R2 white DAC clip ch={c}: gam40={dsg2['gamma_q10'][c][40]} g_hw={ghw2[c]}"
            )
        for r in range(3):
            assert sum(dsg2["mtx2_q9"][r * 3 : (r + 1) * 3]) == 512, "SG R2 mtx2 row sum != 512"

        make_json(jsg2, dsg2, patch_list=dm.PATCHES_FINE36, sim_fn=sim_ilce1_stock_gain_xyz)
        vsg2 = dm.verify_meter_json(jsg2, eotf="srgb")
        print(
            f"SG R2: g_hw={ghw2} | W_CCT={vsg2['wp_cct']:.1f}K | D65 Δu'v'={vsg2['wp_duv']:.4f} | "
            f"Grays={vsg2['summary']['Grays']:.2f} | Real={vsg2['summary']['Realistic (no 100% RGBCMY)']:.2f}"
        )
        assert abs(vsg2["wp_cct"] - 6504.0) <= 20.0, f"SG R2 W CCT out of range: {vsg2['wp_cct']:.1f}K"
        assert vsg2["wp_duv"] < 0.0005, f"SG R2 D65 Δu'v' >= 0.0005: {vsg2['wp_duv']:.4f}"
        assert vsg2["summary"]["Grays"] < 0.20, f"SG R2 Grays >= 0.20: {vsg2['summary']['Grays']:.2f}"
        assert vsg2["summary"]["Realistic (no 100% RGBCMY)"] < 0.65, f"SG R2 Real >= 0.65: {vsg2['summary']['Realistic (no 100% RGBCMY)']:.2f}"

        # Fifth suite: gen-patches overwrite protection (default refuse, --force allow).
        print("\n=== SUITE 5: GEN-PATCHES OVERWRITE GUARD ===")
        pdir = d / "patches_guard"
        pdir.mkdir()
        sentinel = b"EXISTING_USER_PHOTO_DO_NOT_OVERWRITE"
        existing_photo = pdir / "dsc09001.jpg"
        existing_photo.write_bytes(sentinel)
        rc_refuse = dm.main(["gen-patches", "--set", "std18", "-o", str(pdir)])
        assert rc_refuse == 2, f"Expected exit 2 on existing photo collision, got {rc_refuse}"
        assert existing_photo.read_bytes() == sentinel, "Existing photo was modified despite overwrite guard!"
        assert not (pdir / "DSC09002.JPG").exists(), "Partial patch files written despite overwrite guard!"

        rc_force = dm.main(["gen-patches", "--set", "std18", "--force", "-o", str(pdir)])
        assert rc_force == 0, f"Expected exit 0 with --force, got {rc_force}"
        assert (pdir / "DSC09001.JPG").read_bytes() != sentinel, "--force did not overwrite DSC09001.JPG"
        assert (pdir / "DSC09018.JPG").is_file(), "--force did not write full std18 set"
        print("PASS: ALL DCAL METER SYNTHETIC TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
