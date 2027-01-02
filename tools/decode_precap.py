#!/usr/bin/env python3
"""Decode ILCE-1 (gen-1) 4.00 Phase B v1 CP Status Dump & AP Resident Log."""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

PRECAP_STATUS_MAGIC = 0x50535250  # 'PRSP'
PRECAP_MAGIC = 0x31435250         # 'PRC1'
LOG_MAGIC = 0x31424350            # 'PCB1'

RING_CAP = 72
DIAG_CAP = 256
DATA_SIZE = 256 + RING_CAP * 64 + DIAG_CAP * 64  # 21,248 B
TOTAL_STATUS_SIZE = 128 + DATA_SIZE              # 21,376 B

CMD_NAMES = {0: "BYPASS", 1: "HOLD", 2: "COMMIT", 3: "CANCEL"}
STATE_NAMES = {
    0: "IDLE", 1: "HOLDING", 2: "COMMITTING", 3: "PASSTHRU",
    4: "CANCELLING", 5: "FAULT_FROZEN",
}
DIAG_NAMES = {
    1: "HOLD_PUSH", 2: "EVICT_OK", 3: "EVICT_ERR", 4: "COMMIT_ONE",
    5: "COMMIT_DONE", 6: "CANCEL_ONE", 7: "CANCEL_TRAIL", 8: "GUARD_BYPASS",
    9: "LDE_SEEN", 10: "DRAIN_TASK", 11: "FAULT",
}
LOG_REC_NAMES = {
    1: "BEGIN", 2: "CP_INSTALLED", 3: "ROUND_START", 4: "COMMIT_SYNC",
    5: "EV2", 6: "BB_OUT", 7: "ROUND_END", 8: "KEY_ACTION",
    9: "CP_UNINSTALLED", 10: "ERROR", 11: "DONE", 12: "HUD_EVENT",
    13: "CANCEL_DIAG", 14: "HL_STATE", 15: "PREF_STATE",
}
PREF_EV_NAMES = {
    1: "IO_ERR", 2: "BLOCKED", 3: "GEN_RESYNC", 4: "WRITE_ERR",
    5: "WRITE_OK", 6: "LOAD",
}
MENU_RES_NAMES = {
    0: "SENT", 1: "UI_OK", 2: "UI_FAIL", 3: "UI_TIMEOUT",
    4: "NO_OWNER", 5: "OWNER_OK", 6: "OWNER_FAIL",
}
HUD_ACT_NAMES = {
    1: "HOOK_INSTALLED", 2: "HOOK_SKIPPED", 3: "SPRITE_CREATED",
    4: "SHOW", 5: "HIDE", 6: "SWAP2_CLEAR", 7: "REJECT",
    8: "ROOT_LOST", 9: "TEARDOWN_OK", 10: "TEARDOWN_TMO",
    11: "SUSPEND_PAUSE", 12: "SUSPEND_RESUME",
    13: "MOVIE_BIRD_OK", 14: "MOVIE_BIRD_SKIP",
}


