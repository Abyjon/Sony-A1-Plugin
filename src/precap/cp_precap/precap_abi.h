#pragma once
#include <stdint.h>

/*
 * ILCE-1 (gen-1) 4.00 Phase B v1: Pure-RAM CP 30 fps Rolling Pre-Capture ABI
 *
 * Strictly fixed to Sony ILCE-1 (gen-1) official firmware 4.00.
 * 100% pure RAM via live-verified Stage 1 CP UIPC v4 base (route 0x90030001).
 * ZERO OSPI NOR writes; ZERO /dev/nflasha5 writes.
 *
 * Memory layout in BOOT_GAP (live-verified nz=0 on ILCE-1 4.00):
 *   Code pages : CP VA 0x0010A000..0x0010BFFF (up to 8 KiB; L2 PTEs @ 0x015E0028 / 0x015E002C)
 *                Page 0 (0x0010A000): stock 0x0010A41F -> exec 0x0010A63E
 *                Page 1 (0x0010B000): stock 0x0010B41F -> exec 0x0010B63E (flipped only if code > 4 KiB)
 *   Data area  : CP VA 0x0010C000..0x001112FF (21,248 B; stays stock RW+XN=1)
 *     - 0x0010C000..0x0010C0FF : PrecapCtrl (256 B, cache-line partitioned AP-cmd vs CP-state)
 *     - 0x0010C100..0x0010D2FF : 72 x PrecapSlot (64 B each = 4,608 B FIFO ring ledger)
 *     - 0x0010D300..0x001112FF : 256 x PrecapDiagRec (64 B each = 16,384 B diagnostic ring)
 */

#define PRECAP_MAGIC             0x31435250u /* 'PRC1' */
#define PRECAP_VERSION           1u

#define PRECAP_CODE_VA           0x0010A000u
#define PRECAP_CODE_MAX_SIZE     0x00002000u /* 8 KiB max (2 pages) */
#define PRECAP_STUB_STAGE_VA     0x0010A000u
#define PRECAP_STUB_LDE_VA       0x0010A040u
#define PRECAP_STUB_DRAIN_VA     0x0010A080u

#define PRECAP_L2_PTE0_VA        0x015E0028u /* 0x0010A000 */
#define PRECAP_L2_PTE0_STOCK     0x0010A41Fu /* RW, XN=1 */
#define PRECAP_L2_PTE0_EXEC      0x0010A63Eu /* RO, XN=0 */

#define PRECAP_L2_PTE1_VA        0x015E002Cu /* 0x0010B000 */
#define PRECAP_L2_PTE1_STOCK     0x0010B41Fu /* RW, XN=1 */
#define PRECAP_L2_PTE1_EXEC      0x0010B63Eu /* RO, XN=0 */

#define PRECAP_CTRL_VA           0x0010C000u
#define PRECAP_CMD_VA            0x0010C010u /* 16 B AP->CP command block */
#define PRECAP_RING_VA           0x0010C100u
#define PRECAP_DIAG_VA           0x0010D300u

#define PRECAP_RING_CAP            72u
#define PRECAP_MAX_K               36u         /* Hard cap <= 36 to stay clear of 48-slot metadata ceiling */
#define PRECAP_DEFAULT_K           15u         /* Legacy fallback frame cap (0.5 s @ 30 fps) */
#define PRECAP_CNTPCT_TICKS_PER_MS 2000u       /* Live-verified 2.00 MHz CNTPCT on ILCE-1 4.00 */
#define PRECAP_DEFAULT_WIN_MS      500u        /* Default 0.5 s time-based pre-capture window */
#define PRECAP_MIN_WIN_MS          100u        /* 0.1 s */
#define PRECAP_MAX_WIN_MS          1000u       /* 1.0 s */
#define PRECAP_DIAG_CAP            256u
#define PRECAP_DIAG_MASK         (PRECAP_DIAG_CAP - 1u)
#define PRECAP_DATA_SIZE         (256u + PRECAP_RING_CAP * 64u + PRECAP_DIAG_CAP * 64u) /* 21,248 B */

