/* SPDX-License-Identifier: GPL-3.0-or-later
 * CP Page 5 (0x0011A000) DCL3 v3 LCD Color Calibration runtime for Sony ILCE-1 4.00.
 * Pure RAM, zero NOR writes, never touches 0xF42A7218 (backlight mute) or MIPI DSI.
 */
#include "dcal_proto.h"

#ifdef A1_DCAL_HOST_TEST
extern struct a1_dcal_cp_state g_dcal_host_state;
extern uint32_t g_dcal_host_732c;
extern void host_wr_gain(uint32_t r, uint32_t g, uint32_t b, uint32_t phys_ch);
extern void host_wr_mtx2(const uint16_t *mtx9, uint32_t phys_ch);
extern void host_wr_gamma(const uint16_t *gam49x3, uint32_t phys_ch);
extern void host_wr_chroma4q(const uint8_t *c32, uint32_t phys_ch);
extern void host_wr_enh_en(uint32_t en, uint32_t phys_ch);
extern void host_wr_enh8(const uint8_t *p8, uint32_t phys_ch);
extern void host_wr_cabc_en(uint32_t en, uint32_t phys_ch);
extern void host_wr_cabc_mode(uint32_t mode, uint32_t phys_ch);
extern void host_wr_cabc_p4(const uint8_t *p4, uint32_t phys_ch);
extern void host_wr_cabc_sub_en(uint32_t en, uint32_t phys_ch);
extern void host_wr_cabc_sub6(const uint8_t *p6, uint32_t phys_ch);
extern void host_wr_ycc2rgb(const uint16_t *m9, uint32_t phys_ch);
extern uint32_t host_msg_size(const void *msg);
extern uint32_t host_mmio_rd32(uint32_t addr);

#define DCAL_STATE_PTR (&g_dcal_host_state)
#define CALL_GAIN(r,g,b,ch)   host_wr_gain((r),(g),(b),(ch))
#define CALL_MTX2(m,ch)       host_wr_mtx2((m),(ch))
#define CALL_GAMMA(g,ch)      host_wr_gamma((g),(ch))
#define CALL_CHROMA4Q(c,ch)   host_wr_chroma4q((c),(ch))
#define CALL_ENH_EN(e,ch)     host_wr_enh_en((e),(ch))
#define CALL_ENH8(p,ch)       host_wr_enh8((p),(ch))
#define CALL_CABC_EN(e,ch)    host_wr_cabc_en((e),(ch))
#define CALL_CABC_MODE(m,ch)  host_wr_cabc_mode((m),(ch))
#define CALL_CABC_P4(p,ch)    host_wr_cabc_p4((p),(ch))
#define CALL_CABC_SUB_EN(e,c) host_wr_cabc_sub_en((e),(c))
#define CALL_CABC_SUB6(p,ch)  host_wr_cabc_sub6((p),(ch))
#define CALL_YCC2RGB(m,ch)    host_wr_ycc2rgb((m),(ch))
#define CALL_MSG_SIZE(p)      host_msg_size(p)
static inline uint32_t dcal_mmio_rd32(uint32_t addr) { return host_mmio_rd32(addr); }
static inline uint32_t dcal_read_732c(void) { return g_dcal_host_732c; }
static inline void dcal_clean_header(const void *addr, uint32_t len) { (void)addr; (void)len; }
#else
#define A1_VPH_WR_CHROMA4Q_FN    0x00AC7FDFu
#define A1_VPH_WR_ENH_EN_FN      0x00AC814Bu
#define A1_VPH_WR_ENH8_FN        0x00AC8161u
#define A1_VPH_WR_YCC2RGB_FN     0x00AC81BBu
#define A1_VPH_WR_CABC_EN_FN     0x00AC86D9u
#define A1_VPH_WR_CABC_MODE_FN   0x00AC87BBu
#define A1_VPH_WR_CABC_P4_FN     0x00AC8781u
#define A1_VPH_WR_CABC_SUB_EN_FN 0x00AC86EFu
#define A1_VPH_WR_CABC_SUB6_FN   0x00AC8705u
#define A1_VPH_WR_RGB_GAIN_FN    0x00AC897Bu
#define A1_VPH_WR_MTX2_FN        0x00AC89CDu
#define A1_VPH_WR_GAMMA_FN       0x00AC8ACDu
#define A1_OSAL_MSG_SIZE_FN      0x00ACD64Du
#define A1_VPH_P1_732C_REG       0xF42A732Cu
#endif

