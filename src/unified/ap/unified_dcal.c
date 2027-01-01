/* SPDX-License-Identifier: GPL-3.0-or-later
 * AP-side DCL3 v3 LCD Color Calibration module for Sony ILCE-1 (Gen-1) 4.00.
 * - Loads optional 864 B 'DCL3' v3 DCAL.BIN from card root (zero NOR / eMMC writes).
 * - Pure RAM CP Page 5 (0x0011A000 RX + 0x0011B000 RW seqlock state).
 * - Zero overhead and zero hooks installed when DCAL.BIN is absent.
 * - Strictly ignores DCAL_F_DSI_WRCABC and never touches 0xF42A7218.
 */
#include "unified_dcal.h"

#ifndef A1_DCAL_HOST_TEST
#include "dcal_blob.h"

extern void *memset(void *dst, int c, unsigned long n);
extern void *memcpy(void *dst, const void *src, unsigned long n);
extern int a1_card_input(const char *name, void *out, u32 limit);
extern int a1_sound_card_ready(int live);
#endif

static u16 dcal_get16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static i16 dcal_gets16(const u8 *p) {
    return (i16)dcal_get16(p);
}

static u32 dcal_get32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void dcal_put32(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static u32 dcal_crc32_ieee(const u8 *p, u32 n) {
    u32 c = ~0u;
    for (u32 i = 0u; i < n; ++i) {
        c ^= p[i];
        for (u32 b = 0u; b < 8u; ++b) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

static void dcal_profile_identity(struct a1_dcal_profile *p) {
    static const i16 k_bt709[9] = { 256, 256, 256, 0, -48, 475, 403, -120, 0 };
    p->flags = 0u;
    p->gain_q8[0] = 256u;
    p->gain_q8[1] = 256u;
    p->gain_q8[2] = 256u;
    for (u32 i = 0u; i < 9u; ++i) {
        p->mtx2[i] = (i == 0u || i == 4u || i == 8u) ? 512 : 0;
    }
    for (u32 c = 0u; c < 3u; ++c) {
        for (u32 i = 0u; i < 49u; ++i) {
            p->gamma[c][i] = 1024u;
        }
    }
    p->pad0 = 0u;
    for (u32 i = 0u; i < 16u; ++i) p->name[i] = 0;
    for (u32 i = 0u; i < 32u; ++i) p->chroma4q[i] = ((i & 15u) < 8u) ? 0x40u : 0x00u;
    p->enh_en = 0u;
    for (u32 i = 0u; i < 8u; ++i) p->enh8[i] = 0u;
    p->dsi_wrcabc = 0u;
    p->vph_cabc_en = 0u;
    p->vph_cabc_mode = 0u;
    p->vph_cabc_p4[0] = 0x00u;
    p->vph_cabc_p4[1] = 0x00u;
    p->vph_cabc_p4[2] = 0x10u;
    p->vph_cabc_p4[3] = 0x20u;
    p->vph_cabc_sub_en = 1u;
    p->vph_cabc_sub_p4[0] = 5u;
    p->vph_cabc_sub_p4[1] = 5u;
    p->vph_cabc_sub_p4[2] = 1u;
    p->vph_cabc_sub_p4[3] = 3u;
    p->pad1 = 0u;
    p->vph_cabc_sub_thr = 0u;
    for (u32 i = 0u; i < 9u; ++i) p->ycc2rgb[i] = k_bt709[i];
    p->pad2[0] = 0u;
    p->pad2[1] = 0u;
}

int a1_dcal_parse(const u8 *bytes, u32 len, struct a1_dcal_profile *out_lcd, u32 *out_master) {
    if (!bytes || !out_lcd || len != DCAL_FILE_SIZE) return -1;
    if (dcal_get32(bytes + 0u) != DCAL_FILE_MAGIC) return -1;
    if (dcal_get32(bytes + 4u) != DCAL_FILE_VERSION) return -1;
    if (dcal_get32(bytes + 8u) != DCAL_FILE_SIZE) return -1;
    if (dcal_get32(bytes + 12u) != dcal_crc32_ieee(bytes + 16u, DCAL_FILE_SIZE - 16u)) return -1;

    u32 master = dcal_get32(bytes + 16u) ? 1u : 0u;
    const u8 *lp = bytes + 32u;
    struct a1_dcal_profile tmp;
    dcal_profile_identity(&tmp);

    u32 raw_flags = dcal_get32(lp + 0u);
    if ((raw_flags & ~DCAL_F_VALID_MASK) != 0u) return -1;
    tmp.flags = raw_flags;

    if (tmp.flags & DCAL_F_GAIN) {
        for (u32 c = 0u; c < 3u; ++c) {
            u16 g = dcal_get16(lp + 4u + c * 2u);
            if (g < 1u || g > 512u) return -1;
            tmp.gain_q8[c] = g;
        }
    }
    if (tmp.flags & DCAL_F_MTX2) {
        for (u32 i = 0u; i < 9u; ++i) {
            i16 m = dcal_gets16(lp + 10u + i * 2u);
            if (m < -1024 || m > 1023) return -1;
            tmp.mtx2[i] = m;
        }
    }
    if (tmp.flags & (DCAL_F_GAMMA_DIRECT | DCAL_F_GAMMA_SCALE)) {
        for (u32 c = 0u; c < 3u; ++c) {
            for (u32 i = 0u; i < 49u; ++i) {
                u16 gv = dcal_get16(lp + 28u + (c * 49u + i) * 2u);
                if (gv > 2047u) return -1;
                tmp.gamma[c][i] = gv;
            }
        }
    }
    tmp.pad0 = 0u;
    for (u32 i = 0u; i < 16u; ++i) tmp.name[i] = (char)lp[324u + i];
    tmp.name[15] = 0;

    if (tmp.flags & DCAL_F_CHROMA4Q_CUSTOM) {
        for (u32 i = 0u; i < 32u; ++i) tmp.chroma4q[i] = lp[340u + i];
    }
    if (tmp.flags & DCAL_F_ENH8_CUSTOM) {
        tmp.enh_en = lp[372u] ? 1u : 0u;
        for (u32 i = 0u; i < 8u; ++i) tmp.enh8[i] = lp[373u + i];
    }
    if (tmp.flags & DCAL_F_DSI_WRCABC) {
        tmp.dsi_wrcabc = lp[381u];
    }
    if (tmp.flags & DCAL_F_VPH_CABC_CUSTOM) {
        if (lp[382u] > 1u || lp[383u] > 7u || lp[384u] > 7u ||
            lp[385u] > 63u || lp[386u] > 63u || lp[387u] > 63u) return -1;
        tmp.vph_cabc_en = lp[382u];
        tmp.vph_cabc_mode = lp[383u];
        for (u32 i = 0u; i < 4u; ++i) tmp.vph_cabc_p4[i] = lp[384u + i];
    }
    if (tmp.flags & DCAL_F_VPH_CABC_SUB) {
        u16 thr = dcal_get16(lp + 394u);
        if (lp[388u] > 1u || lp[389u] > 7u || lp[390u] > 7u ||
            lp[391u] > 3u || lp[392u] > 3u || thr > 511u) return -1;
        tmp.vph_cabc_sub_en = lp[388u];
        for (u32 i = 0u; i < 4u; ++i) tmp.vph_cabc_sub_p4[i] = lp[389u + i];
        tmp.vph_cabc_sub_thr = thr;
    }
    if (tmp.flags & DCAL_F_YCC2RGB_CUSTOM) {
        for (u32 i = 0u; i < 9u; ++i) {
            i16 m = dcal_gets16(lp + 396u + i * 2u);
            if (m < -1024 || m > 1023) return -1;
            tmp.ycc2rgb[i] = m;
        }
    }

    *out_lcd = tmp;
    if (out_master) *out_master = master;
    return 0;
}

#ifndef A1_DCAL_HOST_TEST

#define DCAL_CFG_OFFSET  __builtin_offsetof(struct a1_dcal_cp_state, flags)
#define DCAL_CFG_BYTES   (__builtin_offsetof(struct a1_dcal_cp_state, evf_active) - DCAL_CFG_OFFSET)
#define DCAL_APPLIED_OFF __builtin_offsetof(struct a1_dcal_cp_state, applied_seq)
#define DCAL_TELEM_OFF   __builtin_offsetof(struct a1_dcal_cp_state, evf_active)
#define DCAL_TELEM_BYTES (sizeof(struct a1_dcal_cp_state) - DCAL_TELEM_OFF)

#define DCAL_DIAG_MAGIC  0x4443414Cu /* "LCAD" LE */
#define DCAL_DIAG_VER    2u

struct a1_dcal_diag {
    u32 magic;            /* +0 */
    u32 version;          /* +4 */
    u32 card_done;        /* +8 */
    i32 card_n;           /* +12 */
    u32 valid;            /* +16 */
    u32 enabled;          /* +20 */
    u32 cp_installed;     /* +24 */
    u32 fault;            /* +28 */
    i32 install_step;     /* +32 */
    u32 obs_pte;          /* +36 */
    u32 obs_site;         /* +40 */
    u32 ipc_seq;          /* +44 */
    u32 cp_read_ok;       /* +48 */
    u32 evf_active;       /* +52 */
    u32 stock_valid_mask; /* +56 */
    u32 applied_seq;      /* +60 */
    u32 ipc_hits;         /* +64 */
    u32 dbg_lcd_732c;     /* +68 */
    u32 dbg_mmio_7328;    /* +72 */
    u8  stock_gain[3];    /* +76..78 */
    u8  pad0;             /* +79 */
    u32 hook_hits[12];    /* +80..127 */
    u16 stock_mtx2[9];       /* +128..145 */
    u16 stock_gam_key[3][7]; /* +146..187: nodes {0,8,15,23,27,36,40} */
    u32 dbg_mmio_7300[6];    /* +188..211: 0xF42A7300..0xF42A7314 */
};
_Static_assert(sizeof(struct a1_dcal_diag) == 212u, "a1_dcal_diag size");

static inline long dcal_sc6(long nr, long a0, long a1, long a2, long a3, long a4, long a5) {
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
    return x0;
}

static struct a1_dcal_profile  g_dcal_lcd;
static struct a1_dcal_cp_state g_dcal_stage;
static u8  g_dcal_card_buf[DCAL_FILE_SIZE + 1u];
static u8  g_dcal_verify_buf[4096];
static u8  g_dcal_telem_buf[DCAL_TELEM_BYTES];

static u32 g_dcal_card_done;
static i32 g_dcal_card_n;
static u32 g_dcal_card_tries;
static u32 g_dcal_valid;
static u32 g_dcal_enabled;
static u32 g_dcal_dirty;
static u32 g_dcal_suspended;
static u32 g_dcal_cp_installed;
static u32 g_dcal_cp_tries;
static u32 g_dcal_push_tries;
static u32 g_dcal_fault;
static i32 g_dcal_install_step;
static u32 g_dcal_diag_obs_pte;
static u32 g_dcal_diag_obs_site;
static u32 g_dcal_cfg_seq;
static u32 g_dcal_ipc_seq;
static u64 g_dcal_next_try_ns;

static void dcal_write_diag(int read_cp) {
    struct a1_dcal_diag dg;
    memset(&dg, 0, sizeof(dg));
    dg.magic = DCAL_DIAG_MAGIC;
    dg.version = DCAL_DIAG_VER;
    dg.card_done = g_dcal_card_done;
    dg.card_n = g_dcal_card_n;
    dg.valid = g_dcal_valid;
    dg.enabled = g_dcal_enabled;
    dg.cp_installed = __atomic_load_n(&g_dcal_cp_installed, __ATOMIC_ACQUIRE);
    dg.fault = g_dcal_fault;
    dg.install_step = g_dcal_install_step;
    dg.obs_pte = g_dcal_diag_obs_pte;
    dg.obs_site = g_dcal_diag_obs_site;
    dg.ipc_seq = g_dcal_ipc_seq;

    if (read_cp && ubus_dma_is_ready() &&
        ubus_read_cp_ro(DCAL_CP_STATE_VA + DCAL_TELEM_OFF, g_dcal_telem_buf, DCAL_TELEM_BYTES)) {
        dg.cp_read_ok = 1u;
        const u8 *t = g_dcal_telem_buf;
        dg.evf_active       = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, evf_active) - DCAL_TELEM_OFF));
        dg.stock_valid_mask = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, stock_valid_mask) - DCAL_TELEM_OFF));
        dg.applied_seq      = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, applied_seq) - DCAL_TELEM_OFF));
        dg.ipc_hits         = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, ipc_hits) - DCAL_TELEM_OFF));
        dg.dbg_lcd_732c     = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, dbg_lcd_732c) - DCAL_TELEM_OFF));
        dg.dbg_mmio_7328    = dcal_get32(t + (__builtin_offsetof(struct a1_dcal_cp_state, dbg_mmio_7328) - DCAL_TELEM_OFF));
        memcpy(dg.stock_gain, t + (__builtin_offsetof(struct a1_dcal_cp_state, stock_gain) - DCAL_TELEM_OFF), 3u);
        memcpy(dg.hook_hits, t + (__builtin_offsetof(struct a1_dcal_cp_state, hook_hits) - DCAL_TELEM_OFF), sizeof(dg.hook_hits));
        memcpy(dg.stock_mtx2, t + (__builtin_offsetof(struct a1_dcal_cp_state, stock_mtx2) - DCAL_TELEM_OFF), sizeof(dg.stock_mtx2));
        static const u8 k_gam_nodes[7] = { 0u, 8u, 15u, 23u, 27u, 36u, 40u };
        const u32 gam_base = __builtin_offsetof(struct a1_dcal_cp_state, stock_gamma) - DCAL_TELEM_OFF;
        for (u32 c = 0u; c < 3u; ++c) {
            for (u32 k = 0u; k < 7u; ++k) {
                dg.stock_gam_key[c][k] = dcal_get16(t + gam_base + (c * 49u + (u32)k_gam_nodes[k]) * 2u);
            }
        }
        memcpy(dg.dbg_mmio_7300, t + (__builtin_offsetof(struct a1_dcal_cp_state, dbg_mmio_7300) - DCAL_TELEM_OFF), sizeof(dg.dbg_mmio_7300));
    }

    static const char TMP[] = "/tmp_wbshd/a1-dcal-diag.tmp";
    static const char DST[] = "/tmp_wbshd/a1-dcal-diag.bin";
    long fd = dcal_sc6(56L, -100L, (long)TMP, 0x241L, 0644L, 0L, 0L);
    if (fd >= 0L) {
        (void)dcal_sc6(64L, fd, (long)&dg, (long)sizeof(dg), 0L, 0L, 0L);
        (void)dcal_sc6(57L, fd, 0L, 0L, 0L, 0L, 0L);
        (void)dcal_sc6(38L, -100L, (long)TMP, -100L, (long)DST, 0L, 0L);
    }
}

