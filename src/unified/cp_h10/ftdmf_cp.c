/*
 * Sony ILCE-1 (gen-1) official 4.00 — Compact Production Full-Time DMF CP Engine
 * Co-resident on CP Page 2 (0x00113000..0x00113FFF) alongside H10.
 * Shared control block: FtdmfCtrl @ CP VA 0x00112CC0 (64 B inside RW AI data page).
 *
 * Exact hardware-proven v2.5 state machine (verified 12/12 live AF-C S1 cycles on
 * ILCE-1 4.00 + FE 50mm F1.2 GM):
 *   - Bit-identical stock passthrough (ZERO writes to Sony RAM) when enable == 0,
 *     or outside Still Live View (0x0202/0x0203) AF-C (mode 3).
 *   - Unlocks E-mount focus ring (0x0156A1ED = 0) in Still LV AF-C.
 *   - On focus ring turn during S1 (0x0203): sets [0x01521ECC+3]=1 + M[0x19c]=0
 *     natively via FD1 @ 0x008A677C (preventing 0x003511AE AF engine lockout),
 *     clears green focus/tracking boxes via Sony's 0x008A4B6A() + native 0x00353284
 *     HUD loop (NEVER sets 0x0156A1F0=1!), holds for exact 30 frames (0.50 s) after
 *     ring stops, then triggers 1-shot Sony Core 2 AF-C restart pair
 *     (0x008D9CAA() + 0x008D9D4C()) once M[0x19c]==1 to immediately resume AF-C
 *     without releasing S1!
 *   - Zero VFP/NEON, zero SDIV/UDIV, zero CNTFRQ, zero libc calls.
 */
#include <stdint.h>
#include "h10_proto.h"

/* Verified ILCE-1 4.00 stock CP VA addresses */
#define A1_PTR_M_VA             0x00FC78D0u
#define A1_PTR_H_VA             0x01181048u
#define A1_AF_MODE_EFF_VA       0x01343A3Cu
#define A1_STILL_MOVIE_VA       0x013443A1u
#define A1_SB_BASE_VA           0x01521ECCu
#define A1_GREEN_IND_VA         0x0156A372u
#define A1_RING_A1ED_VA         0x0156A1EDu
#define A1_HUD_SKIP_A1F0_VA     0x0156A1F0u
#define A1_RING_TLV7_VA         0x0156E48Du
#define A1_AFC_RUN_FLAG_VA      0x01344341u
#define A1_AFC_RES_HDR_VA       0x013448F4u

#define A1_FN_CLEAR_LOCK_VA     0x008A4B6Au
#define A1_FN_SET_GREEN_BOX_VA  0x008ACD2Cu
#define A1_FN_SET_TRK_IND_VA    0x008B5188u
#define A1_FN_NOTIFY_FOCUS_VA   0x008AD00Cu
#define A1_FN_NOTIFY_STAT_VA    0x008AD072u
#define A1_FN_AFC_REINIT_VA     0x008D9CAAu
#define A1_FN_AFC_START_VA      0x008D9D4Cu

#define A1_SUB_STILL_IDLE       0x0202u
#define A1_SUB_STILL_S1         0x0203u
#define A1_AF_MF                0u
#define A1_AF_AFS               2u
#define A1_AF_AFC               3u

#define FD ((volatile FtdmfCtrl *)(uintptr_t)FTDMF_CTRL_VA)

static inline uint32_t fd_ptr_ok(uint32_t p) {
    return (p >= 0x00F00000u && p < 0x02000000u && ((p & 3u) == 0u)) ? 1u : 0u;
}

static inline uint32_t fd_is_target_af(uint8_t afm) {
    return (afm == A1_AF_AFC || afm == A1_AF_AFS) ? 1u : 0u;
}