/* Verified ILCE-1 4.00 CP RAM display-routing globals (0x00AC38E0 / 0x00AC2E2C):
 * - g_vph_phys_ch[5] @ 0x014DFD30: logical_disp (0..4) -> physical VPH channel (1 = LCD/EVF P1)
 * - g_vph_disp_ctx[5] @ 0x01D9BE14 (stride 0xC4): +0x00 = active state (0=OFF, 1=ON)
 */
#define A1_VPH_PHYS_CH_VA        0x014DFD30u
#define A1_VPH_DISP_CTX_VA       0x01D9BE14u
#define A1_VPH_DISP_STRIDE       0xC4u
#define A1_VPH_DISP_COUNT        5u

#ifndef A1_DCAL_HOST_TEST

typedef void (*vph_gain_fn)(uint32_t r, uint32_t g, uint32_t b, uint32_t phys_ch);
typedef void (*vph_u32_fn)(uint32_t val, uint32_t phys_ch);
typedef void (*vph_u8p_fn)(const uint8_t *ptr, uint32_t phys_ch);
typedef void (*vph_u16p_fn)(const uint16_t *ptr, uint32_t phys_ch);
typedef uint32_t (*osal_size_fn)(const void *msg);

#define DCAL_STATE_PTR ((struct a1_dcal_cp_state *)(uintptr_t)DCAL_CP_STATE_VA)
#define CALL_GAIN(r,g,b,ch)   ((vph_gain_fn)(uintptr_t)A1_VPH_WR_RGB_GAIN_FN)((r),(g),(b),(ch))
#define CALL_MTX2(m,ch)       ((vph_u16p_fn)(uintptr_t)A1_VPH_WR_MTX2_FN)((m),(ch))
#define CALL_GAMMA(g,ch)      ((vph_u16p_fn)(uintptr_t)A1_VPH_WR_GAMMA_FN)((g),(ch))
#define CALL_CHROMA4Q(c,ch)   ((vph_u8p_fn)(uintptr_t)A1_VPH_WR_CHROMA4Q_FN)((c),(ch))
#define CALL_ENH_EN(e,ch)     ((vph_u32_fn)(uintptr_t)A1_VPH_WR_ENH_EN_FN)((e),(ch))
#define CALL_ENH8(p,ch)       ((vph_u8p_fn)(uintptr_t)A1_VPH_WR_ENH8_FN)((p),(ch))
#define CALL_CABC_EN(e,ch)    ((vph_u32_fn)(uintptr_t)A1_VPH_WR_CABC_EN_FN)((e),(ch))
#define CALL_CABC_MODE(m,ch)  ((vph_u32_fn)(uintptr_t)A1_VPH_WR_CABC_MODE_FN)((m),(ch))
#define CALL_CABC_P4(p,ch)    ((vph_u8p_fn)(uintptr_t)A1_VPH_WR_CABC_P4_FN)((p),(ch))
#define CALL_CABC_SUB_EN(e,c) ((vph_u32_fn)(uintptr_t)A1_VPH_WR_CABC_SUB_EN_FN)((e),(c))
#define CALL_CABC_SUB6(p,ch)  ((vph_u8p_fn)(uintptr_t)A1_VPH_WR_CABC_SUB6_FN)((p),(ch))
#define CALL_YCC2RGB(m,ch)    ((vph_u16p_fn)(uintptr_t)A1_VPH_WR_YCC2RGB_FN)((m),(ch))
#define CALL_MSG_SIZE(p)      ((osal_size_fn)(uintptr_t)A1_OSAL_MSG_SIZE_FN)(p)

static inline uint32_t dcal_mmio_rd32(uint32_t addr) {
    return *(const volatile uint32_t *)(uintptr_t)addr;
}

static inline uint32_t dcal_read_732c(void) {
    return dcal_mmio_rd32(A1_VPH_P1_732C_REG);
}

static inline void dcal_clean_header(const void *addr, uint32_t len) {
    uint32_t a = ((uint32_t)(uintptr_t)addr) & ~31u;
    uint32_t e = ((uint32_t)(uintptr_t)addr) + len;
    while (a < e) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(a) : "memory");
        a += 32u;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
#endif