static void dcal_pack_stage(const struct a1_dcal_profile *p, u32 enable) {
    struct a1_dcal_cp_state *s = &g_dcal_stage;
    memset(s, 0, sizeof(*s));
    s->magic = DCAL_FILE_MAGIC;
    s->version = DCAL_FILE_VERSION;
    u32 raw = p->flags & (DCAL_F_VALID_MASK & ~DCAL_F_DSI_WRCABC);
    s->flags = (enable && (raw & DCAL_F_ENABLE) && !(raw & DCAL_F_BYPASS)) ? raw : 0u;
    for (u32 c = 0u; c < 3u; ++c) s->gain_q8[c] = p->gain_q8[c];
    for (u32 i = 0u; i < 9u; ++i) s->mtx2[i] = p->mtx2[i];
    for (u32 c = 0u; c < 3u; ++c) {
        for (u32 i = 0u; i < 49u; ++i) s->gamma[c][i] = p->gamma[c][i];
    }
    memcpy(s->chroma4q, p->chroma4q, 32u);
    s->enh_en = p->enh_en;
    memcpy(s->enh8, p->enh8, 8u);
    s->vph_cabc_en = p->vph_cabc_en;
    s->vph_cabc_mode = p->vph_cabc_mode;
    memcpy(s->vph_cabc_p4, p->vph_cabc_p4, 4u);
    s->vph_cabc_sub_en = p->vph_cabc_sub_en;
    s->vph_cabc_sub6[0] = (u8)(p->vph_cabc_sub_thr & 0xFFu);
    s->vph_cabc_sub6[1] = (u8)((p->vph_cabc_sub_thr >> 8) & 0x01u);
    for (u32 i = 0u; i < 4u; ++i) s->vph_cabc_sub6[2u + i] = p->vph_cabc_sub_p4[i];
    for (u32 i = 0u; i < 9u; ++i) s->ycc2rgb[i] = p->ycc2rgb[i];
}