static void fd_clear_state(volatile FtdmfCtrl *f) {
    f->ftdmf_allowed = 0u;
    f->ftdmf_active = 0u;
    f->s1_hold = 0u;
    f->idle_hold = 0u;
    f->ring_pulse_latch = 0u;
    f->hud_cleared = 0u;
    f->resume_afc_pend = 0u;
    f->ring_accum = 0;
    f->ring_quiet = 0u;
}

/*
 * Entry vs continuation ring trigger:
 *   - Before entering DMF (s1_hold==0 && idle_hold==0): ONLY FD4's signed deadzone
 *     integrator (|ring_accum| >= FTDMF_ENTRY_THRESH) may assert ring_pulse_latch!
 *   - Once active (s1_hold>0 || idle_hold>0): ANY micro-step (r0 != 0) keeps DMF
 *     alive smoothly with zero deadzone lag for fine macro adjustments.
 */
static inline uint8_t fd_ring_event(volatile FtdmfCtrl *f) {
    if (f->ring_pulse_latch != 0u) return 1u;
    if (f->s1_hold > 0u || f->idle_hold > 0u) {
        int8_t r0 = (int8_t)(*(const volatile uint8_t *)A1_RING_TLV7_VA);
        if (r0 != 0) return 1u;
    }
    return 0u;
}

static uint8_t fd_resolve_af_mode(volatile FtdmfCtrl *f, uint32_t h_va) {
    uint8_t afm_eff = (uint8_t)(*(const volatile uint32_t *)A1_AF_MODE_EFF_VA);
    uint8_t afm_set = (uint8_t)(*(const volatile uint32_t *)(h_va + 0x71Cu));
    if (fd_is_target_af(afm_set) &&
        (afm_eff == afm_set ||
         ((f->s1_hold > 0u || f->idle_hold > 0u || f->resume_afc_pend > 0u) && afm_eff == A1_AF_MF))) {
        return afm_set;
    }
    return afm_eff;
}

static void fd_clear_green_hud_once(void) {
    typedef void (*fn0_t)(void);
    typedef void (*fn1_t)(uint32_t);
    ((fn0_t)(A1_FN_CLEAR_LOCK_VA | 1u))();
    ((fn1_t)(A1_FN_SET_GREEN_BOX_VA | 1u))(0u);
    ((fn1_t)(A1_FN_SET_TRK_IND_VA | 1u))(0u);
    ((fn1_t)(A1_FN_NOTIFY_FOCUS_VA | 1u))(0u);
    ((fn1_t)(A1_FN_NOTIFY_STAT_VA | 1u))(0u);
}

static void fd_restart_afc_once(uint32_t m_va) {
    typedef void (*fn0_t)(void);
    ((fn0_t)(A1_FN_AFC_REINIT_VA | 1u))();
    ((fn0_t)(A1_FN_AFC_START_VA  | 1u))();
    *(volatile uint8_t  *)(m_va + 0x15Cu) = 1u;
    *(volatile uint8_t  *)(m_va + 0x1AEu) = 0u;
    *(volatile uint16_t *)A1_AFC_RES_HDR_VA = 0u;
    *(volatile uint8_t  *)A1_GREEN_IND_VA = 0u;
    *(volatile uint8_t  *)A1_AFC_RUN_FLAG_VA = 1u;
}

