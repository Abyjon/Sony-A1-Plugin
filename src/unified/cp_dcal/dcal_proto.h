/* SPDX-License-Identifier: GPL-3.0-or-later
 * DCL3 v3 Display Color Calibration protocol for Sony ILCE-1 (Gen-1) Firmware 4.00.
 * File format (864 B 'DCL3' v3 + IEEE CRC32) matches Hearts-Ace/sony-a7r5-custom-firmware
 * DisplayCalCam / solve_dcal.py output directly.
 */
#ifndef A1_DCAL_PROTO_H
#define A1_DCAL_PROTO_H

#include <stdint.h>

#define DCAL_FILE_MAGIC        0x334C4344u /* "DCL3" little-endian */
#define DCAL_FILE_VERSION      3u
#define DCAL_FILE_SIZE         864u
#define DCAL_PROFILE_SIZE      416u

/* Per-display calibration flags (BIONZ XR VPH P1). */
#define DCAL_F_ENABLE          (1u << 0)
#define DCAL_F_MTX2            (1u << 1)
#define DCAL_F_GAMMA_DIRECT    (1u << 2)
#define DCAL_F_GAMMA_SCALE     (1u << 3)
#define DCAL_F_GAIN            (1u << 4)
#define DCAL_F_BYPASS          (1u << 5)
#define DCAL_F_CHROMA4Q_BYPASS (1u << 6)
#define DCAL_F_CHROMA4Q_CUSTOM (1u << 7)
#define DCAL_F_ENH8_BYPASS     (1u << 8)
#define DCAL_F_ENH8_CUSTOM     (1u << 9)
#define DCAL_F_DSI_WRCABC      (1u << 10) /* Ignored on A1 (no unverified MIPI DSI packets) */
#define DCAL_F_VPH_CABC_BYPASS (1u << 11)
#define DCAL_F_VPH_CABC_CUSTOM (1u << 12)
#define DCAL_F_VPH_CABC_SUB    (1u << 13)
#define DCAL_F_YCC2RGB_BT709   (1u << 14)
#define DCAL_F_YCC2RGB_CUSTOM  (1u << 15)
#define DCAL_F_VALID_MASK      0xFFFFu

/* Stock cache validity bits. */
#define DCAL_SV_GAIN           (1u << 0)
#define DCAL_SV_MTX2           (1u << 1)
#define DCAL_SV_GAMMA          (1u << 2)
#define DCAL_SV_CHROMA         (1u << 3)
#define DCAL_SV_ENH_EN         (1u << 4)
#define DCAL_SV_ENH8           (1u << 5)
#define DCAL_SV_CABC_EN        (1u << 6)
#define DCAL_SV_CABC_MODE      (1u << 7)
#define DCAL_SV_CABC_P4        (1u << 8)
#define DCAL_SV_CABC_SUB_EN    (1u << 9)
#define DCAL_SV_CABC_SUB6      (1u << 10)
#define DCAL_SV_YCC2RGB        (1u << 11)

/* CP BOOT_GAP Page 5 (code RX) & Page 6 (state RW). */
#define DCAL_CP_CODE_VA        0x0011A000u
#define DCAL_CP_STATE_VA       0x0011B000u
#define DCAL_CP_L2_PTE_VA      0x015E0068u
#define DCAL_CP_L2_PTE_STOCK   0x0011A41Fu
#define DCAL_CP_L2_PTE_EXEC    0x0011A63Eu

/* AP -> CP lightweight apply trigger over 0x90030001 ReceiverTaskFunc. */
#define DCAL_IPC_TAG           0xE7u
#define DCAL_IPC_LEN           16u
#define DCAL_IPC_OP_APPLY      1u

struct a1_dcal_profile {
    uint32_t flags;              /* +0   */
    uint16_t gain_q8[3];         /* +4   */
    int16_t  mtx2[9];            /* +10  */
    uint16_t gamma[3][49];       /* +28  */
    uint16_t pad0;               /* +322 */
    char     name[16];           /* +324 */
    uint8_t  chroma4q[32];       /* +340 */
    uint8_t  enh_en;             /* +372 */
    uint8_t  enh8[8];            /* +373 */
    uint8_t  dsi_wrcabc;         /* +381 */
    uint8_t  vph_cabc_en;        /* +382 */
    uint8_t  vph_cabc_mode;      /* +383 */
    uint8_t  vph_cabc_p4[4];     /* +384 */
    uint8_t  vph_cabc_sub_en;    /* +388 */
    uint8_t  vph_cabc_sub_p4[4]; /* +389 */
    uint8_t  pad1;               /* +393 */
    uint16_t vph_cabc_sub_thr;   /* +394 */
    int16_t  ycc2rgb[9];         /* +396 */
    uint8_t  pad2[2];            /* +414 */
};