/* Stage 1 CP UIPC v4 base coordinates (live-verified 7.434) */
#define STAGE1_L1_PTR_VA         0x00108F1Cu
#define STAGE1_L2_RODATA_VA      0x015E0904u
#define STAGE1_L2_RODATA_OK      0x00F4163Eu
#define STAGE1_HOOK_VA           0x0041F000u
#define STAGE1_HOOK_U32          0x9DB0F322u
#define STAGE1_HANDLER_VA        0x00F41B64u
#define STAGE1_HANDLER_U32       0x287EB120u
#define STAGE1_STATUS_VA         0x00F41F00u
#define STAGE1_STATUS_MAGIC      0x50544348u /* 'PTCH' */
#define STAGE1_UIPC_ROUTE        0x90030001u

/* Two live-verified 4-byte Thumb-2 bl hook sites in cpapp-b.bin (CP VA = C1 + 0x108000) */
#define HOOK_STAGE_VA            0x003EFB52u /* C1 0x2E7B52: bl #0x00A012F4 */
#define HOOK_STAGE_ORIG_U32      0xF3CFF211u /* bytes: 11 f2 cf f3 */
#define HOOK_STAGE_ORIG_TGT      0x00A012F4u

#define HOOK_LDE_VA              0x003EC832u /* C1 0x2E4832: bl #0x00A0FB62 */
#define HOOK_LDE_ORIG_U32        0xF196F223u /* bytes: 23 f2 96 f1 */
#define HOOK_LDE_ORIG_TGT        0x00A0FB62u

/* Verified ILCE-1 4.00 CP VA function addresses (Thumb bit 0 set when invoked via fn ptr) */
#define CP_FN_STAGE_ADMIT_VA     0x00A012F4u /* C1 0x8F92F4: u32(u32 stage, u32 W, u32 is_front) */
#define CP_FN_STAGE_PREPARE_VA   0x003EFBC8u /* C1 0x2E7BC8: void(u32 stage, u32 W) */
#define CP_FN_STAGE_POST_VA      0x009FAADAu /* C1 0x8F2ADA: void(u32 W) */
#define CP_FN_TICKET_CHECK_VA    0x00A0032Au /* C1 0x8F832A: u32(1, 0, gid, exp_idx, 0) */
#define CP_FN_TICKET_POP_VA      0x00A0037Cu /* C1 0x8F837C: u32(1, 0, gid, exp_idx, 0) */
#define CP_FN_MASK_RETIRE_VA     0x00A08388u /* C1 0x900388: u32(u32 W) */
#define CP_FN_MASK_SWEEP_VA      0x0040BE94u /* C1 0x303E94: u32(u32 W) */
#define CP_FN_RELEASE_SLOT_VA    0x003EAA80u /* C1 0x2E2A80: void(u32 J, u32 slot, u32 a2, u32 a3) */
#define CP_FN_RAW_RELEASE_VA     0x00A062B4u /* C1 0x8FE2B4: void(u32 J) */
#define CP_FN_WRAPPER_FREE_VA    0x00A014F2u /* C1 0x8F94F2: u32(u32 W) */
#define CP_FN_MBOX_POST_VA       0x0046E420u /* C1 0x366420: u32(u32 mbox_obj, const void* desc20, u32 a0, u32 a1) */
#define CP_VA_MBOX46_OBJ         0x014A7818u /* Stage 6/7 transition task mailbox 46 (CPU 0) */
#define CP_VA_MBOX_THUNK_1ARG    0x00A01FEDu /* C1 0x8F9FEC|1: ldr r2,[r0,#8]; mov r0,r1; bx r2 */

/* Stock CP globals (Phase A live-verified) */
#define CP_VA_T_U16              0x012AA9ECu
#define CP_VA_D_8                0x012423D8u
#define CP_VA_L_10               0x014A7028u
#define CP_VA_L_20               0x014A7038u
#define CP_VA_Q_0                0x014A779Cu
#define CP_VA_FB3_0              0x01571FF4u

/* Return sentinel from precap_on_stage -> stub_stage_admit */
#define PRECAP_TAIL_ORIG         0xFFFFFFFFu
#define PRECAP_RET_HELD          0u
#define PRECAP_RET_ADMITTED      1u

/* AP -> CP command modes */
enum {
    CP_CMD_BYPASS = 0u,
    CP_CMD_HOLD   = 1u,
    CP_CMD_COMMIT = 2u,
    CP_CMD_CANCEL = 3u,
};

