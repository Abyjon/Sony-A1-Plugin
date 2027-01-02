#ifndef A1_UNIFIED_PTP_TURBO_H
#define A1_UNIFIED_PTP_TURBO_H

#include "unified_shared.h"

#ifndef ENABLE_PTP_TURBO
#define ENABLE_PTP_TURBO 1
#endif

/*
 * ILCE-1 (gen-1) official 4.00 — Pure-RAM PC Remote USB 3.2 PTP Custom Opcode Bridge
 *
 * Hooks libInfraRemote.so .got.plt slots (outside GNU_RELRO, rw-p):
 *   - 0x154420: _ZN21MrpwOperationsManager3GetEv      (RVA 0x0e6540)
 *   - 0x1531d8: _ZN17MtpRemotePcWorker17UnregisterPtpInfoEv (RVA 0x0aa224)
 *
 * Exposes two vendor PTP opcodes alongside stock Sony PC Remote:
 *   - 0x92F0 (MYA1_GET_HMONI, TX Cam->Host): 64 B MyA1FrameHdr + optional L1/L0 UYVY via sen_dma
 *   - 0x92F1 (MYA1_SET_AF,    RX Host->Cam): 64 B MyA1AfProposal -> CP Page 1 P1S3Proposal
 *
 * Zero flash writes, zero impact on stock PTP/MTP/MSC, clean teardown on unplug/suspend/exit.
 */

#define MYA1_PTP_OP_GET_HMONI  0x92F0u
#define MYA1_PTP_OP_SET_AF     0x92F1u

#define MYA1_FRAME_MAGIC       0x5431414Du /* "MA1T" */
#define MYA1_AF_MAGIC          0x4131414Du /* "MA1A" */
#define MYA1_PROTO_VERSION     1u

/* MyA1FrameHdr.status_flags */
#define MYA1_SF_DMA_READY      (1u << 0)
#define MYA1_SF_CP_P1_READY    (1u << 1)
#define MYA1_SF_FRAME_OK       (1u << 2)
#define MYA1_SF_IS_MOVIE       (1u << 3)
#define MYA1_SF_RT_AREA_MODE   (1u << 4)
#define MYA1_SF_RT_ACTIVE      (1u << 5)
#define MYA1_SF_AF_IN_FOCUS    (1u << 6)
#define MYA1_SF_S1_OR_S2       (1u << 7)
#define MYA1_SF_DUP            (1u << 8) /* No new H_MONI seq yet; 64 B header-only reply */
#define MYA1_SF_H10_ARMED      (1u << 9) /* H10 STAPLE re-anchor/rescue currently armed on CP */

/* MyA1 0x92F0 params[0] flags (low 8 bits = mode 0/1/2) */
#define MYA1_GET_FL_SKIP_DUP   0x0100u

/* MyA1AfProposal.flags */
#define MYA1_AF_FL_ACTIVE      (1u << 0)
#define MYA1_AF_FL_OVERRIDE    (1u << 1)
#define MYA1_AF_FL_ALLOW_RT    (1u << 2)
#define MYA1_AF_FL_ALLOW_WIDE  (1u << 3)

typedef struct __attribute__((packed,aligned(4))) {
    u32 magic;         /* +00: MYA1_FRAME_MAGIC ("MA1T") */
    u16 version;       /* +04: MYA1_PROTO_VERSION (1) */
    u16 mode;          /* +06: 0=probe, 1=L1 UYVY, 2=L0 UYVY */
    u32 status_flags;  /* +08: MYA1_SF_* */
    u32 moni_seq;      /* +12: P1S3Header.latest.seq */
    u64 capture_tick;  /* +16: P1S3Header.latest.capture_tick (2 MHz CNTPCT) */
    u16 width;         /* +24: pixel width (320 or 640) */
    u16 height;        /* +26: pixel height (213 or 426; or 180/360) */
    u16 stride;        /* +28: row stride in pixels (bytes_per_row = stride * 2) */
    u16 pixfmt;        /* +30: 1=UYVY */
    u32 data_bytes;    /* +32: pixel payload bytes following this 64 B header */
    u32 rt_gen;        /* +36: P1S3Header.rt.cp_generation */
    u32 rt_stock_id;   /* +40: P1S3Header.rt.rt_stock_id */
    u16 rt_raw_x;      /* +44: P1S3Header.rt.raw_x */
    u16 rt_raw_y;      /* +46: P1S3Header.rt.raw_y */
    u16 rt_raw_w;      /* +48: P1S3Header.rt.raw_w */
    u16 rt_raw_h;      /* +50: P1S3Header.rt.raw_h */
    u16 af_r2_inj;     /* +52: P1S3Header.af_r2_injected & 0xFFFF */
    u16 af_hu_inj;     /* +54: P1S3Header.af_hu_injected & 0xFFFF */
    u16 rt_af_inj;     /* +56: P1S3Header.rt.rt_af_applied & 0xFFFF */
    u16 focus_info;    /* +58: low8=prop_subj, high8=focus_dial */
    u32 cam_orient;    /* +60: camera orientation 0..3 */
} MyA1FrameHdr; /* exact 64 B */