static int dcal_read_u32_eq(u32 va, u32 expected) {
    u32 got = 0u;
    return ubus_read_cp_u32(va, &got) && got == expected;
}

static int dcal_send_apply_ipc(u32 *out_req_seq) {
    u32 req = ++g_dcal_ipc_seq;
    if (req == 0u) req = ++g_dcal_ipc_seq;
    u8 msg[DCAL_IPC_LEN];
    memset(msg, 0, sizeof(msg));
    msg[0] = DCAL_IPC_TAG;
    msg[1] = 'D';
    msg[2] = 'C';
    msg[3] = 'L';
    msg[4] = '3';
    msg[5] = DCAL_IPC_OP_APPLY;
    dcal_put32(msg + 8u, req);
    if (out_req_seq) *out_req_seq = req;
    return ubus_uipc_send_raw(msg, DCAL_IPC_LEN);
}

/* Returns 0 on CP ACK (applied_seq == req_seq), -1 on DMA/IPC error, -2 on ACK timeout. */
static int dcal_cp_push_profile_dma(u32 enable, u32 wait_ms, u32 *out_req_seq) {
    dcal_pack_stage(&g_dcal_lcd, enable);
    u32 odd_seq = (g_dcal_cfg_seq + 1u) | 1u;
    u8 seq_buf[4];
    dcal_put32(seq_buf, odd_seq);
    if (ubus_uipc_write_buf(DCAL_CP_STATE_VA + 8u, seq_buf, 4u) != 0) return -1;

    const u8 *cfg_src = ((const u8 *)&g_dcal_stage) + DCAL_CFG_OFFSET;
    if (ubus_uipc_write_buf(DCAL_CP_STATE_VA + DCAL_CFG_OFFSET, cfg_src, DCAL_CFG_BYTES) != 0) return -1;

    u32 even_seq = odd_seq + 1u;
    dcal_put32(seq_buf, even_seq);
    if (ubus_uipc_write_buf(DCAL_CP_STATE_VA + 8u, seq_buf, 4u) != 0) return -1;
    g_dcal_cfg_seq = even_seq;

    u32 req_seq = 0u;
    int rc = dcal_send_apply_ipc(&req_seq);
    if (out_req_seq) *out_req_seq = req_seq;
    if (rc != 0) return -1;
    if (req_seq != 0u) {
        u32 acked = 0u;
        for (u32 w = 0u; w < wait_ms; ++w) {
            u32 applied = 0u;
            if (ubus_read_cp_u32(DCAL_CP_STATE_VA + DCAL_APPLIED_OFF, &applied) && applied == req_seq) {
                acked = 1u;
                break;
            }
            ubus_sleep_us(1000u);
        }
        if (!acked) return -2;
    }
    return 0;
}

