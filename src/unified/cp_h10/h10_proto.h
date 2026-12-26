#ifndef H10_PROTO_H
#define H10_PROTO_H

#include <stdint.h>

/*
 * ILCE-1 (gen-1) official 4.00 — H10 Native STAPLE Synchronous Re-Anchor ABI
 *
 * CP BOOT_GAP Page 2 placement (zero overlap with Page 0 PreCap & Page 1 AI H1..H9):
 *   - Code Page 2 : CP VA 0x00113000..0x00113FFF (L2 PTE 0x015E004C: 0x0011341F -> 0x0011363E RX)
 *   - Shared Ctrl : CP VA 0x00112C40..0x00112CBF (128 B inside existing RW AI data page 0x00112000)
 *   - Hook Site   : CP VA 0x0073F5C8 (u32 orig = 0xAF03B5F0: push {r4,r5,r6,r7,lr}; add r7,sp,#12)
 */

#define H10_MAGIC               0x30314852u /* "RH10" */
#define H10_CODE_VA             0x00113000u
#define H10_CODE_SIZE           4096u
#define H10_L2_PTE_VA           0x015E004Cu
#define H10_L2_PTE_STOCK        0x0011341Fu
#define H10_L2_PTE_EXEC         0x0011363Eu
#define H10_CTRL_VA             0x00112C40u
#define H10_SITE_VA             0x0073F5C8u
#define H10_SITE_ORIG_U32       0xAF03B5F0u

/* Default cooldown: 200 ms @ 2 MHz CNTPCT (live RT755 proved sa_busy=0 with 19/19 submits) */
#define H10_DEFAULT_COOLDOWN_TICKS  400000ull
/* Max age of an AP re-anchor request: 150 ms @ 2 MHz CNTPCT */
#define H10_MAX_REQ_AGE_TICKS       300000ull

/* Control flags (AP -> CP) */
#define H10_CF_ENABLE           (1u << 0) /* Master enable for H10 re-anchor */
#define H10_CF_OVERRIDE_STOCK   (1u << 1) /* Allow cross-class override when manual subject != stock */
#define H10_CF_RESCUE_LOST      (1u << 2) /* Allow rescuing STAPLE from S1_CUSTOM_NOT_TRACKING (trk_exec==4) */
#define H10_CF_REVIVE_DROPPED   (1u << 3) /* Allow reviving STAPLE when 0x0072619C cleared D+0x379=0 during active S1 RT */

/* Skip / diagnostic reason indices */
enum {
    H10_R_NONE = 0,
    H10_R_DISABLED = 1,
    H10_R_INACTIVE = 2,
    H10_R_BAD_PTR = 3,
    H10_R_SLAVE = 4,
    H10_R_INIT_TOUCH = 5,
    H10_R_NATIVE_ARMED = 6,
    H10_R_NATIVE_FACE = 7,
    H10_R_STATE_NOT_READY = 8,
    H10_R_EYE_BUSY = 9,
    H10_R_GEN_MISMATCH = 10,
    H10_R_STALE = 11,
    H10_R_BAD_BOX = 12,
    H10_R_IN_BOX = 13,
    H10_R_COOLDOWN = 14,
    H10_R_SA_BUSY = 15,
    H10_R_SUBMITTED = 16,
    H10_R_RESCUED = 17,
    H10_R_REVIVED = 18,
    H10_R_FTDMF_ACTIVE = 19
};

/*
 * ILCE-1 (gen-1) official 4.00 — Full-Time DMF Engine ABI (live-verified v2.5)
 * Shares CP Page 2 (0x00113000..0x00113FFF) with H10 and places its 64 B control
 * block at CP VA 0x00112CC0 inside the existing RW AI data page (0x00112000..0x00112FFF).
 * Zero extra L2 PTE; zero overlap with Page 0/1/3 or H10Ctrl (0x00112C40..0x00112CBF).
 */
#define FTDMF_MAGIC             0x46444D46u /* "FDMF" */
#define FTDMF_CTRL_VA           0x00112CC0u /* 64 B: 0x00112CC0..0x00112CFF */
#define FTDMF_S1_HOLD_FRAMES    30u         /* 30 frames @ 59.94 Hz = 0.50 s auto-resume */
#define FTDMF_IDLE_HOLD_FRAMES  15u         /* 15 frames @ 59.94 Hz = 0.25 s idle tail */
#define FTDMF_ENTRY_THRESH      30          /* Signed cumulative TLV #7 ticks (~15 deg) to enter DMF */
#define FTDMF_ACCUM_RESET_FRAMES 6u         /* 6 consecutive r0==0 frames (~100 ms) resets entry accumulator */