static const uint8_t k_chroma4q_unity[32] = {
    0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u, 0x40u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
};
static const uint8_t k_enh8_zeros[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
static const uint8_t k_cabc_p4_bypass[4] = {0x00u, 0x00u, 0x10u, 0x20u};
static const uint16_t k_ycc2rgb_bt709[9] = {
    0x0100u, 0x0100u, 0x0100u,
    0x0000u, 0x07D0u, 0x01DBu,
    0x0193u, 0x0788u, 0x0000u,
};

static inline void cp_copy_bytes(void *dst, const void *src, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}

static inline int32_t dcal_sext_s11(uint16_t raw) {
    int32_t v = (int32_t)(raw & 0x7FFu);
    if (v & 0x400) v -= 0x800;
    return v;
}

static inline uint16_t dcal_clamp_s11(int32_t v) {
    if (v > 1023) v = 1023;
    if (v < -1024) v = -1024;
    return (uint16_t)(v & 0x7FF);
}

static inline uint32_t dcal_clamp_u8_gain(uint32_t v) {
    if (v < 1u) return 1u;
    if (v > 255u) return 255u;
    return v;
}

static inline uint16_t dcal_clamp_u11(uint32_t v) {
    return (v > 2047u) ? 2047u : (uint16_t)v;
}

static inline uint32_t dcal_get32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

__attribute__((noinline))
static uint32_t dcal_snapshot(const struct a1_dcal_cp_state *d,
                              uint32_t copy_mask, void *dst,
                              const void *src, uint32_t n) {
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != DCAL_FILE_MAGIC) return 0u;
    for (uint32_t tries = 0u; tries < 64u; ++tries) {
        uint32_t s1 = __atomic_load_n(&d->cfg_seq, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;
        uint32_t f = __atomic_load_n(&d->flags, __ATOMIC_ACQUIRE);
        if ((f & copy_mask) != 0u && dst && src && n != 0u) {
            cp_copy_bytes(dst, src, n);
        }
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&d->cfg_seq, __ATOMIC_RELAXED) == s1) {
            return f;
        }
    }
    return 0u;
}

__attribute__((noinline))
static int dcal_gate(struct a1_dcal_cp_state *d, uint32_t phys_ch, uint32_t disp,
                     uint32_t idx, uint32_t sv_bit, int non_null) {
    if (phys_ch == 1u && disp != 0u) {
        __atomic_store_n(&d->evf_active, 1u, __ATOMIC_RELEASE);
        d->dbg_evf_732c = dcal_read_732c();
        dcal_clean_header(&d->evf_active, 32u);
        return 0;
    }
    if (disp != 0u || phys_ch != 1u || !non_null) return 0;
    __atomic_store_n(&d->evf_active, 0u, __ATOMIC_RELEASE);
    d->dbg_lcd_732c = dcal_read_732c();
    d->hook_hits[idx] += 1u;
    __atomic_fetch_or(&d->stock_valid_mask, sv_bit, __ATOMIC_RELEASE);
    dcal_clean_header(&d->evf_active, 80u);
    return 1;
}

__attribute__((noinline))
static void dcal_emit_gain(const struct a1_dcal_cp_state *d, uint32_t r, uint32_t g, uint32_t b, uint32_t phys_ch) {
    uint16_t gain[3];
    if ((dcal_snapshot(d, DCAL_F_GAIN, gain, d->gain_q8, sizeof(gain)) & DCAL_F_GAIN) != 0u) {
        r = dcal_clamp_u8_gain((r * (uint32_t)gain[0] + 128u) >> 8);
        g = dcal_clamp_u8_gain((g * (uint32_t)gain[1] + 128u) >> 8);
        b = dcal_clamp_u8_gain((b * (uint32_t)gain[2] + 128u) >> 8);
    }
    CALL_GAIN(r, g, b, phys_ch);
}

__attribute__((noinline))
static void dcal_emit_mtx2(const struct a1_dcal_cp_state *d, const uint16_t *stock_mtx, uint32_t phys_ch) {
    int16_t m[9];
    if ((dcal_snapshot(d, DCAL_F_MTX2, m, d->mtx2, sizeof(m)) & DCAL_F_MTX2) != 0u) {
        uint16_t out[9];
        int32_t b[9];
        /* Hardware VPH MTX2 is column-major: hw[col*3+row] = M[row][col]. */
        for (uint32_t row = 0u; row < 3u; ++row) {
            for (uint32_t col = 0u; col < 3u; ++col) {
                b[row * 3u + col] = dcal_sext_s11(stock_mtx[col * 3u + row]);
            }
        }
        for (uint32_t row = 0u; row < 3u; ++row) {
            int32_t a0 = (int32_t)m[row * 3u + 0u];
            int32_t a1 = (int32_t)m[row * 3u + 1u];
            int32_t a2 = (int32_t)m[row * 3u + 2u];
            for (uint32_t col = 0u; col < 3u; ++col) {
                int32_t sum = a0 * b[0u + col] + a1 * b[3u + col] + a2 * b[6u + col];
                out[col * 3u + row] = dcal_clamp_s11((sum + 256) >> 9);
            }
        }
        CALL_MTX2(out, phys_ch);
    } else {
        CALL_MTX2(stock_mtx, phys_ch);
    }
}