static int dcal_all_sites_match(int want_patched, u32 *out_bad_idx) {
    for (u32 i = 0u; i < DCAL_SITE_COUNT; ++i) {
        u32 expect = want_patched ? g_dcal_sites[i].branch : g_dcal_sites[i].expected;
        if (!dcal_read_u32_eq(g_dcal_sites[i].pc, expect)) {
            if (out_bad_idx) *out_bad_idx = i;
            return 0;
        }
    }
    return 1;
}

static int dcal_cp_install(void) {
    int opened_tmp = 0;
    if (!ubus_dma_is_ready()) {
        if (!ubus_dma_setup()) {
            g_dcal_install_step = -1;
            dcal_write_diag(0);
            return 0;
        }
        opened_tmp = 1;
    }
    (void)ubus_uipc_setup(1ull);
    int ok = 0;
    int read_cp_diag = 0;
    if (ubus_verify_cp_identity_and_stage1(0, 0, 0) != 0) {
        g_dcal_install_step = -2;
        goto done;
    }

    /* Reuse already-attached CP Page 5 across RAM-surviving suspend. */
    if (dcal_read_u32_eq(DCAL_CP_STATE_VA, DCAL_FILE_MAGIC) &&
        dcal_read_u32_eq(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_EXEC) &&
        dcal_all_sites_match(1, 0)) {
        u32 cur_seq = 0u;
        if (ubus_read_cp_u32(DCAL_CP_STATE_VA + 8u, &cur_seq)) {
            g_dcal_cfg_seq = cur_seq & ~1u;
        }
        __atomic_store_n(&g_dcal_cp_installed, 1u, __ATOMIC_RELEASE);
        read_cp_diag = 1;
        int push_rc = dcal_cp_push_profile_dma(g_dcal_enabled, 25u, 0);
        if (push_rc == 0) {
            __atomic_store_n(&g_dcal_dirty, 0u, __ATOMIC_RELEASE);
            g_dcal_push_tries = 0u;
            g_dcal_install_step = 101;
        } else {
            /* Keep dirty=1 so owner tick retries with backoff if CP missed/delayed ACK. */
            __atomic_store_n(&g_dcal_dirty, 1u, __ATOMIC_RELEASE);
            g_dcal_install_step = (push_rc == -2) ? -12 : -13;
        }
        ok = 1;
        goto done;
    }

    /* Fresh install: strict preimage + zeroed BOOT_GAP Page 5/6 checks. */
    u32 bad_site = 0u;
    if (!dcal_all_sites_match(0, &bad_site)) {
        g_dcal_diag_obs_site = bad_site;
        g_dcal_install_step = -3;
        goto done;
    }
    u32 obs_pte = 0u;
    if (!ubus_read_cp_u32(DCAL_CP_L2_PTE_VA, &obs_pte) || obs_pte != DCAL_CP_L2_PTE_STOCK) {
        g_dcal_diag_obs_pte = obs_pte;
        g_dcal_install_step = -4;
        goto done;
    }
    u32 nz = 1u;
    if (!ubus_count_nonzero_range(DCAL_CP_CODE_VA, 4096u, &nz) || nz != 0u) {
        g_dcal_install_step = -5;
        goto done;
    }
    if (!ubus_count_nonzero_range(DCAL_CP_STATE_VA, 4096u, &nz) || nz != 0u) {
        g_dcal_install_step = -6;
        goto done;
    }

    /* 1. Initialize RW state page with flags=0 (safe passthrough until armed). */
    dcal_pack_stage(&g_dcal_lcd, 0u);
    if (ubus_uipc_write_buf(DCAL_CP_STATE_VA, (const u8 *)&g_dcal_stage, sizeof(g_dcal_stage)) != 0) {
        g_dcal_install_step = -7;
        goto done;
    }

    /* 2. Load RX code page and verify FNV1a-64 readback. */
    if (ubus_uipc_write_buf(DCAL_CP_CODE_VA, g_dcal_cp_bin, DCAL_CP_BIN_LEN) != 0) {
        (void)ubus_uipc_zero_range(DCAL_CP_STATE_VA, 4096u, 0);
        g_dcal_install_step = -8;
        goto done;
    }
    if (!ubus_read_cp_ro(DCAL_CP_CODE_VA, g_dcal_verify_buf, DCAL_CP_BIN_LEN) ||
        ubus_fnv1a_64(g_dcal_verify_buf, DCAL_CP_BIN_LEN) != DCAL_CP_BIN_FNV64) {
        (void)ubus_uipc_zero_range(DCAL_CP_CODE_VA, 4096u, 0);
        (void)ubus_uipc_zero_range(DCAL_CP_STATE_VA, 4096u, 0);
        g_dcal_install_step = -9;
        goto done;
    }

    /* 3. Flip L2 PTE 0x015E0068: RW -> RX. */
    u32 res = 99u;
    if (ubus_uipc_cas_u32(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_STOCK, DCAL_CP_L2_PTE_EXEC, &res) != 0 ||
        res != 0u || !dcal_read_u32_eq(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_EXEC)) {
        (void)ubus_uipc_zero_range(DCAL_CP_CODE_VA, 4096u, 0);
        (void)ubus_uipc_zero_range(DCAL_CP_STATE_VA, 4096u, 0);
        g_dcal_install_step = -10;
        goto done;
    }

    /* 4. Patch all 13 sites with strict reverse rollback on any failure. */
    u32 installed = 0u;
    for (u32 i = 0u; i < DCAL_SITE_COUNT; ++i) {
        res = 99u;
        if (ubus_uipc_cas_u32(g_dcal_sites[i].pc, g_dcal_sites[i].expected,
                              g_dcal_sites[i].branch, &res) != 0 || res != 0u) {
            g_dcal_diag_obs_site = i;
            g_dcal_install_step = -11;
            u32 obs = 0u;
            if (!ubus_read_cp_u32(g_dcal_sites[i].pc, &obs) || obs != g_dcal_sites[i].expected) {
                /* Ambiguous site state: fail closed without freeing executable code. */
                g_dcal_fault = 1u;
                goto done;
            }
            while (installed > 0u) {
                --installed;
                u32 r2 = 99u;
                if (ubus_uipc_cas_u32(g_dcal_sites[installed].pc, g_dcal_sites[installed].branch,
                                      g_dcal_sites[installed].expected, &r2) != 0 || r2 != 0u) {
                    g_dcal_fault = 1u;
                    goto done;
                }
            }
            u32 r3 = 99u;
            (void)ubus_uipc_cas_u32(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_EXEC, DCAL_CP_L2_PTE_STOCK, &r3);
            if (dcal_read_u32_eq(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_STOCK)) {
                (void)ubus_uipc_zero_range(DCAL_CP_CODE_VA, 4096u, 0);
                (void)ubus_uipc_zero_range(DCAL_CP_STATE_VA, 4096u, 0);
            }
            goto done;
        }
        ++installed;
    }

    __atomic_store_n(&g_dcal_cp_installed, 1u, __ATOMIC_RELEASE);
    g_dcal_cfg_seq = 0u;
    read_cp_diag = 1;
    int push_rc = dcal_cp_push_profile_dma(g_dcal_enabled, 25u, 0);
    if (push_rc == 0) {
        __atomic_store_n(&g_dcal_dirty, 0u, __ATOMIC_RELEASE);
        g_dcal_push_tries = 0u;
        g_dcal_install_step = 100;
    } else {
        __atomic_store_n(&g_dcal_dirty, 1u, __ATOMIC_RELEASE);
        g_dcal_install_step = (push_rc == -2) ? -12 : -13;
    }
    ok = 1;

done:
    dcal_write_diag(read_cp_diag);
    if (opened_tmp && !uai_needs_dma_bus()) {
        ubus_dma_teardown();
    }
    return ok;
}