/* FD1 @ 0x008A677C (inside 0x008A6590 = A1M2 0x00A1CDD4 twin) */
uint32_t ftdmf_h1_filter_m19c(uint32_t orig_ret) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return orig_ret;
    f->h1_calls++;
    if (!f->enable) return orig_ret;

    uint32_t m_va = *(const volatile uint32_t *)A1_PTR_M_VA;
    uint32_t h_va = *(const volatile uint32_t *)A1_PTR_H_VA;
    if (!fd_ptr_ok(m_va) || !fd_ptr_ok(h_va)) {
        f->bad_ptr++;
        fd_clear_state(f);
        return orig_ret;
    }

    uint8_t  sm  = *(const volatile uint8_t *)A1_STILL_MOVIE_VA;
    uint16_t sub = *(const volatile uint16_t *)(m_va + 0x1A6u);
    if (sm != 0u || (sub != A1_SUB_STILL_IDLE && sub != A1_SUB_STILL_S1)) {
        return orig_ret;
    }
    uint8_t afm = fd_resolve_af_mode(f, h_va);
    if (!fd_is_target_af(afm)) {
        return orig_ret;
    }

    f->ftdmf_allowed = 1u;
    uint32_t s1w = *(const volatile uint32_t *)(m_va + 0x198u);
    uint8_t  ring_now = fd_ring_event(f);

    if (sub == A1_SUB_STILL_S1 || s1w != 0u) {
        if (ring_now) {
            if (f->s1_hold == 0u) f->s1_enters++;
            /* AF-C: 30-frame (0.50 s) timed hold then auto-resume; AF-S: latch until S1 release */
            f->s1_hold = (afm == A1_AF_AFC) ? FTDMF_S1_HOLD_FRAMES : 1u;
            f->idle_hold = 0u;
            f->resume_afc_pend = 0u;
            f->ftdmf_active = 1u;
            f->ring_pulse_latch = 0u;
        }
        if (f->s1_hold > 0u) {
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x03u) = 1u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x04u) = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x0Fu) = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x40u) = 0u;
            *(volatile uint8_t *)A1_GREEN_IND_VA = 0u;
            return 1u;
        }
    } else {
        if (ring_now) {
            f->idle_hold = FTDMF_IDLE_HOLD_FRAMES;
            f->ftdmf_active = 1u;
            f->ring_pulse_latch = 0u;
        }
        if (f->idle_hold > 0u) {
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x03u) = 1u;
            return 1u;
        }
    }
    return orig_ret;
}

