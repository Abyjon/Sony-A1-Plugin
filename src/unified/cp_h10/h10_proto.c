/*
 * ILCE-1 (gen-1) official 4.00 — H10 Native STAPLE Synchronous Re-Anchor Engine
 * Lives on BOOT_GAP Page 2 (CP VA 0x00113000..0x00113FFF, L2 PTE 0x015E004C).
 * Zero VFP, zero hardware div, zero CNTFRQ reads; strict Cortex-A9 Thumb-2.
 *
 * Wraps CP VA 0x0073F5C8(SequenceMonObject *S):
 *   - Covers ALL tracking modes: is_train==1&&is_master==1 (Human/Animal/Bird ON),
 *     is_train==0 (Subject Rec OFF), Live View (type=1), and S2 Burst (type=2).
 *   - Isolates slave tracker (is_train==1 && is_master==0).
 *   - Yields 100% to native initial touch ([S+0x2dc]), native Face/Animal re-anchor ([S+0x1200]),
 *     native Face lock ([S+0x6a1]), and native live Ring2/SecEye (unless cross-class override).
 *   - Restores [S+0x1200] = 0 IMMEDIATELY after orig_0x0073F5C8(S) returns so Stage B
 *     (0x00725CE6 / 0x0071C830 / 0x0027FFBA) NEVER reads stale face-handoff rects.
 *   - Restores [S+0x14c8] = 3 if SA 0x80 resource was busy ([S+0x1800] == 0).
 */
#include <stdint.h>
#include "p1_step3_abi.h"
#include "h10_proto.h"

/* Existing P1S3Header RT field offsets (read-only by H10) */
#define P1S3_RT_OFF             664u   /* P1S3RtState inside P1S3Header */
#define P1S3_RT_GEN_OFF         (P1S3_RT_OFF + 0u)   /* cp_generation */
#define P1S3_RT_ACTIVE_OFF      (P1S3_RT_OFF + 16u)  /* rt_active */
#define P1S3_RT_RAW_X_OFF       (P1S3_RT_OFF + 24u)  /* u16 raw_x */
#define P1S3_RT_RAW_Y_OFF       (P1S3_RT_OFF + 26u)  /* u16 raw_y */

/* SequenceMonObject (S) & embedded DataMonObject (D = S + 0x110) verified offsets */
#define S_OFF_D                 0x0110u
#define S_OFF_IS_TRAIN          0x02A0u
#define S_OFF_IS_MASTER         0x02A2u
#define S_OFF_TOUCH_INIT        0x02DCu /* D + 0x1CC */
#define S_OFF_FACE_ACTIVE       0x06A1u /* D + 0x591 */
#define S_OFF_REANCHOR_FLAG     0x1200u /* D + 0x10F0 */
#define S_OFF_STAPLE_STATE      0x14C8u /* D + 0x13B8 (1=TRAIN, 2=TRACK, 3=READY) */
#define S_OFF_REANCHOR_X        0x14D8u /* D + 0x13C8 (half-res 0..L1_W-1) */
#define S_OFF_REANCHOR_Y        0x14DAu /* D + 0x13CA (half-res 0..L1_H-1) */
#define S_OFF_HIST_TYPE         0x17D0u /* D + 0x16C0 */
#define S_OFF_HIST_ID           0x17D4u /* D + 0x16C4 */
#define S_OFF_TRAIN_SUBMITTED   0x1800u /* set to 1 at 0x0073F6B0 when TRAIN acquired 0x80 */

/* Verified ILCE-1 4.00 Real-Time Tracking CP VAs (same as cp_ai_p1/engine.c) */
#define RT_MASTER_MODE_VA       (0x0117E6E0u + 0x0818u)
#define RT_S1_LATCH_VA          0x013442E0u