int udcal_cp_ensure_installed(void) {
    if (!__atomic_load_n(&g_dcal_valid, __ATOMIC_ACQUIRE) || g_dcal_fault) return 0;
    int ok = dcal_cp_install();
    if (ok) {
        g_dcal_cp_tries = 0u;
    }
    return ok;
}

void udcal_cp_uninstall_clean(void) {
    if (!__atomic_load_n(&g_dcal_cp_installed, __ATOMIC_ACQUIRE)) return;
    int opened_tmp = 0;
    if (!ubus_dma_is_ready()) {
        if (!ubus_dma_setup()) return;
        opened_tmp = 1;
    }

    /* 1. Restore stock LCD registers live before detaching hooks (retry once on ACK timeout). */
    int restore_rc = dcal_cp_push_profile_dma(0u, 50u, 0);
    if (restore_rc == -2) {
        restore_rc = dcal_cp_push_profile_dma(0u, 50u, 0);
    }

    /* 2. Reverse-restore all 13 hook sites and verify every site matches stock. */
    u32 res = 0u;
    for (u32 i = DCAL_SITE_COUNT; i > 0u; --i) {
        const struct a1_dcal_site *st = &g_dcal_sites[i - 1u];
        (void)ubus_uipc_cas_u32(st->pc, st->branch, st->expected, &res);
    }
    if (!dcal_all_sites_match(0, 0)) {
        g_dcal_fault = 1u;
        goto done;
    }

    /* If CP never acknowledged stock restore, fail closed: keep code page executable/intact
     * so any delayed in-flight IPC cannot fault on zeroed or non-executable memory.
     */
    if (restore_rc != 0) {
        g_dcal_install_step = -14;
        g_dcal_fault = 1u;
        goto done;
    }

    /* 3. Restore Page 5 L2 PTE to RW and clear code/state RAM pages. */
    (void)ubus_uipc_cas_u32(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_EXEC, DCAL_CP_L2_PTE_STOCK, &res);
    if (!dcal_read_u32_eq(DCAL_CP_L2_PTE_VA, DCAL_CP_L2_PTE_STOCK)) {
        g_dcal_fault = 1u;
        goto done;
    }
    (void)ubus_uipc_zero_range(DCAL_CP_CODE_VA, 4096u, 0);
    (void)ubus_uipc_zero_range(DCAL_CP_STATE_VA, 4096u, 0);

done:
    __atomic_store_n(&g_dcal_cp_installed, 0u, __ATOMIC_RELEASE);
    dcal_write_diag(1);
    if (opened_tmp && !uai_needs_dma_bus()) {
        ubus_dma_teardown();
    }
}

