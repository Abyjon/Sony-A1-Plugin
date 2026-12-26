#ifndef P1_STEP3_ABI_H
#define P1_STEP3_ABI_H

#include <stdint.h>

/*
 * ILCE-1 (gen-1) official 4.00 — Track A-v9 (Active AF + 12 Hz Fast Mode + 9-Hook CP RT Tracking)
 * Shared CP <-> AP Pure-RAM ABI.
 *
 * CP BOOT_GAP layout (same proven single 4 KiB code + single 4 KiB data pages, ZERO extra L2 PTE):
 *   CP VA 0x0010B000..0x0010BFFF : AI Thumb-2 code
 *   CP VA 0x00112000..0x001123FF : P1S3Header, unchanged telemetry
 *   CP VA 0x00112400..0x001124FF : two 128 B proposal slots
 *   CP VA 0x00112500..0x0011267F : two 192 B virtual Ring2 slots
 *   CP VA 0x00112680..0x00112BDF : two 688 B virtual Human slots
 *   CP VA 0x00112C00..0x00112C03 : aligned commit word, zero invalid
 */

#define P1S3_MAGIC              0x33533150u /* "P1S3" */
#define P1S3_STATUS_MAGIC       0x53333150u /* "P13S" */
#define P1S3_VERSION            1u
#define P1S3_RT_SEAL            0x39545250u /* "PRT9" */

#define P1S3_CODE_VA            0x0010B000u
#define P1S3_HDR_VA             0x00112000u
#define P1S3_PROP_VA            0x00112400u
#define P1S3_PUB_VA             0x00112C00u
#define P1S3_VIRT_R2_VA         0x00112500u
#define P1S3_VIRT_HU_VA         0x00112680u

#define P1S3_HDR_SIZE           1024u
#define P1S3_PROP_SIZE          128u
#define P1S3_STATUS_HDR_SIZE    1024u

/* Ring2 (Bird/Animal) and HumanRing exact ILCE-1 4.00 layouts */
#define P1S3_RING2_BASE_VA      0x01347F40u
#define P1S3_RING2_STRIDE       0xBCu
#define P1S3_RING2_IDX_OFF      0x5E4u

#define P1S3_HUMAN_BASE_VA      0x01348A00u
#define P1S3_HUMAN_STRIDE       0x2A4u
#define P1S3_HUMAN_IDX_OFF      0x1524u

#define P1S3_SEC_EYE_IDX_VA     0x012EBED4u
#define P1S3_SEC_EYE_BASE_VA    0x012EBEE0u

/* RT only: 6 monitor intervals (12 steady), hard cap 100 ms. */
#define P1S3_HIST_SLOTS         8u
/* Native counter 2 MHz. Wide only, 250 ms at up to 120 monitor ticks/s. */
#define P1S3_WIDE_FRAMES 30u
#define P1S3_WIDE_TICKS 500000ull
#define P1S3_MAX_FRAME_AGE      6u
#define P1S3_MAX_TICK_AGE       200000ull   /* 100 ms @ live 2 MHz CNTPCT */

/* Target priority kinds (universal across all 7 classes, model-agnostic) */
#define P1S3_TGT_NONE           0u
#define P1S3_TGT_L0_EYE         1u /* Stage-2 L0 local high-res refined eye */
#define P1S3_TGT_HEAD           2u /* Stage-1 head / nose / cockpit / front */
#define P1S3_TGT_BODY           3u /* Stage-1 body / whole subject fallback */

/* Unified subject class IDs (matches A1MOD1/A1MOD2) */
#define P1S3_CLS_NONE           0u
#define P1S3_CLS_BIRD           1u
#define P1S3_CLS_ANIMAL         2u
#define P1S3_CLS_INSECT         3u
#define P1S3_CLS_PLANE          4u
#define P1S3_CLS_CAR            5u
#define P1S3_CLS_TRAIN          6u
#define P1S3_CLS_HUMAN          7u