/* DataMonObject (D = S + 0x110) pyramid, tracking state & post-TRAIN sync offsets */
#define D_OFF_L0_W              0x0008u
#define D_OFF_L0_H              0x000Au
#define D_OFF_L1_W              0x0018u
#define D_OFF_L1_H              0x001Au
#define D_OFF_FRAME_TYPE        0x0050u
#define D_OFF_CUR_TIME_LO       0x0078u
#define D_OFF_CUR_TIME_HI       0x007Cu
#define D_OFF_TRK_ACTIVE_379    0x0379u /* 1 when STAPLE tracking session is alive */
#define D_OFF_TRK_LOCKED_37A    0x037Au /* 1 when locked (V+06=1/trk_exec=3), 0 when lost (V+06=2/trk_exec=4) */
#define D_OFF_CUR_CENTER_XY     0x13C0u /* synced from D+0x13D8 in TOUCH_INIT==1 (0x00282E1E) */
#define D_OFF_SLOT0_XY          0x13D8u /* written by 0x00724990 TRAIN */
#define D_OFF_REDET_HIT_PTR     0x16A4u /* stale old-background re-detector hit checked at 0x007259E2 */
#define D_OFF_LOST_TS_LO        0x16B8u /* lost-timeout reference synced at 0x00282E2E */
#define D_OFF_LOST_TS_HI        0x16BCu

/* Stock CP Thumb function entry points (bit 0 set for Thumb interworking) */
#define CP_FN_STAPLE_ENG_INST   0x007247BDu /* returns r8 singleton (0x0114B8F8); +4=anchor_xy, +8..15=lost_timer */
#define CP_FN_SMOOTHER_INST     0x007265B9u /* returns smoother singleton (0x0114B9B0) */
#define CP_FN_SMOOTHER_RESET    0x007267E3u /* resets smoother history (called at 0x00282E2A) */

/* Valid CP DRAM pointer window for SequenceMonObject S */
#define CP_VA_MIN               0x00100000u
#define CP_VA_MAX               0x02000000u

#define CTRL ((volatile H10Ctrl *)(uintptr_t)H10_CTRL_VA)

extern void original_staple_start(uint32_t seq_obj);

static inline uint8_t  rd8 (uint32_t a) { return *(const volatile uint8_t  *)(uintptr_t)a; }
static inline uint16_t rd16(uint32_t a) { return *(const volatile uint16_t *)(uintptr_t)a; }
static inline uint32_t rd32(uint32_t a) { return *(const volatile uint32_t *)(uintptr_t)a; }
static inline void wr8 (uint32_t a, uint8_t  v) { *(volatile uint8_t  *)(uintptr_t)a = v; }
static inline void wr16(uint32_t a, uint16_t v) { *(volatile uint16_t *)(uintptr_t)a = v; }
static inline void wr32(uint32_t a, uint32_t v) { *(volatile uint32_t *)(uintptr_t)a = v; }

static inline void dmb_sy(void) { __asm__ volatile("dmb sy" ::: "memory"); }