def fnv1a_64(b: bytes) -> int:
    h = 14695981039346656037
    for x in b:
        h = ((h ^ x) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


def decode_status_bytes(raw: bytes) -> dict:
    if len(raw) != TOTAL_STATUS_SIZE:
        raise ValueError(f"Expected {TOTAL_STATUS_SIZE} B status dump, got {len(raw)} B")

    env_vals = struct.unpack_from("<IIQQIIIIIIIIIIH3BBHIIQ10I", raw, 0)
    (
        magic, version, ap_mono_ns, ap_real_ns, elapsed_us,
        l2_10a, l2_10b, l2_f41, h_stage, h_lde,
        snap_d8, snap_l10, snap_l20, snap_q0, snap_t,
        fb0, fb1, fb2, cp_id_ok, _rsv46, data_bytes, dma_errs, data_fnv64,
    ) = env_vals[:23]
    if magic != PRECAP_STATUS_MAGIC:
        raise ValueError(f"Bad status magic: {magic:#010x}")

    payload = raw[128:]
    fnv_ok = fnv1a_64(payload) == data_fnv64

    ctrl_w = struct.unpack_from("<64I", payload, 0)
    ctrl = {
        "magic_ok": ctrl_w[0] == PRECAP_MAGIC,
        "magic": f"{ctrl_w[0]:#010x}",
        "version": ctrl_w[1],
        "code_bytes": ctrl_w[2],
        "code_pages": ctrl_w[3],
        "cmd_mode": CMD_NAMES.get(ctrl_w[4], f"UNK({ctrl_w[4]})"),
        "cmd_mode_id": ctrl_w[4],
        "target_k": ctrl_w[5],
        "cmd_epoch": ctrl_w[6],
        "cmd_flags": f"{ctrl_w[7]:#x}",
        "target_win_ms": (ctrl_w[7] >> 16) & 0xFFFF,
        "time_window_mode": bool(ctrl_w[7] & 0x4),
        "lock_word": ctrl_w[8],
        "active_state": STATE_NAMES.get(ctrl_w[9], f"UNK({ctrl_w[9]})"),
        "active_state_id": ctrl_w[9],
        "active_epoch": ctrl_w[10],
        "active_gid": ctrl_w[11],
        "ring_head": ctrl_w[12],
        "ring_count": ctrl_w[13],
        "ring_peak": ctrl_w[14],
        "lde_seen_epoch": ctrl_w[15],
        "held_round": ctrl_w[16],
        "evicted_round": ctrl_w[17],
        "committed_round": ctrl_w[18],
        "passthru_round": ctrl_w[19],
        "cancelled_round": ctrl_w[20],
        "committed_first_tag": f"{ctrl_w[21]:#010x}",
        "committed_first_exp": ctrl_w[22],
        "drain_posted": ctrl_w[23],
        "evicted_total": ctrl_w[24],
        "committed_total": ctrl_w[25],
        "passthru_total": ctrl_w[26],
        "stage_all_cnt": ctrl_w[27],
        "stage67_cnt": ctrl_w[28],
        "lde_cnt": ctrl_w[29],
        "drain_post_cnt": ctrl_w[30],
        "drain_run_cnt": ctrl_w[31],
        "guard_bypass_cnt": ctrl_w[32],
        "bad_ptr_cnt": ctrl_w[33],
        "evict_err_cnt": ctrl_w[34],
        "last_err_code": ctrl_w[35],
        "last_err_detail": f"{ctrl_w[36]:#x}",
        "cpu_mask": f"{ctrl_w[37]:#x}",
        "diag_write_seq": ctrl_w[38],
        "gate7_queued_cnt": ctrl_w[39],
        "last_ts": (ctrl_w[41] << 32) | ctrl_w[40],
        "gate7_immed_cnt": ctrl_w[42],
        "lde_last_gid": ctrl_w[43],
        "lde_last_flags": f"{ctrl_w[44]:#x}",
    }

    live_slots = []
    for i in range(RING_CAP):
        s = struct.unpack_from("<16I", payload, 256 + i * 64)
        if s[13] != 0:
            live_slots.append({
                "slot": i, "w_ptr": f"{s[0]:#010x}", "j_ptr": f"{s[1]:#010x}",
                "exp_idx": s[2], "gid": s[3], "raw_h": s[4], "meta_h": s[5],
                "tag": f"{s[6]:#010x}", "adtime": s[7], "mask_62f0": f"{s[8]:#x}",
                "x_val": s[9], "ts": (s[11] << 32) | s[10], "epoch": s[12],
            })

    diag_recs = []
    diag_base = 256 + RING_CAP * 64
    for i in range(DIAG_CAP):
        d = struct.unpack_from("<IBBBB14I", payload, diag_base + i * 64)
        if d[0] != 0:
            diag_recs.append({
                "seq": d[0],
                "kind": DIAG_NAMES.get(d[1], f"UNK({d[1]})"),
                "cpu_id": d[2],
                "state": STATE_NAMES.get(d[3], f"UNK({d[3]})"),
                "cmd": CMD_NAMES.get(d[4], f"UNK({d[4]})"),
                "ts": (d[6] << 32) | d[5],
                "epoch": d[7], "gid": d[8], "exp_idx": d[9],
                "tag": f"{d[10]:#010x}", "w_ptr": f"{d[11]:#010x}",
                "j_ptr": f"{d[12]:#010x}", "raw_h": d[13], "meta_h": d[14],
                "adtime": d[15], "ring_count": d[16],
                "detail0": d[17], "detail1": d[18],
            })
    diag_recs.sort(key=lambda r: r["seq"])

    return {
        "envelope": {
            "magic": f"{magic:#010x}",
            "version": version,
            "ap_mono_ns": ap_mono_ns,
            "ap_real_ns": ap_real_ns,
            "elapsed_us": elapsed_us,
            "cp_id_ok": bool(cp_id_ok),
            "dma_errs": dma_errs,
            "fnv64_match": fnv_ok,
            "l2_0010a000": f"{l2_10a:#010x}",
            "l2_0010b000": f"{l2_10b:#010x}",
            "l2_00f41000": f"{l2_f41:#010x}",
            "hook_stage_u32": f"{h_stage:#010x}",
            "hook_lde_u32": f"{h_lde:#010x}",
            "globals": {
                "D_8": snap_d8, "L_10": snap_l10, "L_20": snap_l20,
                "Q_0": f"{snap_q0:#010x}", "T": snap_t, "fb3": [fb0, fb1, fb2],
            },
        },
        "ctrl": ctrl,
        "live_slots": live_slots,
        "diag_records": diag_recs,
    }


def decode_ap_log_bytes(raw: bytes) -> dict:
    recs = []
    off = 0
    while off + 16 <= len(raw):
        kind, size, ts_ns = struct.unpack_from("<IIQ", raw, off)
        off += 16
        if off + size > len(raw):
            break
        body = raw[off : off + size]
        off += size
        name = LOG_REC_NAMES.get(kind, f"UNK({kind})")
        item = {"kind": name, "kind_id": kind, "ts_ns": ts_ns}
        if kind == 1 and size == 16:
            m, v, k, tm = struct.unpack("<4I", body)
            item.update({"magic": f"{m:#010x}", "magic_ok": m == LOG_MAGIC, "ver": v, "init_win_ms": k, "init_k": k, "test_mode": tm})
        elif kind == 2 and size == 16:
            cl, l2, h1, h2 = struct.unpack("<4I", body)
            item.update({"code_len": cl, "l2_0": f"{l2:#010x}", "h1": f"{h1:#010x}", "h2": f"{h2:#010x}"})
        elif kind == 3 and size == 8:
            ep, k = struct.unpack("<2I", body)
            item.update({"epoch": ep, "target_win_ms": k, "target_k": k})
        elif kind == 4 and size == 24:
            ep, ft, p, sd, mt, _ = struct.unpack("<6I", body)
            item.update({"epoch": ep, "first_tag": f"{ft:#010x}", "ev7_pruned": p, "ev7_sync_drop": sd, "matched": bool(mt)})
        elif kind == 5 and size == 32:
            ep, sw, orig, drop, adj = struct.unpack("<IIQQQ", body)
            item.update({"epoch": ep, "swallowed": bool(sw), "orig_total": orig, "dropped": drop, "adj_total": adj})
        elif kind == 6 and size == 16:
            ep, sq, rc, _ = struct.unpack("<4I", body)
            item.update({"epoch": ep, "seq": sq, "rc": rc})
        elif kind == 7 and size == 40:
            vals = struct.unpack("<10I", body)
            item.update({
                "epoch": vals[0], "is_commit": bool(vals[1]),
                "ev7_seen": vals[2], "ev7_dropped": vals[3],
                "ev9_seen": vals[4], "ev10_seen": vals[5],
                "cp_evicted": vals[6], "cp_committed": vals[7],
                "cp_ring_rem": vals[8], "cp_errs": vals[9],
            })
        elif kind == 8 and size == 16:
            act, en, k, _ = struct.unpack("<4I", body)
            item.update({"action": act, "enabled": bool(en), "target_win_ms": k, "target_k": k})
        elif kind == 9 and size == 16:
            rc, any_h, c_nz, d_nz = struct.unpack("<i3I", body)
            item.update({"rc": rc, "any_hook": any_h, "code_nz": c_nz, "data_nz": d_nz})
        elif kind == 10 and size == 16:
            code, _, det = struct.unpack("<IIq", body)
            item.update({"code": code, "detail": det})
            if code == 209:
                u = det & 0xFFFFFFFFFFFFFFFF
                rej = u & 0xFFFF
                st = (u >> 16) & 0xF
                sub = (u >> 20) & 0xF
                b4 = (u >> 24) & 0xF
                b14 = (u >> 28) & 0xF
                wr = (u >> 32) & 0xFFFF
                crd = (u >> 48) & 0xFF
                hi = (u >> 56) & 0xFF
                sub_names = {1: "ST_WAIT_NEUTRAL", 2: "STANDBY_GUARDS", 3: "BIND_SSR", 4: "SSR_WAIT_FIRST"}
                item["s1_block"] = {
                    "sub": sub_names.get(sub, str(sub)),
                    "state": st,
                    "rej": f"{rej:#06x}",
                    "rej_bits": [i for i in range(16) if (rej & (1 << i))],
                    "ee_bad": bool(b4 & 1),
                    "en_still_bad": bool(b4 & 2),
                    "ee_start_en_bad": bool(b4 & 4),
                    "cap_active": bool(b4 & 8),
                    "still_shoot": bool(b14 & 1),
                    "wait_first_prop": bool(b14 & 2),
                    "auto_rev": bool(b14 & 4),
                    "wait_auto_rev": bool(b14 & 8),
                    "writing": wr,
                    "cap_rec_delta": crd,
                    "top_screen_id": hi & 0x3F,
                    "screen_type_bad": bool(hi & 0x40),
                    "ssr_wait_first": bool(hi & 0x80),
                }
        elif kind == 11 and size == 24:
            r, rnds, cm, cn, cpi, _ = struct.unpack("<6I", body)
            item.update({"reason": r, "rounds": rnds, "commits": cm, "cancels": cn, "cp_still_inst": cpi})
        elif kind == 12 and size == 32:
            act, mi, rc, cwh, sr, det, uit, gh = struct.unpack("<8I", body)
            item.update({
                "action": HUD_ACT_NAMES.get(act, f"UNK({act})"),
                "action_id": act, "mode_idx": mi, "rect_count": rc,
                "canvas_wh": f"{cwh >> 16}x{cwh & 0xFFFF}", "swaps_rem": sr,
                "detail": det, "ui_ticks": uit, "got_hooked": bool(gh),
            })
        elif kind == 14 and size == 8:
            st, rsn = struct.unpack("<II", body)
            hl_state = st if st < 0x80000000 else st - 0x100000000
            HL_REASONS = {
                0: "OK", 1: "HL_R_ELF", 2: "HL_R_GATE_BOUNDS", 3: "HL_R_TABLE_BOUNDS",
                4: "HL_R_GATE_FP", 5: "HL_R_PAGEMAP", 6: "HL_R_ROW5", 7: "HL_R_ROW26",
                8: "HL_R_SLOT_VALUE", 9: "HL_R_PATCH_FAIL",
            }
            HLB_REASONS = {
                0: "OK", 1: "HLB_R_ELF", 2: "HLB_R_GATE_FP", 3: "HLB_R_PAGEMAP",
                4: "HLB_R_TABLE_BOUNDS", 5: "HLB_R_ROW6", 6: "HLB_R_SLOT_VALUE",
                7: "HLB_R_PATCH_FAIL", 8: "HLB_R_RECT",
            }
            names = HLB_REASONS if hl_state in (2, -2) else HL_REASONS
            item.update({"state": hl_state, "reason": rsn,
                         "reason_name": names.get(rsn, f"UNK({rsn})")})
        elif kind == 15 and size == 12:
            ev, a, b = struct.unpack("<3I", body)
            item.update({"ev": ev, "ev_name": PREF_EV_NAMES.get(ev, f"UNK({ev})"),
                         "a": a, "b": b})
        elif kind == 0x7500 and size == 20:
            magic, sub, a, b, c = struct.unpack("<5I", body)
            if sub == 54:
                item.update({"tag": "MENU", "magic": magic, "seq": a,
                             "row": (b >> 16) & 0xFFFF, "idx": b & 0xFFFF,
                             "result_id": c,
                             "result": MENU_RES_NAMES.get(c, f"UNK({c})")})
            else:
                item.update({"tag": "A1_EVENT", "magic": magic, "code": sub,
                             "a": a, "b": b, "c": c})
        recs.append(item)
    return {"bytes": len(raw), "records": recs}


def format_status_text(doc: dict) -> str:
    e = doc["envelope"]
    c = doc["ctrl"]
    lines = [
        "=== ILCE-1 (gen-1) 4.00 Phase B v1 CP Pre-Capture Status ===",
        f"Envelope : cp_id_ok={e['cp_id_ok']} dma_errs={e['dma_errs']} fnv64_match={e['fnv64_match']} elapsed_us={e['elapsed_us']}",
        f"MMU/Hooks: L2_10A={e['l2_0010a000']} L2_10B={e['l2_0010b000']} L2_F41={e['l2_00f41000']} STAGE={e['hook_stage_u32']} LDE={e['hook_lde_u32']}",
        f"Control  : magic_ok={c['magic_ok']} cmd={c['cmd_mode']} state={c['active_state']} win={c['target_win_ms']}ms K_cap={c['target_k']} epoch={c['active_epoch']} gid={c['active_gid']}",
        f"Ring     : count={c['ring_count']} peak={c['ring_peak']} head={c['ring_head']} held_round={c['held_round']} evicted_round={c['evicted_round']} committed_round={c['committed_round']}",
        f"Totals   : evicted={c['evicted_total']} committed={c['committed_total']} passthru={c['passthru_total']} gate7_imm={c['gate7_immed_cnt']} gate7_q={c['gate7_queued_cnt']}",
        f"Counts   : stage_all={c['stage_all_cnt']} stage67={c['stage67_cnt']} lde={c['lde_cnt']} drain_post={c['drain_post_cnt']} drain_run={c['drain_run_cnt']}",
        f"Health   : guard_bypass={c['guard_bypass_cnt']} bad_ptr={c['bad_ptr_cnt']} evict_err={c['evict_err_cnt']} last_err={c['last_err_code']} cpu_mask={c['cpu_mask']}",
        f"Diag     : write_seq={c['diag_write_seq']} decoded={len(doc['diag_records'])} live_slots={len(doc['live_slots'])}",
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("path", type=Path)
    ap.add_argument("--kind", choices=["status", "ap-log"], default="status")
    ap.add_argument("--json-out", type=Path, default=None)
    args = ap.parse_args()
    raw = args.path.read_bytes()
    if args.kind == "status":
        doc = decode_status_bytes(raw)
        txt = format_status_text(doc)
        print(txt, end="")
    else:
        doc = decode_ap_log_bytes(raw)
        print(json.dumps(doc, indent=2))
    if args.json_out:
        args.json_out.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