/* CP active engine state */
enum {
    CP_ST_IDLE         = 0u,
    CP_ST_HOLDING      = 1u,
    CP_ST_COMMITTING   = 2u,
    CP_ST_PASSTHRU     = 3u,
    CP_ST_CANCELLING   = 4u,
    CP_ST_FAULT_FROZEN = 5u,
};

/* Command flags (bits 0..15 = flags, bits 16..31 = target_window_ms when CP_FLAG_TIME_WINDOW set) */
enum {
    CP_FLAG_DIAG_ENABLE   = (1u << 0),
    CP_FLAG_STRICT_GUARDS = (1u << 1),
    CP_FLAG_TIME_WINDOW   = (1u << 2),
};

#define PRECAP_CMD_FLAGS_PACK(flags, win_ms) \
    (((uint32_t)(flags) & 0xFFFFu) | (((uint32_t)(win_ms) & 0xFFFFu) << 16))
#define PRECAP_CMD_FLAGS_WIN_MS(flags) (((uint32_t)(flags) >> 16) & 0xFFFFu)

/* Diagnostic event kinds */
enum {
    DIAG_HOLD_PUSH     = 1u,
    DIAG_EVICT_OK      = 2u,
    DIAG_EVICT_ERR     = 3u,
    DIAG_COMMIT_ONE    = 4u,
    DIAG_COMMIT_DONE   = 5u,
    DIAG_CANCEL_ONE    = 6u,
    DIAG_CANCEL_TRAIL  = 7u,
    DIAG_GUARD_BYPASS  = 8u,
    DIAG_LDE_SEEN      = 9u,
    DIAG_DRAIN_TASK    = 10u,
    DIAG_FAULT         = 11u,
};

/* Error codes */
enum {
    CP_ERR_NONE            = 0u,
    CP_ERR_BAD_PTR         = 1u,
    CP_ERR_TICKET_CHECK    = 2u,
    CP_ERR_TICKET_POP      = 3u,
    CP_ERR_MASK_RETIRE     = 4u,
    CP_ERR_MASK_SWEEP      = 5u,
    CP_ERR_RING_FULL       = 6u,
    CP_ERR_GID_MISMATCH    = 7u,
    CP_ERR_NONZERO_WB      = 8u,
    CP_ERR_UNEXPECTED_MASK = 9u,
    CP_ERR_NONZERO_5810    = 10u,
    CP_ERR_MISSING_HANDLES = 11u,
    CP_ERR_LOCK_TIMEOUT    = 12u,
    CP_ERR_STALE_SLOT      = 13u,
};

/* 256-byte Shared Control Block @ CP VA 0x0010C000
 * Partitioned on 32-byte cache lines so AP UIPC writes to 0x0010C010..0x0010C01F
 * never share a word with CP-owned counters.
 */