/* Proposal control flags */
#define P1S3_PF_GUIDE_EN        (1u << 0) /* Allow H2 (0x0074AAC4) eye search window redirect */
#define P1S3_PF_AF_EN           (1u << 1) /* Allow H3-H6 virtual shadow-slot active AF drive */
#define P1S3_PF_RING_BIRD_ANIM  (1u << 2) /* Target Ring2 (Bird/Animal/Custom) */
#define P1S3_PF_RING_HUMAN      (1u << 3) /* Target HumanRing (Human/Custom) */
#define P1S3_PF_SUPPRESS_STOCK  (1u << 4) /* Reserved legacy bit, ignored by all stock priority checks */
#define P1S3_PF_OVERRIDE_STOCK (1u << 10) /* confirmed manual cross-class observation only */
#define P1S3_PF_OBSERVED (1u << 9) /* Reserved legacy wide hint */
#define P1S3_PF_PAIR_X (1u << 8) /* AP verified native point inside body, same-ticket H9 skew only */
#define P1S3_PF_NATIVE_BODY (1u << 7) /* retired, never keep stock geometry under AI presentation */
#define P1S3_PF_STEADY         (1u << 6) /* Stable large target only, 12 RT. Never refresh the capture timestamp. */
#define P1S3_PF_RT              (1u << 5) /* Allow H8/H9 Real-Time Tracking output correction */

/* Resident AP state machine */
#define P1S3_ST_BOOTING         0u
#define P1S3_ST_READY_WAIT_USB  1u
#define P1S3_ST_RUNNING         2u
#define P1S3_ST_STOPPING        3u
#define P1S3_ST_EXITED_STOCK    4u
#define P1S3_ST_ERROR           5u

typedef struct __attribute__((packed,aligned(4))) {
    uint32_t seq;
    uint32_t is_movie;
    uint64_t capture_tick;
    uint64_t l0_phys;
    uint64_t l1_phys;
    uint16_t l0_w;
    uint16_t l0_h;
    uint16_t l0_stride;
    uint16_t l1_w;
    uint16_t l1_h;
    uint16_t l1_stride;
    uint16_t pad0;
    uint16_t pad1;
} P1S3HistSlot; /* 48 B */

typedef struct __attribute__((packed,aligned(4))) {
    uint32_t valid;
    uint32_t eye_clear;      /* 1 iff real Bird/Animal Ring2 AND secondary 0x012ebed4 are BOTH clear */
    uint32_t human_clear;    /* 1 iff real HumanRing is clear */
    uint32_t ring2_valid;
    uint32_t sec_eye_valid;
    uint32_t human_valid;
    int32_t  eye_rect[4];    /* Real stock bird/animal eye rect [x0,y0,x1,y1] */
    int32_t  human_rect[4];  /* Real stock human face/eye rect [x0,y0,x1,y1] */
    uint32_t r2_idx;
    uint32_t hu_idx;
} P1S3StockState; /* 64 B */

/* Track A-v9 CP Real-Time Tracking live snapshot & counters (+664..+711 in P1S3Header, 48 B) */
typedef struct __attribute__((packed,aligned(4))) {
    uint32_t cp_generation;  /* +664: nonzero moni_seq when RT S1 active, 0 when inactive */
    uint32_t af_ticket;      /* +668: H8 -> H9 paired seq_guard ticket */
    uint32_t af_local_id;    /* +672: CP-local object id bound by H8 */
    uint32_t rt_area_mode;   /* +676: 1 iff MASTER+0x818 == 1 (Tracking Focus Area selected) */
    uint32_t rt_active;      /* +680: 1 iff full CP RT active (MASTER+MODE, S1, Q+MODE, V+06==1) */
    uint32_t rt_stock_id;    /* +684: CP-local object id from stock O/X slot */
    uint16_t raw_x;          /* +688: stock tracker box center X (0..639) */
    uint16_t raw_y;          /* +690: stock tracker box center Y (0..425) */
    uint16_t raw_w;          /* +692: stock tracker box width */
    uint16_t raw_h;          /* +694: stock tracker box height */
    uint32_t rt_af_applied;  /* +696: H8 local AF overrides applied */
    uint32_t rt_yc_applied;  /* +700: H9 Yc tracking box overrides applied */
    uint32_t rt_yield_stock; /* +704: H8/H9 0-tick yields to real stock eye/face */
    uint32_t rt_rejects;     /* +708: H8/H9 rejected/bypassed proposals */
} P1S3RtState; /* 48 B */