static inline uint64_t read_cntpct(void) {
    uint32_t lo, hi;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/* Exact live-verified ILCE-1 4.00 Ring2 / SecEye / HumanRing checks (identical to cp_ai_p1/engine.c!).
 * Ring2 & SecEye always yield unconditionally. For HumanRing, yield when the face rect is invalid
 * (conservative fallback) or when native STAPLE (raw_x, raw_y) is already on/near the HumanRing rect;
 * do NOT silence H10 if STAPLE is lost (rescue_mode) or stuck far away from the close face! */
static int stock_eye_busy(int rescue_mode, uint16_t raw_x, uint16_t raw_y) {
    uint32_t r2i = rd32(P1S3_RING2_BASE_VA + P1S3_RING2_IDX_OFF);
    if (r2i >= 8u) return 1;
    uint32_t r2s = P1S3_RING2_BASE_VA + 4u + r2i * P1S3_RING2_STRIDE;
    if (rd32(r2s + 0x14u) != 0u || rd32(r2s + 0x18u) != 0u) return 1;

    uint32_t sei = rd32(P1S3_SEC_EYE_IDX_VA);
    if (sei >= 4u || rd32(P1S3_SEC_EYE_BASE_VA + sei * 0x90u + 0x1Cu) != 0u) return 1;

    uint32_t hui = rd32(P1S3_HUMAN_BASE_VA + P1S3_HUMAN_IDX_OFF);
    if (hui >= 8u) return 1;
    uint32_t hus = P1S3_HUMAN_BASE_VA + 4u + hui * P1S3_HUMAN_STRIDE;
    if (rd32(hus + 0x24u) != 0u || rd32(hus + 0x28u) != 0u || rd8(hus + 0x26Du) != 0u) {
        int32_t hx0 = (int32_t)rd32(hus + 0x30u);
        int32_t hy0 = (int32_t)rd32(hus + 0x34u);
        int32_t hx1 = (int32_t)rd32(hus + 0x38u);
        int32_t hy1 = (int32_t)rd32(hus + 0x3Cu);
        if (hx0 < 0 || hy0 < 0 || hx1 <= hx0 || hy1 <= hy0 || hx1 > 640 || hy1 > 426) {
            return 1;
        }
        if (!rescue_mode &&
            (int32_t)raw_x >= hx0 - 48 && (int32_t)raw_x <= hx1 + 48 &&
            (int32_t)raw_y >= hy0 - 48 && (int32_t)raw_y <= hy1 + 48) {
            return 1;
        }
    }
    return 0;
}

static uint32_t eval_h10_arm(uint32_t s, uint16_t *out_xh, uint16_t *out_yh,
                             uint32_t *out_gen, uint64_t *out_now) {
    volatile H10Ctrl *c = CTRL;
    if (c->magic != H10_MAGIC || !(c->flags & H10_CF_ENABLE)) {
        c->skip_other++;
        return H10_R_DISABLED;
    }
    if ((s & 3u) || s < CP_VA_MIN || s > CP_VA_MAX - 0x2000u) {
        c->skip_other++;
        return H10_R_BAD_PTR;
    }

    uint32_t d = s + S_OFF_D;
    uint8_t is_train  = rd8(s + S_OFF_IS_TRAIN);
    uint8_t is_master = rd8(s + S_OFF_IS_MASTER);
    uint32_t ftype    = rd32(d + D_OFF_FRAME_TYPE);
    c->last_mode_flags = (uint32_t)is_train | ((uint32_t)is_master << 1) | ((ftype & 0xFFu) << 8);

    /* Never touch secondary/slave tracker (is_train==1 && is_master==0) */
    if (is_train && !is_master) {
        c->skip_other++;
        return H10_R_SLAVE;
    }

    /* Yield 100% to native initial touch, native Face/Animal re-anchor, or native Face lock */
    if (rd8(s + S_OFF_TOUCH_INIT) != 0u) {
        c->yield_native++;
        return H10_R_INIT_TOUCH;
    }
    if (rd8(s + S_OFF_REANCHOR_FLAG) != 0u) {
        c->yield_native++;
        return H10_R_NATIVE_ARMED;
    }
    if (rd8(s + S_OFF_FACE_ACTIVE) != 0u) {
        c->yield_native++;
        return H10_R_NATIVE_FACE;
    }
    /* Yield 100% while Full-Time DMF is manually overriding focus ring */
    {
        const volatile FtdmfCtrl *fd = (const volatile FtdmfCtrl *)(uintptr_t)FTDMF_CTRL_VA;
        if (fd->magic == FTDMF_MAGIC && fd->enable != 0u && fd->ftdmf_active != 0u) {
            c->yield_native++;
            return H10_R_FTDMF_ACTIVE;
        }
    }

    /* Require previous STAPLE frame cleanly completed (state == 3) */
    uint32_t st_pre = rd32(s + S_OFF_STAPLE_STATE);
    c->last_d_state_pre = st_pre;
    if (st_pre != 3u) {
        c->skip_other++;
        return H10_R_STATE_NOT_READY;
    }

    /* Require valid P1S3 header */
    if (rd32(P1S3_HDR_VA) != P1S3_MAGIC) {
        c->skip_other++;
        return H10_R_INACTIVE;
    }
    uint32_t gen = rd32(P1S3_HDR_VA + P1S3_RT_GEN_OFF);
    uint32_t act = rd32(P1S3_HDR_VA + P1S3_RT_ACTIVE_OFF);

    /* Textbook seqlock read: AP writes req_seq (+8) -> payload -> req_seq_commit (+44);
     * CP reads req_seq_commit FIRST, dmb, payload, dmb, req_seq LAST! */
    uint32_t seq2 = c->req_seq_commit;
    dmb_sy();
    uint32_t flags    = c->flags;
    uint32_t req_gen  = c->cp_generation;
    uint64_t req_tick = c->req_tick;
    uint32_t cd_ticks = c->cooldown_ticks;
    uint16_t cx       = c->target_cx;
    uint16_t cy       = c->target_cy;
    uint16_t bx0      = c->box_x0;
    uint16_t by0      = c->box_y0;
    uint16_t bx1      = c->box_x1;
    uint16_t by1      = c->box_y1;
    uint16_t ref_w    = c->ref_w;
    uint16_t ref_h    = c->ref_h;
    dmb_sy();
    uint32_t seq1 = c->req_seq;
    if (!seq2 || seq1 != seq2 || !(flags & H10_CF_ENABLE)) {
        c->skip_other++;
        return H10_R_INACTIVE;
    }

    int rescue_mode = 0;
    if (gen && act) {
        if (req_gen != gen) {
            c->skip_other++;
            return H10_R_GEN_MISMATCH;
        }
    } else {
        /* Lost-state rescue & green-dot revive: ONLY when S1 is held in Tracking area mode
         * (RT_MASTER+0x818==1 && RT_S1_LATCH==1) AND STAPLE is unlocked (D+0x37A==0).
         * - D+0x379==1: S1_CUSTOM_NOT_TRACKING (trk_exec==4) -> H10_CF_RESCUE_LOST (H10_R_RESCUED)
         * - D+0x379==0: timed out at 0x0072619C to green dots -> requires H10_CF_REVIVE_DROPPED
         *   (only set by AP if RT was genuinely active earlier in this same S1 press); Sony's own
         *   0x00282C08 inside 0x0073F5C8 TRAIN automatically restores D+0x379=1! */
        if (!(flags & H10_CF_RESCUE_LOST) || req_gen != 0u ||
            rd32(RT_MASTER_MODE_VA) != 1u || rd32(RT_S1_LATCH_VA) != 1u ||
            rd8(d + D_OFF_TRK_LOCKED_37A) != 0u) {
            c->skip_other++;
            return H10_R_INACTIVE;
        }
        uint8_t d379 = rd8(d + D_OFF_TRK_ACTIVE_379);
        if (d379 == 1u) {
            rescue_mode = 1;
        } else if (d379 == 0u && (flags & H10_CF_REVIVE_DROPPED)) {
            rescue_mode = 2;
        } else {
            c->skip_other++;
            return H10_R_INACTIVE;
        }
    }

    uint16_t raw_x = rd16(P1S3_HDR_VA + P1S3_RT_RAW_X_OFF);
    uint16_t raw_y = rd16(P1S3_HDR_VA + P1S3_RT_RAW_Y_OFF);
    c->last_raw_xy = ((uint32_t)raw_x << 16) | (uint32_t)raw_y;

    /* Yield to real stock bird/animal eye (or locked HumanRing) unless cross-class manual override */
    if (!(flags & H10_CF_OVERRIDE_STOCK) && stock_eye_busy(rescue_mode, raw_x, raw_y)) {
        c->yield_native++;
        return H10_R_EYE_BUSY;
    }

    /* Freshness check (2 MHz CNTPCT, <= 150 ms) */
    uint64_t now = read_cntpct();
    if (now < req_tick || (now - req_tick) > H10_MAX_REQ_AGE_TICKS) {
        c->skip_other++;
        return H10_R_STALE;
    }

    /* Validate pyramid dimensions & box geometry (allow 640x424..432 / 320x212..216 3:2 still tolerance) */
    uint16_t l0_w = rd16(d + D_OFF_L0_W);
    uint16_t l0_h = rd16(d + D_OFF_L0_H);
    uint16_t l1_w = rd16(d + D_OFF_L1_W);
    uint16_t l1_h = rd16(d + D_OFF_L1_H);
    c->last_l0_wh = ((uint32_t)l0_w << 16) | (uint32_t)l0_h;
    int dim_ok = (l0_w == ref_w && l0_h == ref_h) ||
                 (ref_w == 640u && ref_h == 426u && l0_w == 640u && l0_h >= 424u && l0_h <= 432u &&
                  l1_w == 320u && l1_h >= 212u && l1_h <= 216u);
    if (!l0_w || !l0_h || !l1_w || !l1_h || !dim_ok ||
        bx1 <= bx0 || by1 <= by0 || bx1 > ref_w || by1 > ref_h ||
        cx >= ref_w || cy >= ref_h) {
        c->skip_other++;
        return H10_R_BAD_BOX;
    }

    /* Event-driven drift gate: suppress if native STAPLE center is already inside confirmed AI box
     * (skipped in rescue_mode because STAPLE is lost and raw_x/raw_y are invalid). */
    if (!rescue_mode && raw_x >= bx0 && raw_x <= bx1 && raw_y >= by0 && raw_y <= by1) {
        c->skip_in_box++;
        return H10_R_IN_BOX;
    }

    /* Cooldown gate (prevents SA 0x80 thrashing; active RT resets on new gen, rescue always throttles) */
    if (!cd_ticks) cd_ticks = (uint32_t)H10_DEFAULT_COOLDOWN_TICKS;
    int cd_active = rescue_mode ? (c->last_submit_tick != 0ull)
                                : (c->last_submit_gen == gen && c->last_submit_tick != 0ull);
    if (cd_active && now >= c->last_submit_tick &&
        (now - c->last_submit_tick) < (uint64_t)cd_ticks) {
        c->skip_cooldown++;
        return H10_R_COOLDOWN;
    }

    /* Convert 640x426 target center to half-res Level-1 pyramid coords and clamp strictly inside [0, l1-1] */
    uint16_t xh = (uint16_t)(cx >> 1);
    uint16_t yh = (uint16_t)(cy >> 1);
    if (xh >= l1_w) xh = (uint16_t)(l1_w - 1u);
    if (yh >= l1_h) yh = (uint16_t)(l1_h - 1u);

    *out_xh = xh;
    *out_yh = yh;
    *out_gen = rescue_mode ? 0u : gen;
    *out_now = now;
    return (rescue_mode == 2) ? H10_R_REVIVED : (rescue_mode ? H10_R_RESCUED : H10_R_SUBMITTED);
}

/* Entry point patched from CP VA 0x0073F5C8 via single 4-byte Thumb-2 b.w */
__attribute__((section(".stub_h10"), used))
void stub_h10(uint32_t seq_obj) {
    volatile H10Ctrl *c = CTRL;
    c->calls++;

    uint16_t xh = 0u, yh = 0u;
    uint32_t gen = 0u;
    uint64_t now = 0ull;
    uint32_t verdict = eval_h10_arm(seq_obj, &xh, &yh, &gen, &now);

    if (verdict != H10_R_SUBMITTED && verdict != H10_R_RESCUED && verdict != H10_R_REVIVED) {
        c->last_reason = verdict;
        if (verdict < 32u) c->reason_mask |= (1u << verdict);
        if (verdict != H10_R_DISABLED) c->last_active_reason = verdict;
        original_staple_start(seq_obj);
        if ((seq_obj & 3u) == 0u && seq_obj >= CP_VA_MIN && seq_obj <= CP_VA_MAX - 0x2000u) {
            c->last_d_state_post = rd32(seq_obj + S_OFF_STAPLE_STATE);
        }
        return;
    }

    wr16(seq_obj + S_OFF_REANCHOR_X, xh);
    wr16(seq_obj + S_OFF_REANCHOR_Y, yh);
    wr32(seq_obj + S_OFF_HIST_TYPE, 0u);
    wr32(seq_obj + S_OFF_HIST_ID, 0u);
    wr8 (seq_obj + S_OFF_TRAIN_SUBMITTED, 0u);
    wr8 (seq_obj + S_OFF_REANCHOR_FLAG, 1u);

    original_staple_start(seq_obj);

    /* Immediately restore [S+0x1200] = 0 so Stage B (0x00725CE6/0x0071C830/0x0027FFBA)
     * NEVER reads stale Face-handoff rects, and Mode 2 (is_train==0) never loops TRAIN. */
    wr8(seq_obj + S_OFF_REANCHOR_FLAG, 0u);

    c->last_d_state_post = rd32(seq_obj + S_OFF_STAPLE_STATE);
    c->last_written_xh = xh;
    c->last_written_yh = yh;

    if (rd8(seq_obj + S_OFF_TRAIN_SUBMITTED) != 0u) {
        /* Complete Sony's TOUCH_INIT==1 post-TRAIN state sync (0x00282E14..0x00282E3C,
         * WITHOUT touching 0x1000 resource lock or D+0x378 generation):
         *   1. Update [0x007247BC()+4] & D+0x13C0 = D+0x13D8 so 0x0072597E NEVER snaps back to old background
         *   2. Clear 0x00726152 lost-start timer at [0x007247BC()+8..15]
         *   3. Refresh lost timeout D+0x16B8/16BC = D+0x78 and clear stale re-detector hit D+0x16A4 = 0
         *   4. Reset smoother singleton 0x007265B8() via stock 0x007267E2() so box snaps without lag */
        uint32_t d = seq_obj + S_OFF_D;
        uint32_t new_xy = rd32(d + D_OFF_SLOT0_XY);
        uint32_t eng = ((uint32_t (*)(void))(uintptr_t)CP_FN_STAPLE_ENG_INST)();
        if ((eng & 3u) == 0u && eng >= CP_VA_MIN && eng <= CP_VA_MAX - 0x40u) {
            wr32(eng + 4u, new_xy);
            wr32(eng + 8u, 0u);
            wr32(eng + 12u, 0u);
        }
        wr32(d + D_OFF_CUR_CENTER_XY, new_xy);
        wr32(d + D_OFF_LOST_TS_LO, rd32(d + D_OFF_CUR_TIME_LO));
        wr32(d + D_OFF_LOST_TS_HI, rd32(d + D_OFF_CUR_TIME_HI));
        wr32(d + D_OFF_REDET_HIT_PTR, 0u);
        uint32_t sm = ((uint32_t (*)(void))(uintptr_t)CP_FN_SMOOTHER_INST)();
        if ((sm & 3u) == 0u && sm >= CP_VA_MIN && sm <= CP_VA_MAX - 0x300u) {
            uint32_t vt0 = rd32(sm);
            uint32_t vt1 = rd32(sm + 0x4Cu);
            if (vt0 >= 0x00108000u && vt0 < 0x01100000u &&
                vt1 >= 0x00108000u && vt1 < 0x01100000u) {
                ((void (*)(uint32_t))(uintptr_t)CP_FN_SMOOTHER_RESET)(sm);
            }
        }

        c->submitted++;
        c->last_submit_tick = now;
        c->last_submit_gen = gen;
        c->last_reason = verdict;
        c->last_active_reason = verdict;
        c->reason_mask |= (1u << verdict);
    } else {
        /* 0x00290060(0x80) was busy after 0x0072482E flipped state 3->1; restore 3 so DETECT stays alive */
        if (rd32(seq_obj + S_OFF_STAPLE_STATE) == 1u) {
            wr32(seq_obj + S_OFF_STAPLE_STATE, 3u);
        }
        c->last_d_state_post = rd32(seq_obj + S_OFF_STAPLE_STATE);
        c->sa_busy++;
        c->last_reason = H10_R_SA_BUSY;
        c->last_active_reason = H10_R_SA_BUSY;
        c->reason_mask |= (1u << H10_R_SA_BUSY);
    }
}