typedef struct __attribute__((packed, aligned(4))) {
    /* Cache line 0 (0x00..0x1F): Header + AP-written command block */
    uint32_t magic;                /* 0x00: 'PRC1' (0x31435250) */
    uint32_t version;              /* 0x04: 1 */
    uint32_t code_bytes;           /* 0x08: loaded cp_precap.bin size */
    uint32_t code_pages;           /* 0x0C: 1 or 2 */
    uint32_t cmd_mode;             /* 0x10: AP->CP CP_CMD_* */
    uint32_t target_k;             /* 0x14: AP->CP retention window K (1..36) */
    uint32_t cmd_epoch;            /* 0x18: AP->CP monotonic round epoch */
    uint32_t cmd_flags;            /* 0x1C: AP->CP CP_FLAG_* */

    /* Cache line 1 (0x20..0x3F): CP SMP lock & active state */
    uint32_t lock_word;            /* 0x20: ldrex/strex spinlock (0=free, 1=held) */
    uint32_t active_state;         /* 0x24: CP_ST_* */
    uint32_t active_epoch;         /* 0x28: currently bound epoch */
    uint32_t active_gid;           /* 0x2C: currently bound CP gid */
    uint32_t ring_head;            /* 0x30: FIFO head index [0..71] */
    uint32_t ring_count;           /* 0x34: live held frames [0..72] */
    uint32_t ring_peak;            /* 0x38: peak ring_count observed */
    uint32_t lde_seen_epoch;       /* 0x3C: epoch where LDE fired */

    /* Cache line 2 (0x40..0x5F): Per-round counters & commit handshake */
    uint32_t held_round;           /* 0x40: frames pushed into ring in active_epoch */
    uint32_t evicted_round;        /* 0x44: frames evicted (rolling + cancel) in active_epoch */
    uint32_t committed_round;      /* 0x48: retained frames flushed to Gate 7 in active_epoch */
    uint32_t passthru_round;       /* 0x4C: post-S2 passthrough frames in active_epoch */
    uint32_t cancelled_round;      /* 0x50: frames evicted during CANCEL in active_epoch */
    uint32_t committed_first_tag;  /* 0x54: J+0x57ec tag of first committed frame */
    uint32_t committed_first_exp;  /* 0x58: J+0x208 exp_idx of first committed frame */
    uint32_t drain_posted;         /* 0x5C: 1 if Mailbox-46 drain task is queued */

    /* Cache line 3 (0x60..0x7F): Cumulative lifetime counters */
    uint32_t evicted_total;        /* 0x60: total CP evictions across all rounds */
    uint32_t committed_total;      /* 0x64: total retained frames committed */
    uint32_t passthru_total;       /* 0x68: total post-S2 passthrough frames */
    uint32_t stage_all_cnt;        /* 0x6C: total calls to 0x003efb52 */
    uint32_t stage67_cnt;          /* 0x70: total 6->7 transitions seen */
    uint32_t lde_cnt;              /* 0x74: total LDE calls seen */
    uint32_t drain_post_cnt;       /* 0x78: Mailbox-46 drain posts */
    uint32_t drain_run_cnt;        /* 0x7C: Mailbox-46 drain executions */

    /* Cache line 4 (0x80..0x9F): Guard, fault & SMP diagnostics */
    uint32_t guard_bypass_cnt;     /* 0x80: frames passed through due to guard mismatch */
    uint32_t bad_ptr_cnt;          /* 0x84: rejected invalid pointers */
    uint32_t evict_err_cnt;        /* 0x88: eviction chain errors */
    uint32_t last_err_code;        /* 0x8C: last CP_ERR_* */
    uint32_t last_err_detail;      /* 0x90: detail (e.g. exp_idx / mask) */
    uint32_t cpu_mask;             /* 0x94: bitmask of CPUs executing hooks */
    uint32_t diag_write_seq;       /* 0x98: monotonic diagnostic ring sequence */
    uint32_t gate7_queued_cnt;     /* 0x9C: commits where Gate 7 returned 0 (wait-queued) */

    /* Cache line 5 (0xA0..0xBF): Timestamps & gate7 immediate count */
    uint32_t last_ts_lo;           /* 0xA0: CNTPCT[31:0] */
    uint32_t last_ts_hi;           /* 0xA4: CNTPCT[63:32] */
    uint32_t gate7_immed_cnt;      /* 0xA8: commits where Gate 7 returned 1 (immediate dispatch) */
    uint32_t lde_last_gid;         /* 0xAC: gid observed in latest LDE */
    uint32_t lde_last_flags;       /* 0xB0: (send_1016 << 8) | auto_clear_bb */
    uint32_t draining;             /* 0xB4: atomic drain mutex (1 while CPU0 flushing ring) */
    uint32_t rsv_b8[2];            /* 0xB8..0xBF */

    /* Cache lines 6..7 (0xC0..0xFF): Reserved zero */
    uint32_t rsv_c0[16];
} PrecapCtrl;

/* 64-byte Ring Slot @ CP VA 0x0010C100 + idx*64 (72 slots = 4,608 B) */
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t w_ptr;                /* 0x00: wrapper W */
    uint32_t j_ptr;                /* 0x04: parent frame J */
    uint32_t exp_idx;              /* 0x08: J+0x208 */
    uint32_t gid;                  /* 0x0C: J+0x5804 */
    uint32_t raw_h;                /* 0x10: J+0x56f0 */
    uint32_t meta_h;               /* 0x14: J+0x5738 */
    uint32_t tag;                  /* 0x18: J+0x57ec */
    uint32_t adtime;               /* 0x1C: G+0x5ef8 snapshot at 6->7 */
    uint32_t mask_62f0;            /* 0x20: J+0x62f0 snapshot (0x2c0) */
    uint32_t x_val;                /* 0x24: J+0xfca (X) */
    uint32_t ts_lo;                /* 0x28: CNTPCT low32 */
    uint32_t ts_hi;                /* 0x2C: CNTPCT high32 */
    uint32_t epoch;                /* 0x30: round epoch */
    uint32_t state;                /* 0x34: 0=empty, 1=held */
    uint32_t rsv[2];               /* 0x38..0x3F */
} PrecapSlot;