typedef struct __attribute__((packed,aligned(4))) {
    uint32_t magic;
    uint32_t version;
    uint32_t cpu_mask;
    uint32_t moni_total;
    uint32_t moni_still;
    uint32_t moni_movie;
    uint32_t bad_ptr_cnt;
    uint32_t eye_active_hits;
    uint32_t eye_clear_hits;
    uint32_t human_active_hits;

    /* H2 (0x0074AAC4) eye-search guidance counters */
    uint32_t guide_calls;
    uint32_t guide_mode4_batches;
    uint32_t guide_l0_seen;
    uint32_t guide_l1_seen;
    uint32_t guide_applied_l0;
    uint32_t guide_applied_l1;
    uint32_t guide_yield_eye;
    uint32_t guide_stale;
    uint32_t guide_no_prop;
    uint32_t guide_no_match;
    uint32_t eye_locked_after_guide;
    uint32_t last_driver_ptr;
    uint32_t last_guide_x;
    uint32_t last_guide_y;
    uint32_t last_guide_seq;

    /* H3-H6 active AF virtual shadow-slot counters */
    uint32_t af_r2_calls;
    uint32_t af_r2_injected;
    uint32_t af_r2_yield_eye;
    uint32_t af_r2_stale;
    uint32_t af_hu_calls;
    uint32_t af_hu_injected;
    uint32_t af_hu_yield_human;
    uint32_t af_hu_stale;
    uint32_t af_last_kind;
    uint32_t af_last_cx;
    uint32_t af_last_cy;
    uint32_t af_last_w;
    uint32_t af_last_h;
    uint32_t af_virt_r2_toggle;
    uint32_t af_virt_hu_toggle;
    uint32_t rsv_cnt[2];

    /* 42 * 4 = 168 B so far */
    P1S3HistSlot   latest;                /* +168..215 (48 B) */
    P1S3StockState stock;                 /* +216..279 (64 B) */
    P1S3HistSlot   hist[P1S3_HIST_SLOTS]; /* +280..663 (384 B) */
    P1S3RtState    rt;                    /* +664..711 (48 B) */
    volatile uint32_t ticket_frame, ticket_gen, ticket_type, ticket_subject, ticket_press;
    /* +732/+796: per-lane mask, entry, distinct rejects and successes. */
    volatile uint32_t diag[2][16];
    uint32_t diag_ext_magic; /* +860: RTD2, subdivisions of D_PERMIT */
    volatile uint32_t no_permit[2],wrong_generation[2];
    volatile uint32_t applied_guard[2]; /* last accepted proposal per lane, not a focus confirmation */
    volatile uint32_t quality_1516, quality_48; /* +888: O+0x15/16 flags, +892: O+0x48 hold */
    volatile uint64_t ticket_box, ticket_tick; /* +896 XYWH of the accepted AF proposal, +904 capture */
    volatile uint32_t ticket_seq, ticket_origin; /* +912 monitor seq, +916 sample tag */
    volatile uint32_t wide_guard; /* +920: last actually returned H3-H6 geometry */
    volatile uint32_t native_kept, reject_tag, reject_local, reject_age; /* +924..939; age low16, type high16 */
    volatile uint32_t rt_stock_type; /* +940: O+80 (1=split 9-bit liveview, 2=linear 119.88Hz S2/PreCap) */
    uint8_t pad_tail[1024u - 944u];
} P1S3Header; /* exact 1024 B */

/* Track A-v9 RT Proposal Extension (+76..+95 in P1S3Proposal, exact 20 B matching 7.603) */
typedef struct __attribute__((packed,aligned(4))) {
    uint32_t cp_generation;
    uint32_t press;
    uint32_t subject;
    uint32_t permit;
    uint32_t seal;
} P1S3RtExt; /* 20 B */