void udcal_reset(void) {
    g_dcal_card_done = 0u;
    g_dcal_card_n = 0;
    g_dcal_card_tries = 0u;
    g_dcal_valid = 0u;
    g_dcal_enabled = 0u;
    g_dcal_dirty = 0u;
    g_dcal_suspended = 0u;
    g_dcal_cp_installed = 0u;
    g_dcal_cp_tries = 0u;
    g_dcal_push_tries = 0u;
    g_dcal_fault = 0u;
    g_dcal_install_step = 0;
    g_dcal_diag_obs_pte = 0u;
    g_dcal_diag_obs_site = 0u;
    g_dcal_cfg_seq = 0u;
    g_dcal_ipc_seq = 0u;
    g_dcal_next_try_ns = 0ull;
}

void udcal_detach(void) {
    __atomic_store_n(&g_dcal_suspended, 1u, __ATOMIC_RELEASE);
}

void udcal_pause_for_suspend(void) {
    /* Zero CP / PCIe / DMA traffic at power-off boundary. */
    __atomic_store_n(&g_dcal_suspended, 1u, __ATOMIC_RELEASE);
}

void udcal_on_cp_cold_reload(void) {
    __atomic_store_n(&g_dcal_cp_installed, 0u, __ATOMIC_RELEASE);
    g_dcal_cp_tries = 0u;
    g_dcal_push_tries = 0u;
    g_dcal_cfg_seq = 0u;
    g_dcal_ipc_seq = 0u;
    if (g_dcal_valid) g_dcal_dirty = 1u;
    dcal_write_diag(0);
}