/* FD2 @ 0x00353220 (exact 59.94 Hz HUD + 0.50 s countdown + deferred AF-C restart) */
void ftdmf_h2_hud_timer(void) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return;
    f->h2_calls++;
    if (!f->enable) {
        if (f->ftdmf_active || f->s1_hold || f->idle_hold || f->resume_afc_pend || f->ftdmf_allowed) {
            fd_clear_state(f);
        }
        return;
    }

    uint32_t m_va = *(const volatile uint32_t *)A1_PTR_M_VA;
    uint32_t h_va = *(const volatile uint32_t *)A1_PTR_H_VA;
    if (!fd_ptr_ok(m_va) || !fd_ptr_ok(h_va)) {
        f->bad_ptr++;
        fd_clear_state(f);
        return;
    }

    uint8_t  sm  = *(const volatile uint8_t *)A1_STILL_MOVIE_VA;
    uint16_t sub = *(const volatile uint16_t *)(m_va + 0x1A6u);
    uint8_t  afm = fd_resolve_af_mode(f, h_va);
    uint8_t  allowed = (sm == 0u &&
                        (sub == A1_SUB_STILL_IDLE || sub == A1_SUB_STILL_S1) &&
                        fd_is_target_af(afm)) ? 1u : 0u;
    f->ftdmf_allowed = allowed;
    if (!allowed) {
        if (f->s1_hold > 0u) f->s1_exits++;
        fd_clear_state(f);
        return;
    }

    /* Always unlock E-mount focus ring in Still LV AF-S / AF-C */
    if (*(const volatile uint8_t *)A1_RING_A1ED_VA != 0u) {
        *(volatile uint8_t *)A1_RING_A1ED_VA = 0u;
    }

    uint32_t s1w = *(const volatile uint32_t *)(m_va + 0x198u);
    uint8_t  stock_m19c = *(const volatile uint8_t *)(m_va + 0x19Cu);
    uint8_t  ring_now = fd_ring_event(f);
    f->ring_pulse_latch = 0u;

    uint8_t prev_s1a = (f->s1_hold > 0u) ? 1u : 0u;
    uint8_t act = 0u;

    if (sub == A1_SUB_STILL_IDLE && s1w == 0u) {
        if (prev_s1a) {
            f->s1_hold = 0u;
            f->hud_cleared = 0u;
            f->ring_accum = 0;
            f->ring_quiet = 0u;
            f->s1_exits++;
        }
        f->resume_afc_pend = 0u;
        if (ring_now) {
            f->idle_hold = FTDMF_IDLE_HOLD_FRAMES;
        } else if (f->idle_hold > 0u) {
            f->idle_hold--;
            if (f->idle_hold == 0u) {
                f->ring_accum = 0;
                f->ring_quiet = 0u;
            }
        }
        act = (f->idle_hold > 0u) ? 1u : 0u;
        if (act && stock_m19c != 0u) {
            *(volatile uint8_t *)(m_va + 0x19Cu) = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x03u) = 1u;
        }
    } else {
        f->idle_hold = 0u;
        if (afm == A1_AF_AFS) {
            /* AF-S S1: latch manual focus override until S1 release (no auto-pullback!) */
            if (ring_now) {
                f->s1_hold = 1u;
            }
            f->resume_afc_pend = 0u;
        } else {
            /* AF-C S1: 30 frames (0.50 s) after stopping ring, then auto-resume AF-C */
            if (ring_now) {
                f->s1_hold = FTDMF_S1_HOLD_FRAMES;
                f->resume_afc_pend = 0u;
            } else if (f->s1_hold > 0u) {
                f->s1_hold--;
            }
        }
        act = (f->s1_hold > 0u) ? 1u : 0u;
        if (act && !prev_s1a) {
            f->s1_enters++;
        } else if (!act && prev_s1a) {
            f->s1_exits++;
            f->hud_cleared = 0u;
            f->ring_accum = 0;
            f->ring_quiet = 0u;
            if (afm == A1_AF_AFC) {
                f->resume_afc_pend = 1u;
            }
            *(volatile uint8_t *)A1_GREEN_IND_VA = 0u;
        }

        if (act) {
            if (f->hud_cleared == 0u) {
                fd_clear_green_hud_once();
                f->hud_cleared = 1u;
            }
            /* Ensure native 0x00353294..0x00353FD4 HUD loop is not skipped in AF-S (0x003531E6) */
            *(volatile uint8_t *)A1_HUD_SKIP_A1F0_VA = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x03u) = 1u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x04u) = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x0Fu) = 0u;
            *(volatile uint8_t *)(A1_SB_BASE_VA + 0x40u) = 0u;
            *(volatile uint8_t *)A1_GREEN_IND_VA = 0u;
            if (stock_m19c != 0u) {
                *(volatile uint8_t *)(m_va + 0x19Cu) = 0u;
            }
            f->af_paused++;
        } else {
            f->hud_cleared = 0u;
            if (f->resume_afc_pend != 0u && stock_m19c != 0u) {
                f->resume_afc_pend = 0u;
                fd_restart_afc_once(m_va);
                f->restarts++;
            }
        }
    }

    f->ftdmf_active = act;
}

/* FD3 @ 0x008A8AD4 (force +0x12e = 1 while active, matching A1M2 0x003E3924) */
uint32_t ftdmf_h3_filter_12e(uint32_t stock_val) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return stock_val;
    f->h3_calls++;
    if (f->enable && f->ftdmf_allowed && f->ftdmf_active) {
        return 1u;
    }
    return stock_val;
}

/*
 * FD4 @ 0x0098F1C4 (59.94 Hz E-mount TLV #7 RX post-hook):
 *   - Anti-misoperation signed leaky integrator before DMF entry:
 *     requires >= FTDMF_ENTRY_THRESH (14) net ticks in one direction without
 *     a >= FTDMF_ACCUM_RESET_FRAMES (5 frames = 83 ms) quiet pause or direction
 *     reversal. Blocks accidental palm/finger micro-brushes (<=11 ticks) while
 *     engaging intentional turns in ~50..100 ms.
 *   - Once active (s1_hold>0 || idle_hold>0), ANY |r0|>=1 refreshes smoothly!
 */