/* AP -> CP unified model-agnostic target proposal (2 x 128 B @ CP VA 0x00112400) */
typedef struct __attribute__((packed,aligned(4))) {
    uint32_t seq_guard;       /* nonzero even generation = publication word & ~1 */
    uint32_t flags;           /* P1S3_PF_* */
    uint32_t moni_seq;        /* H_MONI seq of source frame */
    uint32_t class_id;        /* P1S3_CLS_* */
    uint64_t capture_tick;    /* exact CP CNTPCT captured by H_MONI */

    /* Active AF focus target (in L0 frame_w x frame_h coordinates!) */
    uint16_t af_kind;         /* P1S3_TGT_L0_EYE / HEAD / BODY */
    uint16_t af_score;        /* 0..1000 normalized confidence */
    uint16_t af_cx;           /* L0 center X (0..frame_w-1) */
    uint16_t af_cy;           /* L0 center Y (0..frame_h-1) */
    uint16_t af_x0;           /* L0 box left */
    uint16_t af_y0;           /* L0 box top */
    uint16_t af_x1;           /* L0 box right */
    uint16_t af_y1;           /* L0 box bottom */

    /* Head/eye search guidance target for H2 (0x0074AAC4) in L1 coordinates */
    uint16_t guide_valid;     /* 1 if head point available for H2 search guidance */
    uint16_t guide_l1_x;      /* L1 X (0..319) */
    uint16_t guide_l1_y;      /* L1 Y (0..l1_h-1) */
    uint16_t ref_l1_w;        /* 320 */
    uint16_t ref_l1_h;        /* 213 or 180 */
    uint16_t ref_l0_w;        /* 640 */
    uint16_t ref_l0_h;        /* 426 or 360 */
    uint16_t pad0;

    /* Secondary/body diagnostic coordinates (L1) */
    int32_t  raw_head_score;
    int32_t  raw_body_score;
    uint16_t body_valid;
    uint16_t body_l1_x;
    uint16_t body_l1_y;
    uint16_t l0_eye_valid;
    uint16_t l0_eye_x;
    uint16_t l0_eye_y;
    P1S3RtExt rt;             /* +76..+95 (20 B) */
    uint32_t native_id; /* +96, mandatory identity for RT only */
    int8_t step_x, step_y; /* +100 L0 pixels per 1/120 s, wide only */
    uint8_t   pad_tail[128u - 102u];
} P1S3Proposal; /* exact 128 B */