struct a1_dcal_file {
    uint32_t               magic;         /* +0   */
    uint32_t               version;       /* +4   */
    uint32_t               size;          /* +8   */
    uint32_t               crc32;         /* +12  */
    uint32_t               master_enable; /* +16  */
    uint32_t               reserved[3];   /* +20  */
    struct a1_dcal_profile lcd;           /* +32  */
    struct a1_dcal_profile evf;           /* +448 (ignored on A1; EVF stays stock) */
};

/* Shared CP RAM state at 0x0011B000 (cache-line split between AP cfg and CP telemetry). */
struct a1_dcal_cp_state {
    /* +0..15: AP init / seqlock header */
    uint32_t magic;
    uint32_t version;
    uint32_t cfg_seq;          /* odd = AP writing, even = committed */
    uint32_t reserved0;

    /* +16..415: AP-owned active LCD profile (400 B single UIPC v4 write!) */
    uint32_t flags;            /* +16 */
    uint16_t gain_q8[3];       /* +20 */
    uint16_t pad_g;            /* +26 */
    int16_t  mtx2[9];          /* +28 */
    uint16_t pad_m;            /* +46 */
    uint16_t gamma[3][49];     /* +48 (294 B) */
    uint16_t pad_gam;          /* +342 */
    uint8_t  chroma4q[32];     /* +344 */
    uint8_t  enh_en;           /* +376 */
    uint8_t  enh8[8];          /* +377 */
    uint8_t  vph_cabc_en;      /* +385 */
    uint8_t  vph_cabc_mode;    /* +386 */
    uint8_t  vph_cabc_p4[4];   /* +387 */
    uint8_t  vph_cabc_sub_en;  /* +391 */
    uint8_t  vph_cabc_sub6[6]; /* +392 ([0..1]=thr LE, [2..5]=sub_p4[0..3]) */
    int16_t  ycc2rgb[9];       /* +398 */

    /* +416..: CP-owned telemetry & stock cache (32 B cache-line aligned) */
    uint32_t evf_active;          /* +416 */
    uint32_t stock_valid_mask;    /* +420 */
    uint32_t applied_seq;         /* +424 */
    uint32_t ipc_hits;            /* +428 */
    uint32_t dbg_lcd_732c;        /* +432 */
    uint32_t dbg_evf_732c;        /* +436 */
    uint32_t hook_hits[12];       /* +440..487 */
    uint8_t  stock_gain[3];       /* +488 */
    uint8_t  stock_enh_en;        /* +491 */
    uint8_t  stock_enh8[8];       /* +492 */
    uint8_t  stock_chroma4q[32];  /* +500 */
    uint8_t  stock_cabc_en;       /* +532 */
    uint8_t  stock_cabc_mode;     /* +533 */
    uint8_t  stock_cabc_p4[4];    /* +534 */
    uint8_t  stock_cabc_sub_en;   /* +538 */
    uint8_t  pad_sc;              /* +539 */
    uint8_t  stock_cabc_sub6[6];  /* +540 */
    uint16_t stock_mtx2[9];       /* +546 */
    uint16_t stock_ycc2rgb[9];    /* +564 */
    uint16_t stock_gamma[3][49];  /* +582..875 */
    uint32_t dbg_mmio_7328;       /* +876..879 */
    uint32_t dbg_mmio_7300[6];    /* +880..903: live 0xF42A7300..0xF42A7314 */
};

_Static_assert(sizeof(struct a1_dcal_profile) == DCAL_PROFILE_SIZE, "a1_dcal_profile size");
_Static_assert(sizeof(struct a1_dcal_file) == DCAL_FILE_SIZE, "a1_dcal_file size");
_Static_assert(__builtin_offsetof(struct a1_dcal_profile, vph_cabc_en) == 382u, "vph_cabc_en off");
_Static_assert(__builtin_offsetof(struct a1_dcal_profile, vph_cabc_sub_thr) == 394u, "vph_cabc_sub_thr off");
_Static_assert(__builtin_offsetof(struct a1_dcal_profile, ycc2rgb) == 396u, "ycc2rgb off");
_Static_assert(__builtin_offsetof(struct a1_dcal_cp_state, flags) == 16u, "cp_state flags off");
_Static_assert(__builtin_offsetof(struct a1_dcal_cp_state, evf_active) == 416u, "cp_state evf_active off");
_Static_assert(sizeof(struct a1_dcal_cp_state) <= 4096u, "cp_state fits 4 KiB page");

#endif /* A1_DCAL_PROTO_H */