/* 64-byte Diagnostic Record @ CP VA 0x0010D300 + idx*64 (256 slots = 16,384 B) */
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t seq;                  /* 0x00: 1-based monotonic seq */
    uint8_t  kind;                 /* 0x04: DIAG_* */
    uint8_t  cpu_id;               /* 0x05: mpidr & 3 */
    uint8_t  state;                /* 0x06: active_state */
    uint8_t  cmd;                  /* 0x07: cmd_mode */
    uint32_t ts_lo;                /* 0x08: CNTPCT low32 */
    uint32_t ts_hi;                /* 0x0C: CNTPCT high32 */
    uint32_t epoch;                /* 0x10 */
    uint32_t gid;                  /* 0x14 */
    uint32_t exp_idx;              /* 0x18 */
    uint32_t tag;                  /* 0x1C */
    uint32_t w_ptr;                /* 0x20 */
    uint32_t j_ptr;                /* 0x24 */
    uint32_t raw_h;                /* 0x28 */
    uint32_t meta_h;               /* 0x2C */
    uint32_t adtime;               /* 0x30 */
    uint32_t ring_count;           /* 0x34 */
    uint32_t detail0;              /* 0x38 */
    uint32_t detail1;              /* 0x3C */
} PrecapDiagRec;

_Static_assert(sizeof(PrecapCtrl) == 256, "PrecapCtrl must be 256 bytes");
_Static_assert(__builtin_offsetof(PrecapCtrl, lock_word) == 0x20 &&
               __builtin_offsetof(PrecapCtrl, active_state) == 0x24 &&
               __builtin_offsetof(PrecapCtrl, evict_err_cnt) == 0x88 &&
               __builtin_offsetof(PrecapCtrl, last_err_code) == 0x8C,
               "spin_lock timeout ctrl offsets changed");
_Static_assert(sizeof(PrecapSlot) == 64, "PrecapSlot must be 64 bytes");
_Static_assert(sizeof(PrecapDiagRec) == 64, "PrecapDiagRec must be 64 bytes");

/* 128-byte Status Dump Envelope prefixed to /tmp_wbshd/a1-cp-precap-status.bin */
#define PRECAP_STATUS_MAGIC      0x50535250u /* 'PRSP' */

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;                /* 0x00: 'PRSP' */
    uint32_t version;              /* 0x04: 1 */
    uint64_t ap_mono_ns;           /* 0x08 */
    uint64_t ap_real_ns;           /* 0x10 */
    uint32_t elapsed_us;           /* 0x18 */
    uint32_t l2_0010a000;          /* 0x1C */
    uint32_t l2_0010b000;          /* 0x20 */
    uint32_t l2_00f41000;          /* 0x24 */
    uint32_t hook_stage_u32;       /* 0x28 */
    uint32_t hook_lde_u32;         /* 0x2C */
    uint32_t snap_d_8;             /* 0x30 */
    uint32_t snap_l_10;            /* 0x34 */
    uint32_t snap_l_20;            /* 0x38 */
    uint32_t snap_q_0;             /* 0x3C */
    uint16_t snap_t_u16;           /* 0x40 */
    uint8_t  snap_fb3[3];          /* 0x42..0x44 */
    uint8_t  cp_id_ok;             /* 0x45 */
    uint16_t rsv_46;               /* 0x46 */
    uint32_t data_bytes;           /* 0x48: PRECAP_DATA_SIZE (21248) */
    uint32_t dma_errs;             /* 0x4C */
    uint64_t data_fnv64;           /* 0x50 */
    uint32_t rsv[10];              /* 0x58..0x7F */
} PrecapStatusEnvelope;

_Static_assert(sizeof(PrecapStatusEnvelope) == 128, "PrecapStatusEnvelope must be 128 bytes");