void udcal_resume_from_suspend(void) {
    __atomic_store_n(&g_dcal_suspended, 0u, __ATOMIC_RELEASE);
    g_dcal_next_try_ns = 0ull;
    g_dcal_push_tries = 0u;
    if (g_dcal_valid) g_dcal_dirty = 1u;
}

int udcal_is_available(void) {
    return __atomic_load_n(&g_dcal_valid, __ATOMIC_ACQUIRE) ? 1 : 0;
}

u32 udcal_get_enabled(void) {
    return __atomic_load_n(&g_dcal_enabled, __ATOMIC_ACQUIRE);
}

int udcal_set_enabled(u32 on) {
    if (!__atomic_load_n(&g_dcal_valid, __ATOMIC_ACQUIRE)) return 0;
    __atomic_store_n(&g_dcal_enabled, on ? 1u : 0u, __ATOMIC_RELEASE);
    g_dcal_push_tries = 0u;
    g_dcal_next_try_ns = 0ull;
    __atomic_store_n(&g_dcal_dirty, 1u, __ATOMIC_RELEASE);
    return 1;
}

void udcal_owner_tick(u64 now_ns, int test_mode) {
    if (test_mode || __atomic_load_n(&g_dcal_suspended, __ATOMIC_ACQUIRE)) return;

    if (!g_dcal_card_done) {
        if (now_ns < g_dcal_next_try_ns || !a1_sound_card_ready(1)) return;
        int n = a1_card_input("DCAL.BIN", g_dcal_card_buf, sizeof(g_dcal_card_buf));
        g_dcal_card_n = n;
        if (n == (int)DCAL_FILE_SIZE) {
            u32 master = 0u;
            if (a1_dcal_parse(g_dcal_card_buf, (u32)n, &g_dcal_lcd, &master) == 0) {
                __atomic_store_n(&g_dcal_valid, 1u, __ATOMIC_RELEASE);
                __atomic_store_n(&g_dcal_enabled, master, __ATOMIC_RELEASE);
                __atomic_store_n(&g_dcal_dirty, 1u, __ATOMIC_RELEASE);
            }
            g_dcal_card_done = 1u;
            dcal_write_diag(0);
        } else if (n >= 0) {
            g_dcal_card_done = 1u;
            dcal_write_diag(0);
        } else {
            ++g_dcal_card_tries;
            if (g_dcal_card_tries >= 6u) {
                g_dcal_card_done = 1u;
                dcal_write_diag(0);
            } else {
                g_dcal_next_try_ns = now_ns + 500000000ull;
            }
        }
        return;
    }

    if (!g_dcal_valid || g_dcal_fault) return;

    if (!__atomic_load_n(&g_dcal_cp_installed, __ATOMIC_ACQUIRE)) {
        if (g_dcal_cp_tries >= 5u || now_ns < g_dcal_next_try_ns || uprecap_is_busy()) return;
        ++g_dcal_cp_tries;
        if (dcal_cp_install()) {
            g_dcal_cp_tries = 0u;
            if (__atomic_load_n(&g_dcal_dirty, __ATOMIC_ACQUIRE)) {
                g_dcal_next_try_ns = now_ns + 500000000ull;
            }
        } else {
            g_dcal_next_try_ns = now_ns + 1000000000ull;
        }
        return;
    }

    if (__atomic_load_n(&g_dcal_dirty, __ATOMIC_ACQUIRE) && now_ns >= g_dcal_next_try_ns && !uprecap_is_busy()) {
        int opened_tmp = 0;
        if (!ubus_dma_is_ready()) {
            if (!ubus_dma_setup()) return;
            opened_tmp = 1;
        }
        int push_rc = dcal_cp_push_profile_dma(g_dcal_enabled, 25u, 0);
        if (push_rc == 0) {
            __atomic_store_n(&g_dcal_dirty, 0u, __ATOMIC_RELEASE);
            g_dcal_push_tries = 0u;
            if (g_dcal_install_step < 0) g_dcal_install_step = 100;
        } else {
            ++g_dcal_push_tries;
            g_dcal_install_step = (push_rc == -2) ? -12 : -13;
            if (g_dcal_push_tries >= 5u) {
                __atomic_store_n(&g_dcal_dirty, 0u, __ATOMIC_RELEASE);
            } else {
                g_dcal_next_try_ns = now_ns + 500000000ull;
            }
        }
        dcal_write_diag(1);
        if (opened_tmp && !uai_needs_dma_bus()) {
            ubus_dma_teardown();
        }
    }
}

#endif /* A1_DCAL_HOST_TEST */