typedef struct __attribute__((packed,aligned(4))) {
    u32 magic;         /* +00: MYA1_AF_MAGIC ("MA1A") */
    u16 version;       /* +04: MYA1_PROTO_VERSION (1) */
    u16 flags;         /* +06: MYA1_AF_FL_* */
    u32 moni_seq;      /* +08: source H_MONI seq from 0x92F0 */
    u64 capture_tick;  /* +12: source 2 MHz CNTPCT from 0x92F0 */
    u16 x0;            /* +20: L0 box left */
    u16 y0;            /* +22: L0 box top */
    u16 x1;            /* +24: L0 box right */
    u16 y1;            /* +26: L0 box bottom */
    u16 cx;            /* +28: L0 center X */
    u16 cy;            /* +30: L0 center Y */
    u16 score;         /* +32: 0..1000 */
    u16 af_kind;       /* +34: 1=L0_EYE, 2=HEAD, 3=BODY */
    u16 class_id;      /* +36: 1=BIRD..7=HUMAN */
    int8_t step_x;     /* +38: L0 px per 1/120 s (-14..+14) */
    int8_t step_y;     /* +39: L0 px per 1/120 s (-14..+14) */
    u16 ref_l0_w;      /* +40: 640 */
    u16 ref_l0_h;      /* +42: 426 (or 360) */
    u16 ref_l1_w;      /* +44: 320 */
    u16 ref_l1_h;      /* +46: 213 (or 180) */
    u32 rt_gen;        /* +48: echoed rt_gen */
    u32 rt_stock_id;   /* +52: echoed rt_stock_id */
    u32 track_id;      /* +56: nonzero phone track ID */
    u32 reserved;      /* +60: 0 */
} MyA1AfProposal; /* exact 64 B */

typedef char mya1_chk_fhdr[sizeof(MyA1FrameHdr) == 64u ? 1 : -1];
typedef char mya1_chk_afp[sizeof(MyA1AfProposal) == 64u ? 1 : -1];

#if ENABLE_PTP_TURBO
int  uptp_init(void);
void uptp_poll(void);
void uptp_service_async_af(void);
void uptp_on_suspend(void);
void uptp_on_resume(void);
void uptp_shutdown(void);
int  uptp_is_pc_remote_active(void);
int  uptp_is_turbo_client_active(u64 now_ns);
u32  uptp_get_enabled(void);
void uptp_set_enabled(u32 on);
void uptp_pref_idle(u64 now_ns);
#else
static inline int  uptp_init(void) { return 0; }
static inline void uptp_poll(void) {}
static inline void uptp_service_async_af(void) {}
static inline void uptp_on_suspend(void) {}
static inline void uptp_on_resume(void) {}
static inline void uptp_shutdown(void) {}
static inline int  uptp_is_pc_remote_active(void) { return 0; }
static inline int  uptp_is_turbo_client_active(u64 now_ns) { (void)now_ns; return 0; }
static inline u32  uptp_get_enabled(void) { return 0u; }
static inline void uptp_set_enabled(u32 on) { (void)on; }
static inline void uptp_pref_idle(u64 now_ns) { (void)now_ns; }
#endif

/* Provided by unified_ai.c (thread-safe shared CP Page 1/2 proposal writers) */
#if ENABLE_PTP_TURBO
int  uai_turbo_publish_proposal(u32 flags, u32 moni_seq, u64 cap_tick, u32 class_id,
                                u16 af_kind, u16 af_score,
                                u16 x0, u16 y0, u16 x1, u16 y1, u16 cx, u16 cy,
                                u16 ref_l1_w, u16 ref_l1_h, u16 ref_l0_w, u16 ref_l0_h,
                                int8_t step_x, int8_t step_y,
                                u32 rt_gen, u32 rt_native_id, u32 rt_subject, int clear_only);
void uai_turbo_get_cam_diag(u32 *out_cp_ready, u32 *out_af_in_focus, u32 *out_s1_s2,
                            u32 *out_focus_info, u32 *out_orient);
int  uai_turbo_h10_step(u32 rt_area_mode, u32 rt_active, u32 cp_generation,
                        u16 raw_x, u16 raw_y, u64 cap_tick,
                        u16 cx, u16 cy, u16 x0, u16 y0, u16 x1, u16 y1,
                        u16 ref_w, u16 ref_h, int override_stock,
                        int allow_revive, int disarm_only);
int  uai_turbo_h10_is_armed(void);
#endif

#endif /* A1_UNIFIED_PTP_TURBO_H */