/* AP -> Host status file header (/tmp_wbshd/a1-p1-step3-status.bin, 1024 B) */
typedef struct __attribute__((packed,aligned(4))) {
    uint32_t magic;               /* P1S3_STATUS_MAGIC */
    uint32_t version;             /* 1 */
    uint32_t state;               /* P1S3_ST_* */
    int32_t  err_code;
    uint32_t exit_reason;         /* 0=none, 1=usb_replug, 2=stop_flag, 3=power_off, 4=suspend */
    uint32_t flags;               /* b0=cp_inst, b1=hud_hook, b2=unplugged, b3=cp_uninst, b4=hud_down, b5=workers_joined, b6=pool3T, b7=l0_crop_ready */
    uint64_t start_mono_ns;
    uint64_t end_mono_ns;

    /* Detector / model metadata */
    uint32_t model_source;        /* 1=FSYS_B, 2=FSYS_A, 3=TMP_CHUNKS */
    uint32_t model_format;        /* 1=A1MOD1, 2=A1MOD2, 3=A1YOLO1, 4=A1YOLO2_192, 5=A1SPEC6, 6=A1SPEC6_ALL */
    uint32_t model_bytes;
    int32_t  a1_check_rc;
    uint32_t refiner_loaded;      /* 1 if Stage-2 L0 96x96 eye refiner loaded */
    uint32_t active_class_id;     /* current P1S3_CLS_* (or last detected class in ALL mode) */
    uint32_t custom_mode_idx;     /* 0=ALL, 1=AUTO, 2=BIRD, 3=HUMAN, 4=ANIMAL, 5=INSECT, 6=PLANE, 7=CAR, 8=TRAIN */
    uint32_t c3_press_count;
    uint32_t dmm_size;

    /* Inference & L0 crop telemetry */
    uint32_t frames_inferred;
    uint32_t l0_crops_grabbed;
    uint32_t l0_eye_hits;
    uint32_t dma_errs;
    uint32_t uipc_errs;
    uint32_t head_hits;
    uint32_t body_hits;
    uint32_t both_hits;
    uint32_t proposals_sent;
    uint32_t proposals_cleared;
    uint64_t infer_us_total;
    uint32_t infer_us_min;
    uint32_t infer_us_max;
    uint32_t dma_us_last;
    uint32_t l0_dma_us_last;

    /* HUD telemetry */
    uint32_t hud_ui_ticks;
    uint32_t hud_draws;
    uint32_t hud_hides;
    uint32_t hud_eye_yields;
    uint32_t hud_rejects;
    uint32_t hud_canvas_wh;

    /* Teardown verification (9 hooks H1..H9 + L2 + zero RAM) */
    uint32_t cp_hooks_restored_mask; /* bits 0..8 = H1..H9 restored (0x1FF) */
    uint32_t cp_l2_restored;
    uint32_t cp_code_nz;
    uint32_t cp_data_nz;

    /* AP live properties snapshot */
    uint32_t prop_subj;
    uint32_t prop_face_prio;
    uint32_t prop_sys_mode;
    uint32_t prop_ee;
    uint32_t prop_usb;
    uint32_t prop_shoot;

    /* Best accepted subject frame metadata (1st payload after P1S3Header) */
    uint32_t best_valid;
    uint32_t best_moni_seq;
    uint32_t best_w;
    uint32_t best_h;
    uint32_t best_stride;
    uint32_t best_bytes;
    uint32_t best_fnv32;
    int32_t  best_rank_score;
    uint32_t best_af_kind;
    uint16_t best_af_cx;
    uint16_t best_af_cy;
    int32_t  best_pts[16]; /* 2 x 8 ints */

    /* Peak raw head frame metadata (2nd payload) */
    uint32_t peak_valid;
    uint32_t peak_moni_seq;
    uint32_t peak_w;
    uint32_t peak_h;
    uint32_t peak_stride;
    uint32_t peak_bytes;
    uint32_t peak_fnv32;
    int32_t  peak_head_score;
    int32_t  peak_pts[16];

    /* Last inferred frame points */
    int32_t  last_pts[16];

    /* Integrity */
    uint32_t cp_hdr_fnv32;

    /* Track A+B C3 menu & 7-class hot-swap telemetry (bytes 472..491) */
    uint32_t model_swaps;
    uint32_t avail_class_mask;     /* bit i = class i (1..7) available on card/tmp */
    uint32_t ai_enabled;           /* 1=ON, 0=OFF (pure stock passthrough via C3 long-press) */
    uint32_t stock_override_yields;/* auto-yields back to AUTO when user changed Sony Subject menu */
    uint32_t menu_opens;
    /* Track A-v5/v6 60 Hz inter-frame tracker & YOLO multi-box telemetry (bytes 492..523) */
    uint32_t tracker_updates;      /* total inter-frame L1 Y-SAD tracker updates */
    uint32_t tracker_coasts;       /* hysteresis coast frames across threshold-edge misses */
    uint32_t yolo_multi_frames;    /* YOLO frames returning >=2 candidate boxes */
    uint32_t last_track_us;        /* last L1 inter-frame tracker runtime (us) */
    uint32_t traj_propagations;    /* delayed YOLO keyframes propagated via 48-frame history ring */
    uint32_t fb_rejects;           /* forward-backward / flat-background anti-drift rejections */
    uint32_t hud_invalidates;      /* active HUD wakeup invalidates issued */
    uint32_t global_pan_events;    /* frames where global camera pan (gx,gy) was compensated */
    /* Track A-v7 AF-lock / Native Tracking / L0 2x Teleconverter / YUV Tracker telemetry (bytes 524..571) */
    uint32_t prop_af_lock;         /* appFw 0x0243a3a0: 0=CLEAR,1=CMP,2=ALERT,3=UNFOCUSING,4=FOCUSING */
    uint32_t prop_af_win_type;     /* appFw 0x0243a3c8: 2=DISABLE */
    uint32_t prop_af_focusing;     /* appFw 0x0243a3f0: 0=NONE,1=ONESHOT,2=CONTINUOUS */
    uint32_t prop_focus_dial;      /* appFw 0x02442e88: 0=AF_S,1=AF_A,2=AF_C,3=PF,4=DMF,6=MF */
    uint32_t prop_track_exec;      /* appFw 0x0243b610: 0=NONE,1/3=NATIVE_TRACKING_ACTIVE */
    uint32_t hud_green_draws;      /* HUD box draws rendered in bright green (in-focus confirmed) */
    uint32_t hud_white_draws;      /* HUD box draws rendered in crisp white (searching/unfocused) */
    uint32_t native_track_yields;  /* frames with native tracking active */
    uint32_t l0_tele_runs;         /* 192x128 runs executed on L0 640x426 2x ROI crop */
    uint32_t l0_tele_hits;         /* targets detected/confirmed via L0 2x virtual teleconverter */
    uint32_t trk_short_coasts;     /* short-miss inertial coast frames */
    uint32_t trk_soft_clears;      /* soft track clears without bumping g_track_epoch */
    /* Track A-v7.1 live AF-C / S1 / track_exec / CP PIN_YC_FOCUS_INFO diagnostic histograms (bytes 572..679) */
    uint32_t s1_pressed_ticks;     /* total live-view ticks with S1 held */
    uint32_t af_lock_hist[5];      /* af_lock_status (0..4) histogram while S1 held */
    uint32_t af_foc_hist[4];       /* af_focusing_status (0..3) histogram while S1 held */
    uint32_t af_win_hist[4];       /* af_window_type (0,1,2,>=3) histogram while S1 held */
    uint32_t track_exec_hist[5];   /* track_execute_status (0..4) histogram during live-view */
    uint32_t cp_foc_b1_hist[8];    /* CP 0x014CC61D (PIN_YC_FOCUS_INFO +1) values 0..7 while S1 held */
    /* Track A-v8 Final Edition specialist + high-freq L0 eye boost + S2 burst keep-box telemetry (bytes 680..707) */
    uint32_t spec_avail_mask;      /* bit i = class i (P1S3_CLS_*) has V6 specialist *_V6.BIN on card/tmp */
    uint32_t spec_local_burst_runs;/* fast ~10.5ms L0 96x96 local eye refinements run between Stage-1 frames */
    uint32_t spec_local_burst_hits;/* fast L0 96x96 local eye refinements that locked eye inside body box */
    uint32_t spec_part_hud_draws;  /* HUD frames drawn with golden-amber auxiliary part reticle */
    uint32_t s2_burst_kept_ticks;  /* live-view ticks during S2 shoot!=0 where green box & AF stayed locked */
    uint32_t spec_stage1_runs;     /* total A1SPEC6 Stage-1 specialist/ALL inferences */
    uint32_t spec_local_us_last;   /* last Stage-2 L0 96x96 local eye refiner runtime (us) */
    /* Track A-v9: Fast ~12 Hz profile + CP Real-Time Tracking H8/H9 correction telemetry (bytes 708..751) */
    uint32_t fast_mode_enabled;    /* 1 = ~12 Hz Fast (98M P4) mode ON, 0 = 6.2 Hz HQ (V6/YOLO2) mode */
    uint32_t fast_avail_mask;      /* b0 = ALL_160.BIN, b1..b7 = class i *_160.BIN available */
    uint32_t fast_infer_frames;    /* frames inferred using 98M Fast (~12 Hz) models */
    uint32_t rt_enabled;           /* 1 = RT Tracking H8/H9 correction ON, 0 = pure stock RT */
    uint32_t rt_area_ticks;        /* live-view ticks with CP M+0x818==1 (Tracking area selected) */
    uint32_t rt_active_ticks;      /* live-view ticks with CP RT S1 active (V+06==1) */
    uint32_t rt_permits_sent;      /* AP proposals sent with P1S3_PF_RT + valid P1S3RtExt permit=1 */
    uint32_t rt_cp_af_applied;     /* CP H8 local AF overrides applied */
    uint32_t rt_cp_yc_applied;     /* CP H9 Yc tracking box overrides applied */
    uint32_t rt_cp_yield_stock;    /* CP H8/H9 0-tick yields to real stock eye/face */
    uint32_t rt_cp_rejects;        /* CP H8/H9 rejected/bypassed proposals */
    uint32_t v10[68]; /* +752, 4 words then 2 x 32 mode counters */
} P1S3StatusHeader; /* exact 1024 B */

typedef char p1s3_chk_hist[sizeof(P1S3HistSlot) == 48u ? 1 : -1];
typedef char p1s3_chk_stock[sizeof(P1S3StockState) == 64u ? 1 : -1];
typedef char p1s3_chk_rt[sizeof(P1S3RtState) == 48u ? 1 : -1];
typedef char p1s3_chk_rtext[sizeof(P1S3RtExt) == 20u ? 1 : -1];
typedef char p1s3_chk_hdr[sizeof(P1S3Header) == 1024u ? 1 : -1];
typedef char p1s3_chk_prop[sizeof(P1S3Proposal) == 128u ? 1 : -1];
typedef char p1s3_chk_st[sizeof(P1S3StatusHeader) == 1024u ? 1 : -1];

#endif /* P1_STEP3_ABI_H */