/* 6 exact 4-byte-aligned Thumb-2 BL hook sites on CP Core 2 (ILCE-1 4.00) */
#define FTDMF_H1_SITE_VA        0x008A677Cu /* bl 0x0095AB62 inside 0x008A6590 */
#define FTDMF_H1_ORIG_U32       0xF9F1F0B4u
#define FTDMF_H2_SITE_VA        0x00353220u /* bl 0x008A9714 inside 0x003530F4 */
#define FTDMF_H2_ORIG_U32       0xF278F156u
#define FTDMF_H3_SITE_VA        0x008A8AD4u /* bl 0x00948164 (set_12e) */
#define FTDMF_H3_ORIG_U32       0xFB46F09Fu
#define FTDMF_H4_SITE_VA        0x0098F1C4u /* bl 0x0098665C (E-mount TLV #7 RX) */
#define FTDMF_H4_ORIG_U32       0xFA4AF7F7u
#define FTDMF_H5_SITE_VA        0x00A2A798u /* bl 0x009B370E (59.94 Hz heartbeat) */
#define FTDMF_H5_ORIG_U32       0xFFB9F788u
#define FTDMF_H6_SITE_VA        0x008B3358u /* bl 0x003530F4 inside 0x008B3346 (r6=0,3..7 incl. AF-S focus lock) */
#define FTDMF_H6_ORIG_U32       0xF6CCF69Fu

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t          magic;            /* +0:  FTDMF_MAGIC ("FDMF") */
    volatile uint32_t enable;           /* +4:  AP -> CP: 0=OFF (stock passthrough), 1=ON */
    volatile uint8_t  ftdmf_allowed;    /* +8:  1 in still LV AF-S / AF-C */
    volatile uint8_t  ftdmf_active;     /* +9:  1 while focus ring manual override active (H10 yields!) */
    volatile uint8_t  s1_hold;          /* +10: AF-C: 30->0 (0.50 s); AF-S: latched 1 until S1 release */
    volatile uint8_t  idle_hold;        /* +11: 15 -> 0 @ 59.94 Hz (0.25 s) */
    volatile uint8_t  ring_pulse_latch; /* +12: latched by FD4 on non-zero TLV #7 r0 */
    volatile uint8_t  hud_cleared;      /* +13: 1 if unfocused HUD clear already sent for this hold */
    volatile uint8_t  resume_afc_pend;  /* +14: 1 on s1_hold 1->0 -> run 0x008D9CAA+0x008D9D4C once M[0x19c]==1 */
    uint8_t           pad0;             /* +15 */
    volatile uint32_t h1_calls;         /* +16 */
    volatile uint32_t h2_calls;         /* +20 */
    volatile uint32_t h3_calls;         /* +24 */
    volatile uint32_t h4_calls;         /* +28 */
    volatile uint32_t h5_calls;         /* +32 */
    volatile uint32_t s1_enters;        /* +36 */
    volatile uint32_t s1_exits;         /* +40 */
    volatile uint32_t af_paused;        /* +44 */
    volatile uint32_t restarts;         /* +48: 0x008D9CAA + 0x008D9D4C auto-resume fires */
    volatile uint32_t bad_ptr;          /* +52 */
    volatile uint32_t h6_calls;         /* +56: FD6 @ 0x008B3358 calls */
    volatile int16_t  ring_accum;       /* +60: signed cumulative entry ticks (anti-misoperation deadzone) */
    volatile uint8_t  ring_quiet;       /* +62: consecutive r0==0 frames @ 59.94 Hz */
    uint8_t           pad1;             /* +63 */
} FtdmfCtrl;

typedef char ftdmf_chk_ctrl[sizeof(FtdmfCtrl) == 64u ? 1 : -1];

/*
 * 128-byte aligned AP <-> CP control + telemetry block (lives at CP VA 0x00112C40).
 * AP writes ONLY bytes 0..47 sequentially (req_seq first, req_seq_commit last);
 * CP reads req_seq_commit first and req_seq last (seqlock) and writes ONLY bytes 48..127.
 */