__attribute__((noinline))
static void dcal_emit_gamma(const struct a1_dcal_cp_state *d, const uint16_t *stock_gam, uint32_t phys_ch) {
    uint16_t out[3u * 49u];
    uint32_t f = dcal_snapshot(d, DCAL_F_GAMMA_DIRECT | DCAL_F_GAMMA_SCALE, out, d->gamma, sizeof(out));
    if ((f & (DCAL_F_GAMMA_DIRECT | DCAL_F_GAMMA_SCALE)) != 0u) {
        if ((f & DCAL_F_GAMMA_DIRECT) == 0u) {
            for (uint32_t i = 0u; i < 3u * 49u; ++i) {
                uint32_t gs = (uint32_t)(stock_gam[i] & 0x7FFu);
                out[i] = dcal_clamp_u11((gs * (uint32_t)out[i] + 512u) >> 10);
            }
        }
        CALL_GAMMA(out, phys_ch);
        return;
    }
    CALL_GAMMA(stock_gam, phys_ch);
}

__attribute__((noinline))
static const uint8_t *dcal_pick_buf(const struct a1_dcal_cp_state *d,
                                    uint32_t custom_flag, uint32_t bypass_flag,
                                    uint8_t *local, const void *cfg_src, uint32_t n,
                                    const uint8_t *bypass_ptr, const uint8_t *stock_ptr) {
    uint32_t f = dcal_snapshot(d, custom_flag, local, cfg_src, n);
    if (f & custom_flag) return local;
    if (bypass_flag && (f & bypass_flag)) return bypass_ptr;
    return stock_ptr;
}

__attribute__((noinline))
static uint32_t dcal_pick_u32(const struct a1_dcal_cp_state *d,
                              uint32_t custom_flag, uint32_t bypass_flag,
                              const uint8_t *cfg_byte, uint32_t stock_val) {
    uint8_t local = 0u;
    uint32_t f = dcal_snapshot(d, custom_flag, &local, cfg_byte, 1u);
    if (f & custom_flag) return (uint32_t)local;
    if (bypass_flag && (f & bypass_flag)) return 0u;
    return stock_val;
}

/* ==================== 12 Symmetric VPH P1 Hook Handlers ==================== */

void dcal_cp_on_rgb_gain(uint32_t r, uint32_t g, uint32_t b, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 0u, DCAL_SV_GAIN, 1)) {
        CALL_GAIN(r, g, b, phys_ch);
        return;
    }
    d->stock_gain[0] = (uint8_t)r;
    d->stock_gain[1] = (uint8_t)g;
    d->stock_gain[2] = (uint8_t)b;
    dcal_emit_gain(d, r, g, b, phys_ch);
}

void dcal_cp_on_mtx2(const uint16_t *mtx9, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 1u, DCAL_SV_MTX2, mtx9 != 0)) {
        CALL_MTX2(mtx9, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_mtx2, mtx9, sizeof(d->stock_mtx2));
    dcal_emit_mtx2(d, mtx9, phys_ch);
}

void dcal_cp_on_gamma(const uint16_t *gam49x3, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 2u, DCAL_SV_GAMMA, gam49x3 != 0)) {
        CALL_GAMMA(gam49x3, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_gamma, gam49x3, sizeof(d->stock_gamma));
    dcal_emit_gamma(d, gam49x3, phys_ch);
}

void dcal_cp_on_chroma4q(const uint8_t *c32, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 3u, DCAL_SV_CHROMA, c32 != 0)) {
        CALL_CHROMA4Q(c32, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_chroma4q, c32, 32u);
    uint8_t local[32];
    CALL_CHROMA4Q(dcal_pick_buf(d, DCAL_F_CHROMA4Q_CUSTOM, DCAL_F_CHROMA4Q_BYPASS,
                                local, d->chroma4q, 32u, k_chroma4q_unity, c32), phys_ch);
}

void dcal_cp_on_enh_en(uint32_t en, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 4u, DCAL_SV_ENH_EN, 1)) {
        CALL_ENH_EN(en, phys_ch);
        return;
    }
    d->stock_enh_en = (uint8_t)(en & 1u);
    CALL_ENH_EN(dcal_pick_u32(d, DCAL_F_ENH8_CUSTOM, DCAL_F_ENH8_BYPASS, &d->enh_en, en), phys_ch);
}