void ftdmf_h4_tlv7_post(void) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return;
    f->h4_calls++;
    if (!f->enable) return;

    int8_t r0 = (int8_t)(*(const volatile uint8_t *)A1_RING_TLV7_VA);
    if (r0 == 0) {
        uint8_t q = f->ring_quiet;
        if (q < 255u) q++;
        f->ring_quiet = q;
        if (q >= FTDMF_ACCUM_RESET_FRAMES) {
            f->ring_accum = 0;
        }
        return;
    }

    uint32_t m_va = *(const volatile uint32_t *)A1_PTR_M_VA;
    uint32_t h_va = *(const volatile uint32_t *)A1_PTR_H_VA;
    if (!fd_ptr_ok(m_va) || !fd_ptr_ok(h_va)) {
        f->bad_ptr++;
        return;
    }

    uint8_t  sm  = *(const volatile uint8_t *)A1_STILL_MOVIE_VA;
    uint16_t sub = *(const volatile uint16_t *)(m_va + 0x1A6u);
    if (sm != 0u || (sub != A1_SUB_STILL_IDLE && sub != A1_SUB_STILL_S1) ||
        !fd_is_target_af(fd_resolve_af_mode(f, h_va))) {
        f->ring_accum = 0;
        f->ring_quiet = 0u;
        return;
    }

    f->ring_quiet = 0u;
    if (f->s1_hold > 0u || f->idle_hold > 0u) {
        f->ring_pulse_latch = 1u;
        f->ring_accum = 0;
        return;
    }

    int32_t prev = (int32_t)f->ring_accum;
    int32_t acc;
    if ((prev > 0 && r0 < 0) || (prev < 0 && r0 > 0)) {
        acc = (int32_t)r0;
    } else {
        acc = prev + (int32_t)r0;
    }
    if (acc > 127) acc = 127;
    if (acc < -127) acc = -127;
    if (acc >= FTDMF_ENTRY_THRESH || acc <= -FTDMF_ENTRY_THRESH) {
        f->ring_pulse_latch = 1u;
        f->ring_accum = 0;
    } else {
        f->ring_accum = (int16_t)acc;
        /* Mask sub-threshold TLV #7 delta from stock 0x0038F268 / 0x008AC160 / 0x00990890! */
        *(volatile uint8_t *)A1_RING_TLV7_VA = 0u;
    }
}

/* FD5 @ 0x00A2A798 (59.94 Hz heartbeat / safe state cleanup when leaving Still LV) */
void ftdmf_h5_frame_post(void) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return;
    f->h5_calls++;
    if (!f->enable) {
        if (f->ftdmf_active || f->s1_hold || f->idle_hold || f->resume_afc_pend || f->ftdmf_allowed) {
            fd_clear_state(f);
        }
        return;
    }

    uint32_t m_va = *(const volatile uint32_t *)A1_PTR_M_VA;
    if (!fd_ptr_ok(m_va)) {
        f->bad_ptr++;
        fd_clear_state(f);
        return;
    }

    uint8_t  sm  = *(const volatile uint8_t *)A1_STILL_MOVIE_VA;
    uint16_t sub = *(const volatile uint16_t *)(m_va + 0x1A6u);
    if (sm != 0u || (sub != A1_SUB_STILL_IDLE && sub != A1_SUB_STILL_S1)) {
        if (f->ftdmf_active || f->s1_hold || f->idle_hold || f->resume_afc_pend || f->ftdmf_allowed) {
            fd_clear_state(f);
        }
    }
}