typedef struct __attribute__((packed, aligned(4))) {
    /* AP -> CP request (0..47 B) */
    uint32_t magic;              /* +0:  H10_MAGIC */
    uint32_t flags;              /* +4:  H10_CF_* */
    uint32_t req_seq;            /* +8:  monotonic request counter (0 = no request) */
    uint32_t cp_generation;      /* +12: must match active RT cp_generation */
    uint64_t req_tick;           /* +16: 2 MHz CNTPCT capture timestamp of AI detection */
    uint32_t cooldown_ticks;     /* +24: min 2 MHz ticks between submitted TRAINs (0 -> 400,000 = 200 ms) */
    uint16_t target_cx;          /* +28: desired STAPLE anchor center X (640x426 pyramid coords) */
    uint16_t target_cy;          /* +30: desired STAPLE anchor center Y (640x426 pyramid coords) */
    uint16_t box_x0;             /* +32: confirmed AI box x0 (for drift check) */
    uint16_t box_y0;             /* +34: confirmed AI box y0 */
    uint16_t box_x1;             /* +36: confirmed AI box x1 */
    uint16_t box_y1;             /* +38: confirmed AI box y1 */
    uint16_t ref_w;              /* +40: expected L0 pyramid width (640) */
    uint16_t ref_h;              /* +42: expected L0 pyramid height (426) */
    uint32_t req_seq_commit;     /* +44: must equal req_seq (seqlock anti-tear) */

    /* CP -> AP telemetry & internal state (48..127 B) */
    uint64_t last_submit_tick;   /* +48: 2 MHz CNTPCT of last submitted SA TRAIN */
    uint32_t last_submit_gen;    /* +56: cp_generation of last submitted SA TRAIN */
    uint32_t calls;              /* +60: total H10 entries */
    uint32_t submitted;          /* +64: actual SA TRAIN jobs submitted ([S+0x1800]==1) */
    uint32_t sa_busy;            /* +68: armed but 0x00290060(0x80) busy ([S+0x1800]==0) */
    uint32_t yield_native;       /* +72: yielded to native touch/face/reanchor/eye */
    uint32_t skip_in_box;        /* +76: suppressed because STAPLE already inside AI box */
    uint32_t skip_cooldown;      /* +80: suppressed by cooldown timer */
    uint32_t skip_other;         /* +84: disabled/inactive/stale/slave/state/bounds */
    uint32_t last_reason;        /* +88: last H10_R_* code */
    uint16_t last_written_xh;    /* +92: last written half-res X ([S+0x14d8]) */
    uint16_t last_written_yh;    /* +94: last written half-res Y ([S+0x14da]) */
    uint32_t last_mode_flags;    /* +96: bit0=is_train, bit1=is_master, bit8..15=D+0x50(type) */
    uint32_t last_d_state_pre;   /* +100: [S+0x14c8] before orig_0x0073F5C8 */
    uint32_t last_d_state_post;  /* +104: [S+0x14c8] after orig_0x0073F5C8 */
    uint32_t reason_mask;        /* +108: bitmask of all H10_R_* ever hit */
    uint32_t last_active_reason; /* +112: last non-DISABLED H10_R_* code */
    uint32_t last_l0_wh;         /* +116: (l0_w << 16) | l0_h observed in D+0x08/0x0a */
    uint32_t last_raw_xy;        /* +120: (raw_x << 16) | raw_y observed at eval */
    uint32_t pad[1];             /* +124..127 */
} H10Ctrl;

/* Compact 80-byte status snapshot packed into P1S3Header.pad_tail[0..79] (+944..+1023) */
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;              /* +0  (+944): H10_MAGIC ("RH10") */
    uint32_t status_flags;       /* +4  (+948): b0=inst, b1=l2_rest, b2=hook_rest, b3=code_zero, b8..15=err, b16..31=ap_reqs */
    uint32_t calls;              /* +8  (+952) */
    uint32_t submitted;          /* +12 (+956) */
    uint32_t sa_busy;            /* +16 (+960) */
    uint32_t yield_native;       /* +20 (+964) */
    uint32_t skip_in_box;        /* +24 (+968) */
    uint32_t skip_cooldown;      /* +28 (+972) */
    uint32_t skip_other;         /* +32 (+976) */
    uint32_t last_reason;        /* +36 (+980) */
    uint16_t last_written_xh;    /* +40 (+984) */
    uint16_t last_written_yh;    /* +42 (+986) */
    uint32_t last_mode_flags;    /* +44 (+988) */
    uint32_t last_d_state_pre;   /* +48 (+992) */
    uint32_t last_d_state_post;  /* +52 (+996) */
    uint32_t last_submit_gen;    /* +56 (+1000) */
    uint32_t ap_disarms;         /* +60 (+1004) */
    uint32_t reason_mask;        /* +64 (+1008) */
    uint32_t last_active_reason; /* +68 (+1012) */
    uint32_t last_l0_wh;         /* +72 (+1016) */
    uint32_t last_raw_xy;        /* +76 (+1020) */
} H10StatusTail;

typedef char h10_chk_ctrl[sizeof(H10Ctrl) == 128u ? 1 : -1];
typedef char h10_chk_tail[sizeof(H10StatusTail) == 80u ? 1 : -1];

#endif /* H10_PROTO_H */