void dcal_cp_on_enh8(const uint8_t *p8, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 5u, DCAL_SV_ENH8, p8 != 0)) {
        CALL_ENH8(p8, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_enh8, p8, 8u);
    uint8_t local[8];
    CALL_ENH8(dcal_pick_buf(d, DCAL_F_ENH8_CUSTOM, DCAL_F_ENH8_BYPASS,
                            local, d->enh8, 8u, k_enh8_zeros, p8), phys_ch);
}

void dcal_cp_on_cabc_en(uint32_t en, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 6u, DCAL_SV_CABC_EN, 1)) {
        CALL_CABC_EN(en, phys_ch);
        return;
    }
    d->stock_cabc_en = (uint8_t)(en & 1u);
    CALL_CABC_EN(dcal_pick_u32(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS, &d->vph_cabc_en, en), phys_ch);
}

void dcal_cp_on_cabc_mode(uint32_t mode, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 7u, DCAL_SV_CABC_MODE, 1)) {
        CALL_CABC_MODE(mode, phys_ch);
        return;
    }
    d->stock_cabc_mode = (uint8_t)(mode & 7u);
    CALL_CABC_MODE(dcal_pick_u32(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS, &d->vph_cabc_mode, mode), phys_ch);
}

void dcal_cp_on_cabc_p4(const uint8_t *p4, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 8u, DCAL_SV_CABC_P4, p4 != 0)) {
        CALL_CABC_P4(p4, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_cabc_p4, p4, 4u);
    uint8_t local[4];
    CALL_CABC_P4(dcal_pick_buf(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS,
                               local, d->vph_cabc_p4, 4u, k_cabc_p4_bypass, p4), phys_ch);
}

void dcal_cp_on_cabc_sub_en(uint32_t en, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 9u, DCAL_SV_CABC_SUB_EN, 1)) {
        CALL_CABC_SUB_EN(en, phys_ch);
        return;
    }
    d->stock_cabc_sub_en = (uint8_t)(en & 1u);
    CALL_CABC_SUB_EN(dcal_pick_u32(d, DCAL_F_VPH_CABC_SUB, 0u, &d->vph_cabc_sub_en, en), phys_ch);
}

void dcal_cp_on_cabc_sub6(const uint8_t *p6, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 10u, DCAL_SV_CABC_SUB6, p6 != 0)) {
        CALL_CABC_SUB6(p6, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_cabc_sub6, p6, 6u);
    uint8_t local[6] __attribute__((aligned(2)));
    CALL_CABC_SUB6(dcal_pick_buf(d, DCAL_F_VPH_CABC_SUB, 0u,
                                 local, d->vph_cabc_sub6, 6u, 0, p6), phys_ch);
}

void dcal_cp_on_ycc2rgb(const uint16_t *m9, uint32_t phys_ch, uint32_t disp) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_gate(d, phys_ch, disp, 11u, DCAL_SV_YCC2RGB, m9 != 0)) {
        CALL_YCC2RGB(m9, phys_ch);
        return;
    }
    cp_copy_bytes(d->stock_ycc2rgb, m9, sizeof(d->stock_ycc2rgb));
    uint16_t local[9];
    CALL_YCC2RGB((const uint16_t *)dcal_pick_buf(d, DCAL_F_YCC2RGB_CUSTOM, DCAL_F_YCC2RGB_BT709,
                                                  (uint8_t *)local, d->ycc2rgb, sizeof(local),
                                                  (const uint8_t *)k_ycc2rgb_bt709, (const uint8_t *)m9), phys_ch);
}

/* Query firmware display-routing state to identify who currently owns VPH P1 (phys_ch == 1).
 * Returns:
 *   1 = LCD (logical_disp 0) exclusively owns VPH P1 (safe for LCD calibration / MMIO seed)
 *   2 = Another phys_ch==1 display (EVF) is active (MUST NOT touch VPH P1)
 *   0 = Undetermined / transitioning / display off (fail-closed)
 */