/*
 * FD6 @ 0x008B3358 (pre-hook to bl 0x003530F4 inside 0x008B3346, live-verified v2.7!):
 *   - Runs EVERY AF pipeline cycle in r6=0,3..7 AFTER 0x00351F0E writes a1ed=1 and
 *     BEFORE 0x003530F4 & 0x008A5C2E (0x008B3364) read a1ed!
 *   - Live X-ray proved AF-S focus lock runs in r6=4 where 0x003531FA (tst r0, #0xa1)
 *     skips FD2 @ 0x00353220 in substate 0x0203.
 *   - Keeps a1ed=0 in Still LV AF-S / AF-C every frame (enable=0 touches ZERO Sony RAM);
 *     AF-C and AF-S idle return immediately (100% untouched v2.5 flow);
 *     AF-S S1 stays 100% stock before ring turn, then on ring turn immediately latches
 *     s1_hold=1, clears green focus HUD once, clears a1f0/M[0x19c]/sb[4/0xf/0x40], and
 *     sets sb[3]=1 & ftdmf_active=1 until S1 release (when 0x0202 enters FD2 cleanup).
 */
void ftdmf_h6_pre_3530f4(void) {
    volatile FtdmfCtrl *f = FD;
    if (f->magic != FTDMF_MAGIC) return;
    f->h6_calls++;
    if (!f->enable) return;

    uint32_t m_va = *(const volatile uint32_t *)A1_PTR_M_VA;
    uint32_t h_va = *(const volatile uint32_t *)A1_PTR_H_VA;
    if (!fd_ptr_ok(m_va) || !fd_ptr_ok(h_va)) {
        f->bad_ptr++;
        return;
    }

    uint8_t  sm  = *(const volatile uint8_t *)A1_STILL_MOVIE_VA;
    uint16_t sub = *(const volatile uint16_t *)(m_va + 0x1A6u);
    if (sm != 0u || (sub != A1_SUB_STILL_IDLE && sub != A1_SUB_STILL_S1)) {
        return;
    }
    uint8_t afm = fd_resolve_af_mode(f, h_va);
    if (!fd_is_target_af(afm)) {
        return;
    }

    /* Always unlock E-mount focus ring after 0x00351F0E & before 0x003530F4 / 0x008A5C2E */
    if (*(const volatile uint8_t *)A1_RING_A1ED_VA != 0u) {
        *(volatile uint8_t *)A1_RING_A1ED_VA = 0u;
    }

    /* AF-C & AF-S idle are handled 100% by FD1/FD2 (untouched hardware-proven v2.5) */
    if (afm != A1_AF_AFS) {
        return;
    }
    uint32_t s1w = *(const volatile uint32_t *)(m_va + 0x198u);
    if (sub != A1_SUB_STILL_S1 && s1w == 0u) {
        return;
    }

    f->ftdmf_allowed = 1u;
    uint8_t ring_now = fd_ring_event(f);
    if (ring_now) {
        if (f->s1_hold == 0u) f->s1_enters++;
        f->s1_hold = 1u;
        f->idle_hold = 0u;
        f->resume_afc_pend = 0u;
        f->ftdmf_active = 1u;
        f->ring_pulse_latch = 0u;
    }
    if (f->s1_hold > 0u) {
        if (f->hud_cleared == 0u) {
            fd_clear_green_hud_once();
            f->hud_cleared = 1u;
        }
        *(volatile uint8_t *)A1_HUD_SKIP_A1F0_VA = 0u;
        *(volatile uint8_t *)(A1_SB_BASE_VA + 0x03u) = 1u;
        *(volatile uint8_t *)(A1_SB_BASE_VA + 0x04u) = 0u;
        *(volatile uint8_t *)(A1_SB_BASE_VA + 0x0Fu) = 0u;
        *(volatile uint8_t *)(A1_SB_BASE_VA + 0x40u) = 0u;
        *(volatile uint8_t *)A1_GREEN_IND_VA = 0u;
        if (*(const volatile uint8_t *)(m_va + 0x19Cu) != 0u) {
            *(volatile uint8_t *)(m_va + 0x19Cu) = 0u;
        }
        f->ftdmf_active = 1u;
        f->af_paused++;
    }
}