__attribute__((noinline))
static uint32_t dcal_fw_vph_p1_owner(void) {
    if (dcal_mmio_rd32(A1_VPH_PHYS_CH_VA) != 1u) return 0u;
    uint32_t lcd_act = dcal_mmio_rd32(A1_VPH_DISP_CTX_VA);
    for (uint32_t disp = 1u; disp < A1_VPH_DISP_COUNT; ++disp) {
        if (dcal_mmio_rd32(A1_VPH_PHYS_CH_VA + disp * 4u) == 1u &&
            dcal_mmio_rd32(A1_VPH_DISP_CTX_VA + disp * A1_VPH_DISP_STRIDE) != 0u) {
            return 2u;
        }
    }
    return (lcd_act == 1u) ? 1u : 0u;
}

__attribute__((noinline))
static uint32_t dcal_lcd_is_live(const struct a1_dcal_cp_state *d) {
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != DCAL_FILE_MAGIC) return 0u;
    if (__atomic_load_n(&d->evf_active, __ATOMIC_ACQUIRE) != 0u) return 0u;
    if (dcal_fw_vph_p1_owner() != 1u) return 0u;
    uint32_t sv = __atomic_load_n(&d->stock_valid_mask, __ATOMIC_ACQUIRE);
    if (sv == 0u) return 0u;
    uint32_t evf_w = d->dbg_evf_732c;
    uint32_t lcd_w = d->dbg_lcd_732c;
    if (evf_w != 0u && evf_w != lcd_w && dcal_read_732c() == evf_w) return 0u;
    return 1u;
}

void dcal_apply_live_lcd(void) {
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (!dcal_lcd_is_live(d)) return;
    uint32_t sv = __atomic_load_n(&d->stock_valid_mask, __ATOMIC_ACQUIRE);
    uint8_t tmp[32] __attribute__((aligned(2)));
    if (sv & DCAL_SV_GAIN)        dcal_emit_gain(d, d->stock_gain[0], d->stock_gain[1], d->stock_gain[2], 1u);
    if (sv & DCAL_SV_MTX2)        dcal_emit_mtx2(d, d->stock_mtx2, 1u);
    if (sv & DCAL_SV_GAMMA)       dcal_emit_gamma(d, &d->stock_gamma[0][0], 1u);
    if (sv & DCAL_SV_CHROMA)      CALL_CHROMA4Q(dcal_pick_buf(d, DCAL_F_CHROMA4Q_CUSTOM, DCAL_F_CHROMA4Q_BYPASS, tmp, d->chroma4q, 32u, k_chroma4q_unity, d->stock_chroma4q), 1u);
    if (sv & DCAL_SV_ENH_EN)      CALL_ENH_EN(dcal_pick_u32(d, DCAL_F_ENH8_CUSTOM, DCAL_F_ENH8_BYPASS, &d->enh_en, d->stock_enh_en), 1u);
    if (sv & DCAL_SV_ENH8)        CALL_ENH8(dcal_pick_buf(d, DCAL_F_ENH8_CUSTOM, DCAL_F_ENH8_BYPASS, tmp, d->enh8, 8u, k_enh8_zeros, d->stock_enh8), 1u);
    if (sv & DCAL_SV_CABC_EN)     CALL_CABC_EN(dcal_pick_u32(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS, &d->vph_cabc_en, d->stock_cabc_en), 1u);
    if (sv & DCAL_SV_CABC_MODE)   CALL_CABC_MODE(dcal_pick_u32(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS, &d->vph_cabc_mode, d->stock_cabc_mode), 1u);
    if (sv & DCAL_SV_CABC_P4)     CALL_CABC_P4(dcal_pick_buf(d, DCAL_F_VPH_CABC_CUSTOM, DCAL_F_VPH_CABC_BYPASS, tmp, d->vph_cabc_p4, 4u, k_cabc_p4_bypass, d->stock_cabc_p4), 1u);
    if (sv & DCAL_SV_CABC_SUB_EN) CALL_CABC_SUB_EN(dcal_pick_u32(d, DCAL_F_VPH_CABC_SUB, 0u, &d->vph_cabc_sub_en, d->stock_cabc_sub_en), 1u);
    if (sv & DCAL_SV_CABC_SUB6)   CALL_CABC_SUB6(dcal_pick_buf(d, DCAL_F_VPH_CABC_SUB, 0u, tmp, d->vph_cabc_sub6, 6u, 0, d->stock_cabc_sub6), 1u);
    if (sv & DCAL_SV_YCC2RGB)     CALL_YCC2RGB((const uint16_t *)dcal_pick_buf(d, DCAL_F_YCC2RGB_CUSTOM, DCAL_F_YCC2RGB_BT709, tmp, d->ycc2rgb, 18u, (const uint8_t *)k_ycc2rgb_bt709, (const uint8_t *)d->stock_ycc2rgb), 1u);
#ifndef A1_DCAL_HOST_TEST
    __asm__ volatile("dsb sy" ::: "memory");
#endif
}

/* Only called after at least one VPH P1 hook has already confirmed LCD is active
 * (logical_disp == 0, phys_ch == 1). Never overwrites fields already captured by hooks,
 * and never runs on cold EVF boot when stock_valid_mask == 0 (fail-closed).
 */
__attribute__((noinline))
static void dcal_seed_missing_stock_from_mmio(struct a1_dcal_cp_state *d, uint32_t have_mask) {
    uint32_t g = dcal_mmio_rd32(0xF42A7328u);
    if ((g & 0x00FFFFFFu) == 0u) return;

    if ((have_mask & DCAL_SV_GAIN) == 0u) {
        d->stock_gain[0] = (uint8_t)(g & 0xFFu);
        d->stock_gain[1] = (uint8_t)((g >> 8) & 0xFFu);
        d->stock_gain[2] = (uint8_t)((g >> 16) & 0xFFu);
    }

    if ((have_mask & DCAL_SV_MTX2) == 0u) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            uint32_t w = dcal_mmio_rd32(0xF42A7300u + i * 4u);
            d->stock_mtx2[i * 2u + 0u] = (uint16_t)((w >> 16) & 0x7FFu);
            d->stock_mtx2[i * 2u + 1u] = (uint16_t)(w & 0x7FFu);
        }
        d->stock_mtx2[8] = (uint16_t)(dcal_mmio_rd32(0xF42A7310u) & 0x7FFu);
    }

    if ((have_mask & DCAL_SV_GAMMA) == 0u) {
        static const uint32_t k_gam_base[3] = { 0xF42A7400u, 0xF42A7480u, 0xF42A7C00u };
        for (uint32_t c = 0u; c < 3u; ++c) {
            for (uint32_t i = 0u; i < 49u; ++i) {
                uint32_t w = dcal_mmio_rd32(k_gam_base[c] + (i >> 1) * 4u);
                d->stock_gamma[c][i] = (uint16_t)(((i & 1u) ? (w >> 16) : w) & 0x7FFu);
            }
        }
    }

    if ((have_mask & DCAL_SV_CHROMA) == 0u) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            uint32_t w0 = dcal_mmio_rd32(0xF42A712Cu + i * 4u);
            uint32_t w1 = dcal_mmio_rd32(0xF42A71F0u + i * 4u);
            for (uint32_t b = 0u; b < 4u; ++b) {
                uint32_t sh = (3u - b) * 8u;
                d->stock_chroma4q[i * 4u + b] = (uint8_t)((w0 >> sh) & 0xFFu);
                d->stock_chroma4q[16u + i * 4u + b] = (uint8_t)((w1 >> sh) & 0xFFu);
            }
        }
    }

    if ((have_mask & DCAL_SV_ENH_EN) == 0u) {
        d->stock_enh_en = (uint8_t)((dcal_mmio_rd32(0xF42A713Cu) >> 4) & 1u);
    }
    if ((have_mask & DCAL_SV_ENH8) == 0u) {
        uint32_t w140 = dcal_mmio_rd32(0xF42A7140u);
        uint32_t w144 = dcal_mmio_rd32(0xF42A7144u);
        d->stock_enh8[0] = (uint8_t)((w140 >> 24) & 0xFFu);
        d->stock_enh8[1] = (uint8_t)((w140 >> 16) & 0xFFu);
        d->stock_enh8[2] = (uint8_t)((w140 >> 8) & 0x03u);
        d->stock_enh8[3] = (uint8_t)(w140 & 0x7Fu);
        for (uint32_t b = 0u; b < 4u; ++b) {
            d->stock_enh8[4u + b] = (uint8_t)((w144 >> ((3u - b) * 8u)) & 0xFFu);
        }
    }

    if ((have_mask & DCAL_SV_YCC2RGB) == 0u) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            uint32_t w = dcal_mmio_rd32(0xF42A7190u + i * 4u);
            d->stock_ycc2rgb[i * 2u + 0u] = (uint16_t)((w >> 16) & 0x7FFu);
            d->stock_ycc2rgb[i * 2u + 1u] = (uint16_t)(w & 0x7FFu);
        }
        d->stock_ycc2rgb[8] = (uint16_t)((dcal_mmio_rd32(0xF42A71A0u) >> 16) & 0x7FFu);
    }

    if ((have_mask & DCAL_SV_CABC_EN) == 0u) {
        d->stock_cabc_en = (uint8_t)(dcal_mmio_rd32(0xF42A7200u) & 1u);
    }
    if ((have_mask & (DCAL_SV_CABC_MODE | DCAL_SV_CABC_P4)) != (DCAL_SV_CABC_MODE | DCAL_SV_CABC_P4)) {
        uint32_t w208 = dcal_mmio_rd32(0xF42A7208u);
        uint32_t w214 = dcal_mmio_rd32(0xF42A7214u);
        if ((have_mask & DCAL_SV_CABC_MODE) == 0u) {
            d->stock_cabc_mode = (uint8_t)(w208 & 7u);
        }
        if ((have_mask & DCAL_SV_CABC_P4) == 0u) {
            d->stock_cabc_p4[0] = (uint8_t)((w208 >> 16) & 7u);
            d->stock_cabc_p4[1] = (uint8_t)((w208 >> 8) & 0x3Fu);
            d->stock_cabc_p4[2] = (uint8_t)((w214 >> 16) & 0x3Fu);
            d->stock_cabc_p4[3] = (uint8_t)(w214 & 0x3Fu);
        }
    }

    if ((have_mask & (DCAL_SV_CABC_SUB_EN | DCAL_SV_CABC_SUB6)) != (DCAL_SV_CABC_SUB_EN | DCAL_SV_CABC_SUB6)) {
        uint32_t w204 = dcal_mmio_rd32(0xF42A7204u);
        uint32_t w210 = dcal_mmio_rd32(0xF42A7210u);
        uint32_t thr = w204 & 0x1FFu;
        if ((have_mask & DCAL_SV_CABC_SUB_EN) == 0u) {
            d->stock_cabc_sub_en = (uint8_t)(w210 & 1u);
        }
        if ((have_mask & DCAL_SV_CABC_SUB6) == 0u) {
            d->stock_cabc_sub6[0] = (uint8_t)(thr & 0xFFu);
            d->stock_cabc_sub6[1] = (uint8_t)((thr >> 8) & 1u);
            d->stock_cabc_sub6[2] = (uint8_t)((w210 >> 24) & 7u);
            d->stock_cabc_sub6[3] = (uint8_t)((w210 >> 16) & 7u);
            d->stock_cabc_sub6[4] = (uint8_t)((w210 >> 12) & 3u);
            d->stock_cabc_sub6[5] = (uint8_t)((w210 >> 8) & 3u);
        }
    }

    if (d->dbg_lcd_732c == 0u) {
        d->dbg_lcd_732c = dcal_read_732c();
    }
    __atomic_fetch_or(&d->stock_valid_mask, 0x0FFFu, __ATOMIC_RELEASE);
}

void dcal_cp_on_ipc_msg(const uint8_t *msg) {
    if (!msg) return;
    uint32_t sz = CALL_MSG_SIZE(msg);
    if (sz != DCAL_IPC_LEN) return;
    if (msg[0] != DCAL_IPC_TAG) return;
    if (msg[1] != 'D' || msg[2] != 'C' || msg[3] != 'L' || msg[4] != '3') return;
    if (msg[5] != DCAL_IPC_OP_APPLY) return;
    struct a1_dcal_cp_state *d = DCAL_STATE_PTR;
    if (__atomic_load_n(&d->magic, __ATOMIC_ACQUIRE) != DCAL_FILE_MAGIC) return;
    uint32_t req_seq = dcal_get32_le(msg + 8u);
    d->ipc_hits += 1u;
    uint32_t owner = dcal_fw_vph_p1_owner();
    if (owner == 2u) {
        __atomic_store_n(&d->evf_active, 1u, __ATOMIC_RELEASE);
    } else if (owner == 1u) {
        __atomic_store_n(&d->evf_active, 0u, __ATOMIC_RELEASE);
        uint32_t sv = __atomic_load_n(&d->stock_valid_mask, __ATOMIC_ACQUIRE);
        if ((sv & 0x0FFFu) != 0x0FFFu) {
            dcal_seed_missing_stock_from_mmio(d, sv);
        }
        dcal_apply_live_lcd();
    }
    d->dbg_mmio_7328 = dcal_mmio_rd32(0xF42A7328u);
    for (uint32_t i = 0u; i < 6u; ++i) {
        d->dbg_mmio_7300[i] = dcal_mmio_rd32(0xF42A7300u + i * 4u);
    }
    __atomic_store_n(&d->applied_seq, req_seq, __ATOMIC_RELEASE);
    dcal_clean_header(&d->evf_active, (uint32_t)(sizeof(*d) - 416u));
}
