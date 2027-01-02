/*
 * ILCE-1 (gen-1) official 4.00 — Unified All-in-One Plugin Core Bus + Single HUD + Pre-Capture Shortcut
 *
 * Responsibilities:
 *   1) Shared 128-bit NEON memcpy/memset (zero libc, zero sdot/udot).
 *   2) Thread-safe shared Stage-1 CP UIPC v4 (0x90030001) + 256 KiB DMM/sen_dma bus with clean
 *      Suspend-to-RAM zero-PCIe teardown & wake re-setup.
 *   3) Single appFw.so .got.plt (0x050A02D0) libObj.so AAA_LAYER Sprite HUD hook (HUD_SPRITE_CAP=2048)
 *      rendering AI boxes and pre-capture notices.
 *   4) Single unassigned C-key (C3/C1/C2/C4) toggles pre-capture once per gesture.
 */

#include <stdint.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif
#include "unified_shared.h"
#include "unified_fl23.h"
#include "../cp_ai_p1/p1_step3_abi.h"

#define RTLD_DEFAULT ((void *)0)
extern void *dlsym(void *handle, const char *symbol);

__attribute__((visibility("hidden")))
void *memset(void *dst, int c, unsigned long n) {
    u8 *p = (u8 *)dst;
    for (unsigned long i = 0; i < n; ++i) p[i] = (u8)c;
    return dst;
}

__attribute__((visibility("hidden")))
void *memcpy(void *dst, const void *src, unsigned long n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
#ifdef __aarch64__
    if ((((uintptr_t)d | (uintptr_t)s) & 15ul) == 0ul) {
        while (n >= 64ul) {
            uint8x16_t v0 = vld1q_u8(s + 0);
            uint8x16_t v1 = vld1q_u8(s + 16);
            uint8x16_t v2 = vld1q_u8(s + 32);
            uint8x16_t v3 = vld1q_u8(s + 48);
            vst1q_u8(d + 0,  v0);
            vst1q_u8(d + 16, v1);
            vst1q_u8(d + 32, v2);
            vst1q_u8(d + 48, v3);
            s += 64; d += 64; n -= 64;
        }
        while (n >= 16ul) {
            vst1q_u8(d, vld1q_u8(s));
            s += 16; d += 16; n -= 16;
        }
    }
#endif
    if ((((uintptr_t)d | (uintptr_t)s) & 7ul) == 0ul) {
        while (n >= 8ul) {
            *(u64 *)d = *(const u64 *)s;
            s += 8; d += 8; n -= 8;
        }
    }
    for (unsigned long i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

enum {
    SYS_openat     = 56,
    SYS_close      = 57,
    SYS_nanosleep  = 101,
    SYS_clock_get  = 113,
    SYS_munmap     = 215,
    SYS_mmap       = 222,
    AT_FDCWD       = -100,
    A64_O_RDWR_SYNC = 0x101002,
    CLOCK_MONOTONIC = 1,

    /* Verified ILCE-1 4.00 Stage-1 CP UIPC v4 constants */
    STAGE1_UIPC_ROUTE     = 0x90030001u,
    STAGE1_L1_PTR_VA      = 0x00108F1Cu,
    STAGE1_L2_RODATA_OK   = 0x00F4163Eu,
    STAGE1_HOOK_VA        = 0x0041F000u,
    STAGE1_HOOK_U32       = 0x9DB0F322u,
    STAGE1_HANDLER_VA     = 0x00F41B64u,
    STAGE1_HANDLER_U32    = 0x287EB120u,
    STAGE1_STATUS_VA      = 0x00F41F00u,
    STAGE1_STATUS_MAGIC   = 0x50544348u,

    /* Verified ILCE-1 4.00 appFw.so & libObj.so RVAs */
    APPFW_GOT_DRAW_FB_RVA      = 0x050A02D0u,
    APPFW_YUV_AREA_X_GET_RVA   = 0x02455200u,
    APPFW_YUV_AREA_Y_GET_RVA   = 0x02455228u,
    APPFW_YUV_AREA_W_GET_RVA   = 0x02455250u,
    APPFW_YUV_AREA_H_GET_RVA   = 0x02455278u,
    APPFW_YUV_AREA_X_BSS_RVA   = 0x0728AD20u,
    APPFW_YUV_AREA_Y_BSS_RVA   = 0x0728AD40u,
    APPFW_YUV_AREA_W_BSS_RVA   = 0x0728AD60u,
    APPFW_YUV_AREA_H_BSS_RVA   = 0x0728AD80u,
    LIBOBJ_DRAW_FB_RVA         = 0x00170968u,
    LIBOBJ_WGTSYS_INST_RVA     = 0x001724A4u,
    LIBOBJ_GFXENG_INST_RVA     = 0x00172460u,
    LIBOBJ_GET_LAYER_RVA       = 0x001776B8u,
    LIBOBJ_ROOT_OF_RVA         = 0x00168828u,
    LIBOBJ_ROOT_VPTR_RVA       = 0x00260F30u,
    LIBOBJ_SPRITE_C1_RVA       = 0x00169C7Cu,
    LIBOBJ_SPRITE_INIT_PAR_RVA = 0x0016A8ACu,
    LIBOBJ_SPRITE_SET_CNT_RVA  = 0x00169CE0u,
    LIBOBJ_SPRITE_SET_POS_RVA  = 0x00169E40u,
    LIBOBJ_SPRITE_SET_SIZE_RVA = 0x0016A1D4u,
    LIBOBJ_SPRITE_SET_COL_RVA  = 0x0016A450u,
    LIBOBJ_ELEM_VISIBLE_RVA    = 0x00163AB0u,
    LIBOBJ_ELEM_DETACH_RVA     = 0x001639FCu,
    LIBOBJ_SPRITE_D1_RVA       = 0x00169BE8u,
    LIBOBJ_GFX_INVALIDATE_RVA  = 0x0016F8C4u,
    LIBOBJ_GFX_CANVAS_W_RVA    = 0x0016F60Cu,
    LIBOBJ_GFX_CANVAS_H_RVA    = 0x0016F610u,
    LIBOBJ_AAA_LAYER_ID        = 0x8001653Fu,

    HUD_SPRITE_CAP             = 2048u,
    UM_LONG_MS                 = 700u,
    UM_COMMIT_MS               = 1600u,
    UM_TOAST_MS                = 1500u,
};

#define ID_FNV0 0xA68749C8F596278Full
#define ID_FNV1 0x4CC378400B453B96ull
#define ID_FNV2 0xA37A80FE8195951Bull
#define ID_FNV3 0x8D948E293C21ECE9ull

static inline i64 sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory");
    return x0;
}

static inline u32 rd_le32(const void *p) {
    const u8 *b = (const u8 *)p;
    return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
}
static inline void wr_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
    p[2] = (u8)((v >> 16) & 0xFFu);
    p[3] = (u8)((v >> 24) & 0xFFu);
}

u64 ubus_clock_ns(i32 clk_id) {
    u64 ts[2] = {0, 0};
    if (sc6(SYS_clock_get, (i64)clk_id, (i64)ts, 0, 0, 0, 0) != 0) return 0ull;
    return ts[0] * 1000000000ull + ts[1];
}

void ubus_sleep_us(u32 us) {
    u64 ts[2];
    ts[0] = us / 1000000u;
    ts[1] = (u64)(us % 1000000u) * 1000ull;
    (void)sc6(SYS_nanosleep, (i64)ts, 0, 0, 0, 0, 0);
}

u64 ubus_fnv1a_64(const u8 *b, u32 n) {
    u64 h = 14695981039346656037ull;
    for (u32 i = 0; i < n; ++i) {
        h ^= (u64)b[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* ==================== Shared CP DMA + UIPC Bus ==================== */

typedef u64  (*dmm_alloc_fn)(u32 size, u32 *out_handle);
typedef void (*dmm_free_fn)(u32 handle);
typedef u32  (*sen_dma_fn)(u32 dir, u64 cp_addr, u64 ap_phys, u32 size);
typedef i32  (*osal_valloc_fn)(u32 route, void **out_msg, u32 size, i32 timeout);
typedef void (*osal_set_src_fn)(void *msg, u32 src);
typedef i32  (*osal_snd_fn)(u32 route, void *msg);
typedef i32  (*osal_free_fn)(u32 route, void *msg);

static volatile u32 g_bus_lock = 0u;
static inline void bus_lock(void) {
    while (__atomic_test_and_set(&g_bus_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void bus_unlock(void) {
    __atomic_clear(&g_bus_lock, __ATOMIC_RELEASE);
}

/* Serializes UIPC seq/status without holding g_bus_lock across wait intervals,
 * so zero-copy H_MONI sen_dma_transfer NEVER stalls 12-16 ms behind UIPC polls!
 * Strict lock order: uipc_lock -> bus_lock. */
static volatile u32 g_uipc_lock = 0u;
static inline void uipc_lock(void) {
    while (__atomic_test_and_set(&g_uipc_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void uipc_unlock(void) {
    __atomic_clear(&g_uipc_lock, __ATOMIC_RELEASE);
}

static dmm_alloc_fn    g_alloc   = 0;
static dmm_free_fn     g_free    = 0;
static sen_dma_fn      g_dma     = 0;
static osal_valloc_fn  g_valloc  = 0;
static osal_set_src_fn g_set_src = 0;
static osal_snd_fn     g_snd     = 0;
static osal_free_fn    g_free_m  = 0;

static u32 g_dmm_hdl   = 0u;
static u32 g_dmm_sz    = 0u;
static u64 g_dmm_phys  = 0ull;
static u64 g_map_base  = 0ull;
static u64 g_mapped    = 0ull;
static u64 g_map_len   = 0ull;
static u32 g_uipc_seq  = 0u;
__attribute__((aligned(64))) static u8 g_bus_page[4096];
__attribute__((aligned(64))) static u8 g_bus_zero512[512];

int ubus_dma_setup(void) {
    bus_lock();
    if (g_mapped && g_dma) {
        bus_unlock();
        return 1;
    }
    g_alloc = (dmm_alloc_fn)dlsym(RTLD_DEFAULT, "_Z9dmm_allocjPj");
    g_free  = (dmm_free_fn)dlsym(RTLD_DEFAULT, "_Z8dmm_freej");
    g_dma   = (sen_dma_fn)dlsym(RTLD_DEFAULT, "sen_dma_transfer");
    if (!g_alloc || !g_free || !g_dma) {
        bus_unlock();
        return 0;
    }
    u32 want = 262144u;
    g_dmm_hdl = 0u;
    g_dmm_phys = g_alloc(want, &g_dmm_hdl);
    if (!g_dmm_phys || (g_dmm_phys & 63ull) || g_dmm_phys < 0x400000000ull ||
        g_dmm_phys + (u64)want > 0x500000000ull) {
        if (g_dmm_phys && g_dmm_hdl) g_free(g_dmm_hdl);
        want = 4096u;
        g_dmm_hdl = 0u;
        g_dmm_phys = g_alloc(want, &g_dmm_hdl);
        if (!g_dmm_phys || (g_dmm_phys & 63ull) || g_dmm_phys < 0x400000000ull ||
            g_dmm_phys + (u64)want > 0x500000000ull) {
            if (g_dmm_phys && g_dmm_hdl) g_free(g_dmm_hdl);
            g_dmm_hdl = 0u; g_dmm_phys = 0ull; g_dmm_sz = 0u;
            bus_unlock();
            return 0;
        }
    }
    g_dmm_sz = want;
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)"/dev/mem", A64_O_RDWR_SYNC, 0, 0, 0);
    if (fd < 0) {
        g_free(g_dmm_hdl);
        g_dmm_hdl = 0u; g_dmm_phys = 0ull; g_dmm_sz = 0u;
        bus_unlock();
        return 0;
    }
    u64 lead = g_dmm_phys & 4095ull;
    u64 len  = (lead + (u64)want + 4095ull) & ~4095ull;
    i64 m = sc6(SYS_mmap, 0, (i64)len, 3 /*PROT_READ|PROT_WRITE*/, 1 /*MAP_SHARED*/, fd, (i64)(g_dmm_phys - lead));
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (m < 0 || ((u64)m & 4095ull)) {
        g_free(g_dmm_hdl);
        g_dmm_hdl = 0u; g_dmm_phys = 0ull; g_dmm_sz = 0u;
        bus_unlock();
        return 0;
    }
    g_map_base = (u64)m;
    g_mapped   = g_map_base + lead;
    g_map_len  = len;
    bus_unlock();
    return 1;
}

void ubus_dma_teardown(void) {
    bus_lock();
    if (g_map_base && g_map_len) {
        sc6(SYS_munmap, (i64)g_map_base, (i64)g_map_len, 0, 0, 0, 0);
    }
    g_map_base = g_mapped = g_map_len = 0ull;
    if (g_free && g_dmm_hdl) {
        g_free(g_dmm_hdl);
    }
    g_dmm_hdl = 0u; g_dmm_phys = 0ull; g_dmm_sz = 0u;
    bus_unlock();
}

int ubus_dma_is_ready(void) {
    return (g_mapped != 0ull && g_dma != 0) ? 1 : 0;
}

u32 ubus_dmm_size(void) {
    return g_dmm_sz;
}

int ubus_uipc_setup(u64 t0) {
    bus_lock();
    if (!g_valloc)  g_valloc  = (osal_valloc_fn)dlsym(RTLD_DEFAULT, "osal_valloc_msg_wait");
    if (!g_set_src) g_set_src = (osal_set_src_fn)dlsym(RTLD_DEFAULT, "osal_set_msg_src");
    if (!g_snd)     g_snd     = (osal_snd_fn)dlsym(RTLD_DEFAULT, "osal_snd_msg");
    if (!g_free_m)  g_free_m  = (osal_free_fn)dlsym(RTLD_DEFAULT, "osal_free_msg");
    if (!g_uipc_seq) {
        g_uipc_seq = (u32)((t0 >> 8) & 0x00ffff00u) | 0xB4000000u;
        if (g_uipc_seq == 0u) g_uipc_seq = 0xB4000001u;
    }
    int ok = (g_valloc && g_snd && g_free_m) ? 1 : 0;
    bus_unlock();
    return ok;
}

static int read_cp_ro_locked(u32 cp_va, u8 *dst, u32 count) {
    if (!g_mapped || !g_dma || count == 0u || count > g_dmm_sz) return 0;
    u32 aligned_va  = cp_va & ~63u;
    u32 lead        = cp_va - aligned_va;
    u32 aligned_len = (lead + count + 63u) & ~63u;
    if (aligned_len > g_dmm_sz) return 0;
    if (g_dma(0u, (u64)aligned_va, g_dmm_phys, aligned_len) != 0u) return 0;
    memcpy(dst, (const void *)(g_mapped + lead), count);
    return 1;
}

int ubus_read_cp_ro(u32 cp_va, u8 *dst, u32 count) {
    bus_lock();
    int ok = read_cp_ro_locked(cp_va, dst, count);
    bus_unlock();
    return ok;
}

int ubus_read_cp_u32(u32 cp_va, u32 *out) {
    u8 tmp[4];
    if (!ubus_read_cp_ro(cp_va, tmp, 4u)) return 0;
    *out = rd_le32(tmp);
    return 1;
}

int ubus_dma_phys_to_buf(u64 src_phys, u8 *dst, u32 copy_bytes, u32 aligned_len) {
    return ubus_dma_phys_to_buf_off(src_phys, 0u, dst, copy_bytes, aligned_len);
}

int ubus_dma_phys_to_buf_off(u64 src_phys, u32 lead, u8 *dst, u32 copy_bytes, u32 aligned_len) {
    bus_lock();
    if (!g_mapped || !g_dma || aligned_len == 0u || aligned_len > g_dmm_sz || lead + copy_bytes > aligned_len) {
        bus_unlock();
        return 0;
    }
    u32 rc = g_dma(0u, src_phys, g_dmm_phys, aligned_len);
    if (rc == 0u) {
        memcpy(dst, (const void *)(g_mapped + lead), copy_bytes);
    }
    bus_unlock();
    return (rc == 0u) ? 1 : 0;
}

#if ENABLE_PTP_TURBO
int ubus_dma_phys_to_phys(u64 src_phys, u64 dst_phys, u32 aligned_len) {
    bus_lock();
    if (!g_dma || aligned_len == 0u || (src_phys & 63ull) != 0ull ||
        (dst_phys & 63ull) != 0ull || (aligned_len & 63u) != 0ull ||
        dst_phys < 0x400000000ull || dst_phys + (u64)aligned_len > 0x500000000ull) {
        bus_unlock();
        return 0;
    }
    u32 rc = g_dma(0u, src_phys, dst_phys, aligned_len);
    bus_unlock();
    return (rc == 0u) ? 1 : 0;
}
#endif

int ubus_dma_l0_crop_rows(u64 dma_base, u32 lead, u32 aligned_len, u32 col_off,
                          u32 row_bytes, u32 crop_row_bytes, u32 crop_h, u8 *out_crop) {
    bus_lock();
    if (!g_mapped || !g_dma || aligned_len == 0u || aligned_len > g_dmm_sz ||
        lead + crop_h * row_bytes > aligned_len) {
        bus_unlock();
        return 0;
    }
    u32 rc = g_dma(0u, dma_base, g_dmm_phys, aligned_len);
    if (rc == 0u) {
        const u8 *src_base = (const u8 *)(g_mapped + lead);
        for (u32 r = 0u; r < crop_h; ++r) {
            memcpy(out_crop + r * crop_row_bytes, src_base + r * row_bytes + col_off, crop_row_bytes);
        }
    }
    bus_unlock();
    return (rc == 0u) ? 1 : 0;
}

/* Caller holds uipc_lock() (NOT bus_lock()). Only acquires bus_lock() for the ~50 us
 * status DMA read so H_MONI zero-copy DMA runs freely between polls. */
static int uipc_wait_status_uipc_locked(u32 seq, u32 *out_res) {
    u8 st[16];
    u64 t0 = ubus_clock_ns(CLOCK_MONOTONIC);
    for (u32 fast = 0u; fast < 24u; ++fast) {
        bus_lock();
        int rd_ok = read_cp_ro_locked(STAGE1_STATUS_VA, st, 16u);
        bus_unlock();
        if (rd_ok) {
            if (rd_le32(st + 0u) == STAGE1_STATUS_MAGIC && rd_le32(st + 4u) == seq) {
                if (out_res) *out_res = rd_le32(st + 8u);
                return 0;
            }
        }
        u64 now = ubus_clock_ns(CLOCK_MONOTONIC);
        if (!now) break;
        if (t0 && now >= t0 && (now - t0) >= 2000000ull) break;
        u64 target = now + 80000ull;
        while (ubus_clock_ns(CLOCK_MONOTONIC) < target) {
            __asm__ volatile("yield" ::: "memory");
        }
    }
    for (u32 iter = 0u; iter < 500u; ++iter) {
        ubus_sleep_us(iter < 25u ? 200u : 1000u);
        bus_lock();
        int rd_ok = read_cp_ro_locked(STAGE1_STATUS_VA, st, 16u);
        bus_unlock();
        if (rd_ok) {
            if (rd_le32(st + 0u) == STAGE1_STATUS_MAGIC && rd_le32(st + 4u) == seq) {
                if (out_res) *out_res = rd_le32(st + 8u);
                return 0;
            }
        }
    }
    return -3;
}

int ubus_uipc_send_v4(u32 dst_va, const u8 *data, u32 size, u32 *out_res) {
    if (size > 512u) return -1;
    uipc_lock();
    bus_lock();
    if (!g_valloc || !g_snd || !g_free_m || !g_mapped) {
        bus_unlock();
        uipc_unlock();
        return -1;
    }
    u32 seq = ++g_uipc_seq;
    if (seq == 0u) seq = ++g_uipc_seq;
    u32 msg_len = (size == 0u) ? 20u : (8u + 6u + size);
    void *msg = 0;
    if (g_valloc(STAGE1_UIPC_ROUTE, &msg, msg_len, 1000) != 0 || !msg) {
        bus_unlock();
        uipc_unlock();
        return -1;
    }
    if (g_set_src) g_set_src(msg, STAGE1_UIPC_ROUTE);
    u8 *b = (u8 *)msg;
    b[0] = 0x7Eu;
    b[1] = 4u;
    b[2] = 0u;
    b[3] = 0u;
    wr_le32(b + 4u, seq);
    wr_le32(b + 8u, dst_va);
    b[12] = (u8)(size & 0xFFu);
    b[13] = (u8)((size >> 8) & 0xFFu);
    if (size == 0u) {
        b[14] = 0u;
        b[15] = 0u;
        wr_le32(b + 16u, seq);
    } else if (data) {
        for (u32 i = 0u; i < size; ++i) b[14u + i] = data[i];
    }
    if (g_snd(STAGE1_UIPC_ROUTE, msg) != 0) {
        (void)g_free_m(STAGE1_UIPC_ROUTE, msg);
        bus_unlock();
        uipc_unlock();
        return -2;
    }
    bus_unlock();
    int rc = uipc_wait_status_uipc_locked(seq, out_res);
    uipc_unlock();
    return rc;
}

int ubus_uipc_send_raw(const u8 *data, u32 size) {
    bus_lock();
    if (!g_valloc || !g_snd || !g_free_m || !data || !size || size > 64u) {
        bus_unlock();
        return -1;
    }
    void *msg = 0;
    if (g_valloc(STAGE1_UIPC_ROUTE, &msg, size, 1000) != 0 || !msg) {
        bus_unlock();
        return -1;
    }
    /* Match Sony appFw.so 0x2efbe50 native AP->CP source ID (0x80020002). */
    if (g_set_src) g_set_src(msg, 0x80020002u);
    memcpy(msg, data, size);
    if (g_snd(STAGE1_UIPC_ROUTE, msg) != 0) {
        (void)g_free_m(STAGE1_UIPC_ROUTE, msg);
        bus_unlock();
        return -2;
    }
    bus_unlock();
    return 0;
}

int ubus_uipc_cas_u32(u32 dst_va, u32 old_val, u32 new_val, u32 *out_res) {
    uipc_lock();
    bus_lock();
    if (!g_valloc || !g_snd || !g_free_m || !g_mapped) {
        bus_unlock();
        uipc_unlock();
        return -1;
    }
    u32 seq = ++g_uipc_seq;
    if (seq == 0u) seq = ++g_uipc_seq;
    void *msg = 0;
    if (g_valloc(STAGE1_UIPC_ROUTE, &msg, 20u, 1000) != 0 || !msg) {
        bus_unlock();
        uipc_unlock();
        return -1;
    }
    if (g_set_src) g_set_src(msg, STAGE1_UIPC_ROUTE);
    u8 *b = (u8 *)msg;
    b[0] = 0x7Eu;
    b[1] = 3u;
    b[2] = 4u;
    b[3] = 0u;
    wr_le32(b + 4u, dst_va);
    wr_le32(b + 8u, old_val);
    wr_le32(b + 12u, new_val);
    wr_le32(b + 16u, seq);
    if (g_snd(STAGE1_UIPC_ROUTE, msg) != 0) {
        (void)g_free_m(STAGE1_UIPC_ROUTE, msg);
        bus_unlock();
        uipc_unlock();
        return -2;
    }
    bus_unlock();
    int rc = uipc_wait_status_uipc_locked(seq, out_res);
    uipc_unlock();
    return rc;
}

int ubus_uipc_write_buf(u32 dst_va, const u8 *src, u32 len) {
    u32 off = 0u;
    while (off < len) {
        u32 chunk = len - off;
        if (chunk > 512u) chunk = 512u;
        u32 res = 99u;
        if (ubus_uipc_send_v4(dst_va + off, src + off, chunk, &res) != 0 || res != 0u) return -1;
        off += chunk;
    }
    return 0;
}

int ubus_uipc_zero_range(u32 base_va, u32 total_len, u32 *out_chunks_sent) {
    u32 sent = 0u;
    u32 off = 0u;
    while (off < total_len) {
        u32 page_len = total_len - off;
        if (page_len > 4096u) page_len = 4096u;
        u8 page_buf[4096];
        if (!ubus_read_cp_ro(base_va + off, page_buf, page_len)) return -1;
        u32 sub = 0u;
        while (sub < page_len) {
            u32 clen = page_len - sub;
            if (clen > 512u) clen = 512u;
            int nz = 0;
            for (u32 i = 0u; i < clen; ++i) {
                if (page_buf[sub + i] != 0u) { nz = 1; break; }
            }
            if (nz) {
                u32 res = 99u;
                if (ubus_uipc_send_v4(base_va + off + sub, g_bus_zero512, clen, &res) != 0 || res != 0u) {
                    if (out_chunks_sent) *out_chunks_sent = sent;
                    return -2;
                }
                ++sent;
            }
            sub += clen;
        }
        off += page_len;
    }
    if (out_chunks_sent) *out_chunks_sent = sent;
    return 0;
}

int ubus_count_nonzero_range(u32 base_va, u32 total_len, u32 *out_nz) {
    u32 nz = 0u;
    u32 off = 0u;
    bus_lock();
    while (off < total_len) {
        u32 chunk = total_len - off;
        if (chunk > 4096u) chunk = 4096u;
        if (!read_cp_ro_locked(base_va + off, g_bus_page, chunk)) {
            bus_unlock();
            return 0;
        }
        for (u32 i = 0; i < chunk; ++i) {
            if (g_bus_page[i] != 0u) ++nz;
        }
        off += chunk;
    }
    bus_unlock();
    *out_nz = nz;
    return 1;
}

int ubus_verify_cp_identity_and_stage1(u32 *out_l2_ro, u32 *out_s2, u32 *out_s3) {
    static const u32 id_addrs[4] = { 0x00128000u, 0x00256000u, 0x00348000u, 0x00897000u };
    static const u64 id_hashes[4] = { ID_FNV0, ID_FNV1, ID_FNV2, ID_FNV3 };
    bus_lock();
    for (u32 i = 0; i < 4u; ++i) {
        if (!read_cp_ro_locked(id_addrs[i], g_bus_page, 4096u)) { bus_unlock(); return -1; }
        if (ubus_fnv1a_64(g_bus_page, 4096u) != id_hashes[i]) { bus_unlock(); return -2; }
    }
    u8 tmp4[4];
    if (!read_cp_ro_locked(STAGE1_L1_PTR_VA, tmp4, 4u)) { bus_unlock(); return -3; }
    u32 l1_base = rd_le32(tmp4);
    if (l1_base < 0x00108000u || l1_base >= 0x02000000u || (l1_base & 0x3FFFu)) { bus_unlock(); return -4; }
    if (!read_cp_ro_locked(l1_base + (0x00Fu * 4u), tmp4, 4u)) { bus_unlock(); return -5; }
    u32 l1_e = rd_le32(tmp4);
    if ((l1_e & 3u) != 1u) { bus_unlock(); return -6; }
    if (!read_cp_ro_locked((l1_e & ~0x3FFu) + (0x41u * 4u), tmp4, 4u)) { bus_unlock(); return -7; }
    u32 l2_e = rd_le32(tmp4);
    if (out_l2_ro) *out_l2_ro = l2_e;
    if (!read_cp_ro_locked(STAGE1_HOOK_VA, tmp4, 4u)) { bus_unlock(); return -8; }
    u32 s2 = rd_le32(tmp4);
    if (!read_cp_ro_locked(STAGE1_HANDLER_VA, tmp4, 4u)) { bus_unlock(); return -9; }
    u32 s3 = rd_le32(tmp4);
    if (out_s2) *out_s2 = s2;
    if (out_s3) *out_s3 = s3;
    bus_unlock();
    if (l2_e != STAGE1_L2_RODATA_OK || s2 != STAGE1_HOOK_U32 || s3 != STAGE1_HANDLER_U32) return -10;
    return 0;
}

/* ==================== Unified Single-GOT-Hook libObj.so HUD ==================== */

struct hud_v2     { float x; float y; };
struct hud_color4 { u8 r; u8 g; u8 b; u8 a; };
struct hud_rect_spec { u16 x, y, w, h; struct hud_color4 col; };

typedef void  (*obj_draw_fb_fn)(void *);
typedef void *(*obj_singleton_fn)(void);
typedef void *(*obj_get_layer_fn)(void *, const u32 *);
typedef void *(*obj_root_of_fn)(void *);
typedef void  (*obj_sprite_c1_fn)(void *);
typedef void  (*obj_sprite_init_par_fn)(void *, u16, void *);
typedef void  (*obj_sprite_set_cnt_fn)(void *, u16);
typedef void  (*obj_sprite_set_pos_fn)(void *, u16, const struct hud_v2 *);
typedef void  (*obj_sprite_set_size_fn)(void *, u16, float, float);
typedef void  (*obj_sprite_set_col_fn)(void *, u16, const struct hud_color4 *);
typedef void  (*obj_elem_visible_fn)(void *, u8);
typedef void  (*obj_elem_detach_fn)(void *);
typedef void  (*obj_sprite_d1_fn)(void *);
typedef void  (*obj_gfx_invalidate_fn)(void);
typedef u16   (*obj_gfx_dim_fn)(void *);

static u64 g_hud_appfw_base = 0ull;
static u64 g_hud_libobj_base = 0ull;
static u32 g_hud_capable = 0u;
static u32 g_hud_yuv_area_ok = 0u;

static obj_draw_fb_fn         g_obj_draw_fb     = 0;
static obj_singleton_fn       g_obj_wgtsys      = 0;
static obj_singleton_fn       g_obj_gfxeng      = 0;
static obj_get_layer_fn       g_obj_get_layer   = 0;
static obj_root_of_fn         g_obj_root_of     = 0;
static obj_sprite_c1_fn       g_obj_sprite_c1   = 0;
static obj_sprite_init_par_fn g_obj_init_parent = 0;
static obj_sprite_set_cnt_fn  g_obj_set_count   = 0;
static obj_sprite_set_pos_fn  g_obj_set_pos     = 0;
static obj_sprite_set_size_fn g_obj_set_size    = 0;
static obj_sprite_set_col_fn  g_obj_set_color   = 0;
static obj_elem_visible_fn    g_obj_visible     = 0;
static obj_elem_detach_fn     g_obj_detach      = 0;
static obj_sprite_d1_fn       g_obj_sprite_d1   = 0;
static obj_gfx_invalidate_fn  g_obj_invalidate  = 0;
static obj_gfx_dim_fn         g_obj_canvas_w    = 0;
static obj_gfx_dim_fn         g_obj_canvas_h    = 0;

__attribute__((aligned(16))) static u8 g_hud_sprite_mem[0x120];
static volatile u32 g_hud_got_hooked    = 0u;
static volatile u32 g_hud_teardown_req  = 0u;
static volatile u32 g_hud_teardown_done = 0u;
static volatile u32 g_hud_ui_ticks      = 0u;
static volatile u32 g_hud_draws         = 0u;
static volatile u32 g_hud_green_draws   = 0u;
static volatile u32 g_hud_white_draws   = 0u;
static volatile u32 g_hud_hides         = 0u;
static volatile u32 g_hud_rejects       = 0u;
static volatile u32 g_hud_invalidates   = 0u;
static volatile u32 g_hud_canvas_wh     = 0u;

static u32   g_hud_constructed  = 0u;
static u32   g_hud_attached     = 0u;
static u32   g_hud_visible      = 0u;
static u32   g_hud_swaps_rem    = 0u;
static u32   g_hud_drawn_seq    = 0u;
static u32   g_hud_drawn_canvas = 0u;
static u32   g_hud_drawn_rect   = 0u;
static u32   g_hud_drawn_rt = 0u;
static u32 g_v10_hud;
u32 uhud_v10_sample(void) { return __atomic_load_n(&g_v10_hud,__ATOMIC_ACQUIRE); }
static void *g_hud_root         = 0;
static u64   g_last_hud_inv_ns  = 0ull;
static u32   g_last_pub_ticks   = 0u;

#define ACQ(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define REL(v,x) __atomic_store_n(&(v),(x),__ATOMIC_RELEASE)

typedef struct {
    volatile u32 seq;
    u32 panel, subj, picker;
    /* Menu state */
    u32 menu_open;
    u32 menu_cursor;
    u32 avail_mask;
    u32 all_avail;
    u32 fast_avail;
    u32 fast_on;
    u32 rt_on;
    u32 pc_on;
    u32 pc_win_ms;
    u32 ai_on;
    u32 face_prio_warn;
    /* Toast state */
    u32 toast_on;
    u32 toast_is_off;
    char toast4[4];
    /* AI live-view box overlay */
    UnifiedHudAiOverlay ai;
} UnifiedHudBox;

static UnifiedHudBox g_hb;
static u64 g_toast_expire_ns = 0ull;

static void hud_add_rect(struct hud_rect_spec *arr, u32 *cnt, u32 x, u32 y, u32 w, u32 h, struct hud_color4 c) {
    if (*cnt >= HUD_SPRITE_CAP || w == 0u || h == 0u) return;
    arr[*cnt] = (struct hud_rect_spec){ x, y, w, h, c };
    ++(*cnt);
}

static void hud_add_hollow_rect(struct hud_rect_spec *arr, u32 *cnt,
                                i32 x0, i32 y0, i32 x1, i32 y1, i32 thick,
                                u32 cw, u32 ch, struct hud_color4 c) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (i32)cw) x1 = (i32)cw;
    if (y1 > (i32)ch) y1 = (i32)ch;
    i32 bw = x1 - x0, bh = y1 - y0;
    if (bw < thick * 2 + 2 || bh < thick * 2 + 2) return;
    hud_add_rect(arr, cnt, (u32)x0, (u32)y0, (u32)bw, (u32)thick, c);
    hud_add_rect(arr, cnt, (u32)x0, (u32)(y1 - thick), (u32)bw, (u32)thick, c);
    hud_add_rect(arr, cnt, (u32)x0, (u32)(y0 + thick), (u32)thick, (u32)(bh - 2 * thick), c);
    hud_add_rect(arr, cnt, (u32)(x1 - thick), (u32)(y0 + thick), (u32)thick, (u32)(bh - 2 * thick), c);
}

static u32 um_ai_item_to_cls(u32 idx) {
    switch (idx) {
    case UM_AI_BIRD:   return 1u; /* P1S3_CLS_BIRD */
    case UM_AI_ANIMAL: return 2u; /* P1S3_CLS_ANIMAL */
    case UM_AI_INSECT: return 3u; /* P1S3_CLS_INSECT */
    case UM_AI_PLANE:  return 4u; /* P1S3_CLS_PLANE */
    case UM_AI_CAR:    return 5u; /* P1S3_CLS_CAR */
    case UM_AI_TRAIN:  return 6u; /* P1S3_CLS_TRAIN */
    case UM_AI_HUMAN:  return 7u; /* P1S3_CLS_HUMAN */
    default:           return 0u;
    }
}

#include "panel_labels.h"
typedef struct hud_rect_spec Rect;
typedef struct hud_color4 Ink;
static const Ink paper={221,221,221,255}, orange={255,136,17,255},
    shade={34,34,34,255}, cell={51,51,51,255}, faint={128,128,128,255},
    dark={0,0,0,255}, cyan={136,221,255,255};
#include "notice_panel.h"
static void label(Rect *r,u32 *n,u32 id,u32 x,u32 cy,int center,Ink ink) {
    if(nt_collect){nt_put(id,x,cy,center,ink);return;}
    const UiLabel *s=&labels_zh[id];
    if (center) x-=s->w/2;
    u32 y=cy-s->h/2;
    for (u32 i=0;i<s->count;i++) {
        const UiRun *a=&ui_runs[s->offset+i];
        ink.a=a->a;
        hud_add_rect(r,n,x+a->x,y+a->y,a->w,a->h,ink);
    }
}
static const u32 durations[]={0,100,300,500,700,1000};
static u32 duration_index(u32 enabled,u32 ms) {
    if (!enabled) return 0;
    for (u32 i=1;i<6;++i) if (durations[i]==ms) return i;
    return 0;
}
static u32 time_label(u32 ms) {u32 k=duration_index(1,ms);return k?TX_MS100+k-1:TX_OFF;}
static u32 legacy_label(const char *s) {
    static const char words[][4]={"ALL ","AUTO","BIRD","HUMN","ANIM","INSC","PLAN","CAR ","TRN ",
        "PCON","PCOF","AION","AIOF","RTON","RTOF","FAST","NORM"};
    static const u8 ids[]={TX_ALL,TX_AUTO,TX_BIRD,TX_HUMAN,TX_ANIMAL,TX_INSECT,TX_PLANE,TX_CAR,TX_TRAIN,
        TX_PC_ON,TX_PC_OFF,TX_AI_ON,TX_AI_OFF,TX_RT_ON,TX_RT_OFF,TX_FAST,TX_NORMAL};
    for (u32 i=0;i<sizeof(ids);i++) if (rd_le32(s)==rd_le32(words[i])) return ids[i];
    return s[1]=='1'?TX_MS1000:time_label((s[3]-'0')*100u);
}

static int pc_notice(const UnifiedHudBox *b) {
    return !b->menu_open && b->toast_on &&
        (rd_le32(b->toast4)==rd_le32("PCON") || rd_le32(b->toast4)==rd_le32("PCOF"));
}
#include "notice.inc"
#include "extra_hud.inc"
static void hud_append_toast_pill(struct hud_rect_spec *rects, u32 *cnt,
                                  const UnifiedHudBox *b, u32 cw, u32 ch) {
    if(a1_notice(rects,cnt,b,cw,ch))return;
    struct hud_color4 col_border = b->toast_is_off ? (struct hud_color4){130u, 130u, 130u, 255u}
                                                   : (struct hud_color4){255u, 153u,   0u, 255u};
    struct hud_color4 col_bg     = { 18u,  18u,  20u, 235u};
    struct hud_color4 col_white  = {250u, 250u, 250u, 255u};

    u32 card_w = 190u, card_h = 48u;
    u32 ox = (cw > card_w) ? (cw - card_w) / 2u : 10u;
    u32 oy = (ch > card_h + 62u) ? (ch - card_h - 62u) : 10u;
    hud_add_rect(rects, cnt, ox,      oy,      card_w,      card_h,      col_border);
    hud_add_rect(rects, cnt, ox + 2u, oy + 2u, card_w - 4u, card_h - 4u, col_bg);
    hud_add_rect(rects, cnt, ox + 8u, oy + 8u, 6u,          card_h - 16u, col_border);
    label(rects,cnt,legacy_label(b->toast4),ox+card_w/2,oy+24,1,col_white);
}

static u32 hud_render_unified_ui(void *sprite, const UnifiedHudBox *b, u32 cw, u32 ch) {
    /* Single display callback owns this buffer and the Sprite. No large UI stack frame. */
    static Rect frames[2][HUD_SPRITE_CAP];
    static u32 prior_count, front;
    const Rect *last=frames[front];
    front^=1;
    Rect *rects=frames[front];
    if (g_hud_drawn_seq==0xFFFFFFFFu) prior_count=0;
    u32 cnt = 0u;

    struct hud_color4 col_border = {255u, 153u,   0u, 255u};
    struct hud_color4 col_warn   = {255u,  64u,  32u, 255u};
    struct hud_color4 col_bg     = { 18u,  18u,  20u, 235u};
    struct hud_color4 col_hi     = {235u, 132u,   0u, 245u};
    struct hud_color4 col_blk    = { 12u,  12u,  12u, 220u};
    struct hud_color4 col_grey   = {160u, 160u, 160u, 220u};
    struct hud_color4 col_white  = {250u, 250u, 250u, 255u};
    struct hud_color4 col_dim    = {125u, 125u, 135u, 255u};
    struct hud_color4 col_green  = {  0u, 255u,  64u, 255u};
    struct hud_color4 col_cyan   = {  0u, 220u, 255u, 255u};
    struct hud_color4 col_mag    = {255u,  40u, 220u, 255u};
    struct hud_color4 col_yel    = {255u, 220u,   0u, 255u};
    struct hud_color4 col_dark   = { 55u,  55u,  60u, 255u};

    {
        const UnifiedHudAiOverlay *a = &b->ai;
        if (b->ai_on && a->mode != UHUD_MODE_HIDDEN) {
            struct hud_color4 col_prim = a->af_in_focus ? col_green : col_white;
            struct hud_color4 dot = col_grey;
            if (a->mode == UHUD_MODE_AF_HEAD)    dot = col_prim;
            if (a->mode == UHUD_MODE_AF_BODY)    dot = a->box_is_primary ? col_prim : col_cyan;
            if (a->mode == UHUD_MODE_AF_L0_EYE)  dot = col_mag;
            if (a->mode == UHUD_MODE_EYE_LOCKED) dot = col_yel;

            u32 dx = (cw >= 32u) ? (cw / 2u - 8u) : 12u;
            hud_add_rect(rects, &cnt, dx,      8u, 16u, 16u, col_blk);
            hud_add_rect(rects, &cnt, dx + 2u, 10u, 12u, 12u, dot);
            if (a->fast_on && dx >= 12u) {
                hud_add_rect(rects, &cnt, dx - 10u, 12u, 8u, 8u, col_blk);
                hud_add_rect(rects, &cnt, dx - 9u,  13u, 6u, 6u, col_cyan);
            }
            if (a->rt_recognized && dx + 28u <= cw) {
                hud_add_rect(rects, &cnt, dx + 18u, 12u, 8u, 8u, col_blk);
                hud_add_rect(rects, &cnt, dx + 19u, 13u, 6u, 6u, col_cyan);
            }

            int show_boxes = (a->mode == UHUD_MODE_AF_HEAD || a->mode == UHUD_MODE_AF_BODY ||
                              a->mode == UHUD_MODE_AF_L0_EYE);
            if (show_boxes && a->l1_w >= 160u && a->l1_h >= 120u) {
                /* Wide AF only. Native tracking owns its overlay. */
                int is_portrait_canvas = (cw == 480u && ch == 640u) ? 1 : 0;
                u32 phys_w = is_portrait_canvas ? 640u : cw;
                u32 phys_h = is_portrait_canvas ? 480u : ch;
                u32 img_w = phys_w;
                u32 img_h = (phys_w * a->l1_h) / a->l1_w;
                if (img_h > phys_h) {
                    img_h = phys_h;
                    img_w = (phys_h * a->l1_w) / a->l1_h;
                }
                u32 x_off = (phys_w > img_w) ? (phys_w - img_w) / 2u : 0u;
                u32 y_off = (phys_h > img_h) ? (phys_h - img_h) / 2u : 0u;
                int direct_portrait_yuv = 0;
                /* Read live Sony ILCE-1 4.00 YUV viewport (e.g. LCD (0,0,640,428) vs EVF (0,26,640,428)). */
                if (g_hud_yuv_area_ok && g_hud_appfw_base &&
                    ((cw == 640u && ch == 480u) || is_portrait_canvas)) {
                    u32 yx = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_X_BSS_RVA), __ATOMIC_RELAXED);
                    u32 yy = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_Y_BSS_RVA), __ATOMIC_RELAXED);
                    u32 yw = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_W_BSS_RVA), __ATOMIC_RELAXED);
                    u32 yh = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_H_BSS_RVA), __ATOMIC_RELAXED);
                    if (is_portrait_canvas && yw >= 160u && yh >= 240u && yh > yw &&
                        yx + yw <= cw && yy + yh <= ch) {
                        x_off = yx; y_off = yy; img_w = yw; img_h = yh;
                        direct_portrait_yuv = 1;
                    } else if (yw >= 160u && yh >= 120u && yx <= phys_w && yy <= phys_h &&
                               yx + yw <= phys_w && yy + yh <= phys_h) {
                        x_off = yx; y_off = yy; img_w = yw; img_h = yh;
                    }
                }
                u32 prot = (a->cam_rot == 1u) ? 1u : 3u;
#define HUD_MAP_BOX(bx0, by0, bx1, by1, sw, sh, ox0, oy0, ox1, oy1) do { \
    if (!is_portrait_canvas) { \
        (ox0) = (i32)(x_off + ((u32)(bx0) * img_w) / (sw)); \
        (oy0) = (i32)(y_off + ((u32)(by0) * img_h) / (sh)); \
        (ox1) = (i32)(x_off + ((u32)(bx1) * img_w) / (sw)); \
        (oy1) = (i32)(y_off + ((u32)(by1) * img_h) / (sh)); \
    } else if (direct_portrait_yuv) { \
        if (prot == 1u) { \
            (ox0) = (i32)(x_off + (((sh) - (u32)(by1)) * img_w) / (sh)); \
            (ox1) = (i32)(x_off + (((sh) - (u32)(by0)) * img_w) / (sh)); \
            (oy0) = (i32)(y_off + ((u32)(bx0) * img_h) / (sw)); \
            (oy1) = (i32)(y_off + ((u32)(bx1) * img_h) / (sw)); \
        } else { \
            (ox0) = (i32)(x_off + ((u32)(by0) * img_w) / (sh)); \
            (ox1) = (i32)(x_off + ((u32)(by1) * img_w) / (sh)); \
            (oy0) = (i32)(y_off + (((sw) - (u32)(bx1)) * img_h) / (sw)); \
            (oy1) = (i32)(y_off + (((sw) - (u32)(bx0)) * img_h) / (sw)); \
        } \
    } else { \
        i32 px0 = (i32)(x_off + ((u32)(bx0) * img_w) / (sw)); \
        i32 py0 = (i32)(y_off + ((u32)(by0) * img_h) / (sh)); \
        i32 px1 = (i32)(x_off + ((u32)(bx1) * img_w) / (sw)); \
        i32 py1 = (i32)(y_off + ((u32)(by1) * img_h) / (sh)); \
        if (prot == 1u) { \
            (ox0) = 480 - py1; (oy0) = px0; (ox1) = 480 - py0; (oy1) = px1; \
        } else { \
            (ox0) = py0; (oy0) = 640 - px1; (ox1) = py1; (oy1) = 640 - px0; \
        } \
    } \
} while (0)

                if (a->body_on) {
                    i32 x0, y0, x1, y1;
                    HUD_MAP_BOX(a->body_box[0], a->body_box[1], a->body_box[2], a->body_box[3],
                                a->l1_w, a->l1_h, x0, y0, x1, y1);
                    hud_add_hollow_rect(rects, &cnt, x0, y0, x1, y1,
                                        a->box_is_primary ? 3 : 2, cw, ch,
                                        a->box_is_primary ? col_prim : col_cyan);
                }
                if (a->head_on) {
                    i32 x0, y0, x1, y1;
                    HUD_MAP_BOX(a->head_box[0], a->head_box[1], a->head_box[2], a->head_box[3],
                                a->l1_w, a->l1_h, x0, y0, x1, y1);
                    hud_add_hollow_rect(rects, &cnt, x0, y0, x1, y1, 3, cw, ch, col_prim);
                }
                /* Auxiliary parts are internal search hints only. Keep the
                 * independently accepted L0 eye visible in wide AF. */
                if (a->eye_on) {
                    i32 x0, y0, x1, y1;
                    HUD_MAP_BOX(a->eye_box[0], a->eye_box[1], a->eye_box[2], a->eye_box[3],
                                a->l1_w * 2u, a->l1_h * 2u, x0, y0, x1, y1);
                    hud_add_hollow_rect(rects, &cnt, x0, y0, x1, y1, 3, cw, ch, col_mag);
                }
#undef HUD_MAP_BOX
            }
        }
        if (b->toast_on) {
            if (pc_notice(b) && cw>=320 && ch>=200) hud_precap_notice(rects,&cnt,b,cw,ch);
            else hud_append_toast_pill(rects, &cnt, b, cw, ch);
        }
    }

    if (prior_count!=cnt || !prior_count) g_obj_set_count(sprite, (u16)cnt);
    for (u32 i=0; i<cnt; ++i) {
        const Rect *a=&last[i], *b2=&rects[i];
        if (i>=prior_count || a->x!=b2->x || a->y!=b2->y) {
            struct hud_v2 pos = { (float)b2->x, (float)b2->y };
            g_obj_set_pos(sprite,(u16)i,&pos);
        }
        if (i>=prior_count || a->w!=b2->w || a->h!=b2->h)
            g_obj_set_size(sprite,(u16)i,(float)b2->w,(float)b2->h);
        if (i>=prior_count || rd_le32(&a->col)!=rd_le32(&b2->col))
            g_obj_set_color(sprite,(u16)i,&b2->col);
    }
    prior_count=cnt;
    return cnt;
}

static void hook_drawFramebuffer(void *gfx_engine);
static void hud_release_slot(volatile u64 *slot) {
    u64 ours=(u64)&hook_drawFramebuffer;
    (void)__atomic_compare_exchange_n(slot,&ours,(u64)g_obj_draw_fb,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
static void hook_drawFramebuffer(void *gfx_engine) {
    __atomic_fetch_add(&g_hud_ui_ticks, 1u, __ATOMIC_RELAXED);

    if (!g_hud_capable || !gfx_engine || !g_obj_draw_fb) {
        if (g_obj_draw_fb) g_obj_draw_fb(gfx_engine);
        return;
    }

    u32 teardown = __atomic_load_n(&g_hud_teardown_req, __ATOMIC_ACQUIRE);
    if (teardown) {
        nt_hide_from(0);
        if (g_hud_visible && g_hud_constructed) {
            g_obj_visible(g_hud_sprite_mem, 0u);
            g_hud_visible = 0u;
            g_hud_swaps_rem = 3u;
            if (g_obj_invalidate) g_obj_invalidate();
        }
        if (g_hud_swaps_rem > 0u) {
            --g_hud_swaps_rem;
            if (g_hud_swaps_rem > 0u && g_obj_invalidate) g_obj_invalidate();
            g_obj_draw_fb(gfx_engine);
            return;
        }
        nt_release();
        if (g_hud_attached) { g_obj_detach(g_hud_sprite_mem); g_hud_attached = 0u; }
        if (g_hud_constructed) { g_obj_sprite_d1(g_hud_sprite_mem); g_hud_constructed = 0u; }
        g_hud_root = 0;
        if (g_hud_appfw_base) {
            volatile u64 *got_slot = (volatile u64 *)(g_hud_appfw_base + APPFW_GOT_DRAW_FB_RVA);
            hud_release_slot(got_slot);
        }
        __atomic_store_n(&g_hud_got_hooked, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&g_hud_teardown_done, 1u, __ATOMIC_RELEASE);
        g_obj_draw_fb(gfx_engine);
        return;
    }

    UnifiedHudBox snap;
    u32 s1 = __atomic_load_n(&g_hb.seq, __ATOMIC_ACQUIRE);
    if ((s1 & 1u) != 0u) {
        g_obj_draw_fb(gfx_engine);
        return;
    }
    memcpy(&snap, (const void *)&g_hb, sizeof(snap));
    u32 s2 = __atomic_load_n(&g_hb.seq, __ATOMIC_ACQUIRE);
    if (s1 != s2) {
        g_obj_draw_fb(gfx_engine);
        return;
    }

    /* Live view can keep painting while the AI worker is preempted. Expire
     * the local snapshot only, even if the publisher's sequence hasn't moved. */
    u32 expired=0;
    if (snap.ai.af_in_focus && ubus_clock_ns(CLOCK_MONOTONIC)>=snap.ai.wide_until_ns) {
        snap.ai.af_in_focus=0;
        expired=4;
    }
    if ((snap.ai.rt_recognized || snap.ai.body_on || snap.ai.head_on || snap.ai.eye_on) &&
        ubus_clock_ns(CLOCK_MONOTONIC) - snap.ai.rt_observed_ns >= (snap.ai.rt_recognized ? 200000000ull : P1S3_WIDE_TICKS*500ull)) {
        expired=2;
        snap.ai.body_on=snap.ai.head_on=snap.ai.eye_on=snap.ai.aux_on=snap.ai.af_in_focus=0;
        snap.ai.rt_recognized = 0;
        snap.ai.mode = UHUD_MODE_ARMED;
    }
    int want_visible = (snap.menu_open || snap.toast_on || (snap.ai_on && snap.ai.mode != UHUD_MODE_HIDDEN));
    if (!(snap.menu_open && snap.panel) && !pc_notice(&snap)) nt_hide_from(0);
    if (!want_visible) {
        __atomic_store_n(&g_v10_hud,0,__ATOMIC_RELEASE);
        if (g_hud_visible && g_hud_constructed) {
            g_obj_visible(g_hud_sprite_mem, 0u);
            g_hud_visible = 0u;
            g_hud_drawn_seq = s1;
            g_hud_swaps_rem = 1u;
            if (g_obj_invalidate) g_obj_invalidate();
            __atomic_fetch_add(&g_hud_hides, 1u, __ATOMIC_RELAXED);
        } else if (g_hud_swaps_rem > 0u) {
            --g_hud_swaps_rem;
            if (g_obj_invalidate) g_obj_invalidate();
        }
        g_obj_draw_fb(gfx_engine);
        return;
    }

    u32 cw = (u32)g_obj_canvas_w(gfx_engine);
    u32 ch = (u32)g_obj_canvas_h(gfx_engine);
    if (cw < 320u || cw > 4096u || ch < 240u || ch > 4096u) {
        __atomic_fetch_add(&g_hud_rejects, 1u, __ATOMIC_RELAXED);
        g_obj_draw_fb(gfx_engine);
        return;
    }
    u32 cwh = (cw << 16) | (ch & 0xFFFFu);
    __atomic_store_n(&g_hud_canvas_wh, cwh, __ATOMIC_RELAXED);

    void *ws = g_obj_wgtsys();
    u32 aaa_id = LIBOBJ_AAA_LAYER_ID;
    void *layer = ws ? g_obj_get_layer(ws, &aaa_id) : 0;
    void *gfx_layer = layer ? *(void *const *)((const u8 *)layer + 0x68u) : 0;
    void *root = gfx_layer ? g_obj_root_of(gfx_layer) : 0;
    if (!root || *(const u64 *)root != (g_hud_libobj_base + LIBOBJ_ROOT_VPTR_RVA)) {
        __atomic_fetch_add(&g_hud_rejects, 1u, __ATOMIC_RELAXED);
        g_obj_draw_fb(gfx_engine);
        return;
    }

    nt_review();
    if (g_hud_attached && g_hud_root != root) {
        nt_release();
        if (g_hud_visible) { g_obj_visible(g_hud_sprite_mem, 0u); g_hud_visible = 0u; }
        g_obj_detach(g_hud_sprite_mem); g_hud_attached = 0u;
        if (g_hud_constructed) { g_obj_sprite_d1(g_hud_sprite_mem); g_hud_constructed = 0u; }
        g_hud_root = 0;
    }
    if (!g_hud_constructed) {
        memset(g_hud_sprite_mem, 0, sizeof(g_hud_sprite_mem));
        g_obj_sprite_c1(g_hud_sprite_mem);
        g_obj_init_parent(g_hud_sprite_mem, HUD_SPRITE_CAP, root);
        g_hud_constructed = 1u;
        g_hud_attached    = 1u;
        g_hud_root        = root;
        g_hud_drawn_seq   = 0xFFFFFFFFu;
    }

    u32 rect_key = (snap.ai.cam_rot & 3u) << 30;
    if (g_hud_yuv_area_ok && g_hud_appfw_base &&
        ((cw == 640u && ch == 480u) || (cw == 480u && ch == 640u))) {
        u32 yx = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_X_BSS_RVA), __ATOMIC_RELAXED);
        u32 yy = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_Y_BSS_RVA), __ATOMIC_RELAXED);
        u32 yw = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_W_BSS_RVA), __ATOMIC_RELAXED);
        u32 yh = __atomic_load_n((const volatile u32 *)(g_hud_appfw_base + APPFW_YUV_AREA_H_BSS_RVA), __ATOMIC_RELAXED);
        rect_key ^= ((yx & 0xFFu) << 22) ^ ((yy & 0xFFu) << 14) ^ ((yw & 0x3FFu) << 4) ^ (yh & 0x3FFu);
    }

    if (g_hud_drawn_seq != s1 || g_hud_drawn_canvas != cwh || g_hud_drawn_rect != rect_key ||
        g_hud_drawn_rt != (expired|snap.ai.rt_recognized) || !g_hud_visible) {
        u32 nrect = hud_render_unified_ui(g_hud_sprite_mem, &snap, cw, ch);
        if (nrect > 0u) {
            g_obj_visible(g_hud_sprite_mem, 1u);
            g_hud_visible = 1u;
            __atomic_fetch_add(&g_hud_draws, 1u, __ATOMIC_RELAXED);
            if (!snap.menu_open && snap.ai_on &&
                (snap.ai.mode == UHUD_MODE_AF_BODY || snap.ai.mode == UHUD_MODE_AF_HEAD ||
                 snap.ai.mode == UHUD_MODE_AF_L0_EYE)) {
                if (snap.ai.af_in_focus) __atomic_fetch_add(&g_hud_green_draws, 1u, __ATOMIC_RELAXED);
                else                     __atomic_fetch_add(&g_hud_white_draws, 1u, __ATOMIC_RELAXED);
            }
        } else if (g_hud_visible) {
            g_obj_visible(g_hud_sprite_mem, 0u);
            g_hud_visible = 0u;
        }
        g_hud_drawn_seq    = s1;
        g_hud_drawn_canvas = cwh;
        g_hud_drawn_rect   = rect_key;
        g_hud_drawn_rt     = expired|snap.ai.rt_recognized;
        u32 paint=(!snap.menu_open && snap.ai_on && nrect)?(snap.ai.source_seq&0x3fffffffu) |
            (snap.ai.rt_recognized?0x80000000u:0u) |
            ((snap.ai.body_on || snap.ai.head_on || snap.ai.eye_on)?0x40000000u:0u):0;
        __atomic_store_n(&g_v10_hud,paint,__ATOMIC_RELEASE);
    }

    g_obj_draw_fb(gfx_engine);
}

int uhud_init_symbols(u64 appfw_base, u64 libobj_base) {
    g_hud_appfw_base  = appfw_base;
    g_hud_libobj_base = libobj_base;
    g_hud_capable = 0u;
    if (!appfw_base || !libobj_base) return 0;

    /* Verify all 17 ILCE-1 4.00 libObj.so instruction fingerprints before enabling HUD */
    if (rd_le32((const void *)(libobj_base + LIBOBJ_DRAW_FB_RVA))         != 0xa9bc7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_WGTSYS_INST_RVA))     != 0x17fb951bu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_GFXENG_INST_RVA))     != 0x17fb9710u) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_GET_LAYER_RVA))       != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_ROOT_OF_RVA))         != 0x9100a000u) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_C1_RVA))       != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_INIT_PAR_RVA)) != 0xa9bd7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_SET_CNT_RVA))  != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_SET_POS_RVA))  != 0xa9bd7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_SET_SIZE_RVA)) != 0xa9bd7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_SET_COL_RVA))  != 0xa9bd7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_ELEM_VISIBLE_RVA))    != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_ELEM_DETACH_RVA))     != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_SPRITE_D1_RVA))       != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_GFX_INVALIDATE_RVA))  != 0xa9be7bfdu) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_GFX_CANVAS_W_RVA))    != 0x17ffbe91u) return 0;
    if (rd_le32((const void *)(libobj_base + LIBOBJ_GFX_CANVAS_H_RVA))    != 0x17ffbe9au) return 0;

    g_obj_draw_fb     = (obj_draw_fb_fn)(libobj_base + LIBOBJ_DRAW_FB_RVA);
    g_obj_wgtsys      = (obj_singleton_fn)(libobj_base + LIBOBJ_WGTSYS_INST_RVA);
    g_obj_gfxeng      = (obj_singleton_fn)(libobj_base + LIBOBJ_GFXENG_INST_RVA);
    g_obj_get_layer   = (obj_get_layer_fn)(libobj_base + LIBOBJ_GET_LAYER_RVA);
    g_obj_root_of     = (obj_root_of_fn)(libobj_base + LIBOBJ_ROOT_OF_RVA);
    g_obj_sprite_c1   = (obj_sprite_c1_fn)(libobj_base + LIBOBJ_SPRITE_C1_RVA);
    g_obj_init_parent = (obj_sprite_init_par_fn)(libobj_base + LIBOBJ_SPRITE_INIT_PAR_RVA);
    g_obj_set_count   = (obj_sprite_set_cnt_fn)(libobj_base + LIBOBJ_SPRITE_SET_CNT_RVA);
    g_obj_set_pos     = (obj_sprite_set_pos_fn)(libobj_base + LIBOBJ_SPRITE_SET_POS_RVA);
    g_obj_set_size    = (obj_sprite_set_size_fn)(libobj_base + LIBOBJ_SPRITE_SET_SIZE_RVA);
    g_obj_set_color   = (obj_sprite_set_col_fn)(libobj_base + LIBOBJ_SPRITE_SET_COL_RVA);
    g_obj_visible     = (obj_elem_visible_fn)(libobj_base + LIBOBJ_ELEM_VISIBLE_RVA);
    g_obj_detach      = (obj_elem_detach_fn)(libobj_base + LIBOBJ_ELEM_DETACH_RVA);
    g_obj_sprite_d1   = (obj_sprite_d1_fn)(libobj_base + LIBOBJ_SPRITE_D1_RVA);
    g_obj_invalidate  = (obj_gfx_invalidate_fn)(libobj_base + LIBOBJ_GFX_INVALIDATE_RVA);
    g_obj_canvas_w    = (obj_gfx_dim_fn)(libobj_base + LIBOBJ_GFX_CANVAS_W_RVA);
    g_obj_canvas_h    = (obj_gfx_dim_fn)(libobj_base + LIBOBJ_GFX_CANVAS_H_RVA);

    g_hud_got_hooked = 0u;
    g_hud_teardown_req = 0u;
    g_hud_teardown_done = 0u;
    g_hud_constructed = g_hud_attached = g_hud_visible = g_hud_swaps_rem = 0u;
    __atomic_store_n(&g_v10_hud,0,__ATOMIC_RELEASE);
    g_hud_drawn_seq = g_hud_drawn_canvas = g_hud_drawn_rect = g_hud_drawn_rt = 0u;
    g_hud_yuv_area_ok = 0u;
    if (rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_X_GET_RVA + 0u))  == 0xb0026ee0u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_X_GET_RVA + 4u))  == 0x91156000u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_X_GET_RVA + 8u))  == 0x91416000u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_X_GET_RVA + 12u)) == 0x911f2000u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_X_GET_RVA + 16u)) == 0xd65f03c0u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_Y_GET_RVA + 12u)) == 0x911fa000u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_W_GET_RVA + 12u)) == 0x91202000u &&
        rd_le32((const void *)(appfw_base + APPFW_YUV_AREA_H_GET_RVA + 12u)) == 0x9120a000u) {
        g_hud_yuv_area_ok = 1u;
    }
    g_hud_root = 0;
    g_hud_ui_ticks = g_hud_draws = g_hud_green_draws = g_hud_white_draws = 0u;
    g_hud_hides = g_hud_rejects = g_hud_invalidates = 0u;
    memset(&g_hb, 0, sizeof(g_hb));
    g_toast_expire_ns = 0ull;
    g_hud_capable = 1u;
    return 1;
}

int uhud_install_hook(void) {
    if (!g_hud_capable || !g_hud_appfw_base) return 0;
    if (__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) return 1;
    volatile u64 *got_slot = (volatile u64 *)(g_hud_appfw_base + APPFW_GOT_DRAW_FB_RVA);
    if (*got_slot != (u64)g_obj_draw_fb) return 0;
    __atomic_store_n(&g_hud_teardown_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_hud_teardown_done, 0u, __ATOMIC_RELEASE);
    u64 stock=(u64)g_obj_draw_fb;
    if (!__atomic_compare_exchange_n(got_slot,&stock,(u64)&hook_drawFramebuffer,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return 0;
    __atomic_store_n(&g_hud_got_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
}

static void *test_gfx;
void uhud_teardown_clean(int test_mode) {
    if (!__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) return;
    __atomic_store_n(&g_hud_teardown_req, 1u, __ATOMIC_RELEASE);
    if (g_obj_invalidate) g_obj_invalidate();
    /* Unicorn has no concurrent display thread. Drive its stock draw entry
       synchronously during this window, before freeing the DMA bus. */
    if (test_mode && test_gfx) {
        for (u32 k=0;k<6 && !ACQ(g_hud_teardown_done);k++) uhud_test_draw_tick(test_gfx);
        test_gfx=0;
    }
    if (!test_mode) {
        for (u32 i = 0; i < 60u; ++i) {
            if (__atomic_load_n(&g_hud_teardown_done, __ATOMIC_ACQUIRE)) break;
            if (g_obj_invalidate) g_obj_invalidate();
            ubus_sleep_us(10000u);
        }
    }
    if (!__atomic_load_n(&g_hud_teardown_done, __ATOMIC_ACQUIRE) && g_hud_appfw_base) {
        if (!g_hud_constructed && !g_hud_attached) {
            volatile u64 *got_slot = (volatile u64 *)(g_hud_appfw_base + APPFW_GOT_DRAW_FB_RVA);
            hud_release_slot(got_slot);
            __atomic_store_n(&g_hud_got_hooked, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&g_hud_teardown_done, 1u, __ATOMIC_RELEASE);
        } else {
            volatile u64 *got_slot = (volatile u64 *)(g_hud_appfw_base + APPFW_GOT_DRAW_FB_RVA);
            hud_release_slot(got_slot);
            __atomic_store_n(&g_hud_got_hooked, 0u, __ATOMIC_RELEASE);
        }
    }
}

int uhud_is_hooked(void) {
    return (int)__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE);
}
int uhud_is_visible(void) {
    return (int)g_hud_visible;
}
int uhud_is_constructed(void) {
    return (int)g_hud_constructed;
}

void uhud_test_draw_tick(void *gfx_engine) {
    test_gfx=gfx_engine;
    if (!g_hud_appfw_base) return;
    obj_draw_fb_fn fn = (obj_draw_fb_fn)(void *)__atomic_load_n(
        (u64 *)(g_hud_appfw_base + APPFW_GOT_DRAW_FB_RVA), __ATOMIC_ACQUIRE);
    if (fn) fn(gfx_engine);
}

void uhud_test_request_teardown(void) {
    __atomic_store_n(&g_hud_teardown_req, 1u, __ATOMIC_RELEASE);
}

static void uhud_poke_invalidate(int force) {
    if (!__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE) ||
        !g_obj_invalidate ||
        __atomic_load_n(&g_hud_teardown_req, __ATOMIC_ACQUIRE)) return;
    u32 ticks = __atomic_load_n(&g_hud_ui_ticks, __ATOMIC_RELAXED);
    u64 now_ns = ubus_clock_ns(CLOCK_MONOTONIC);
    u64 min_gap_ns = g_hb.ai.fast_on ? 10000000ull : 30000000ull;
    if (force || ticks == g_last_pub_ticks || now_ns < g_last_hud_inv_ns ||
        (now_ns - g_last_hud_inv_ns) >= min_gap_ns) {
        g_obj_invalidate();
        __atomic_fetch_add(&g_hud_invalidates, 1u, __ATOMIC_RELAXED);
        g_last_hud_inv_ns = now_ns;
        g_last_pub_ticks  = ticks;
    }
}

__attribute__((visibility("hidden"))) void look_invalidate(void){uhud_poke_invalidate(1);}
static volatile u32 g_hb_wr_lock = 0u;
static inline void hb_lock(void) {
    while (__atomic_test_and_set(&g_hb_wr_lock, __ATOMIC_ACQUIRE)) __asm__ volatile("yield" ::: "memory");
}
static inline void hb_unlock(void) {
    __atomic_clear(&g_hb_wr_lock, __ATOMIC_RELEASE);
}

/* The ACK belongs to the last published geometry. Notify the renderer
 * immediately, before L1 DMA/association/UIPC. Never light a successor. */
void uhud_wide_focus(u64 observed,u64 until,int test_mode) {
    int changed=0;
    hb_lock();
    UnifiedHudAiOverlay *a=&g_hb.ai;
    if (observed && a->rt_observed_ns==observed && !a->rt_recognized &&
        (a->body_on || a->head_on || a->eye_on) &&
        (a->wide_until_ns!=until || a->af_in_focus!=(until!=0))) {
        u32 seq=__atomic_load_n(&g_hb.seq,__ATOMIC_RELAXED);
        __atomic_store_n(&g_hb.seq,seq+1u,__ATOMIC_RELEASE);
        changed=a->af_in_focus!=(until!=0);
        a->wide_until_ns=until;
        a->af_in_focus=until!=0;
        __atomic_store_n(&g_hb.seq,seq+2u,__ATOMIC_RELEASE);
    }
    hb_unlock();
    if (changed) uhud_poke_invalidate(test_mode);
}

void uhud_publish_ai(const UnifiedHudAiOverlay *ov, int test_mode) {
    hb_lock();
    u32 s = __atomic_load_n(&g_hb.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&g_hb.seq, s + 1u, __ATOMIC_RELEASE);
    int rt_edge = g_hb.ai.rt_recognized != (ov ? ov->rt_recognized : 0u);
    if (ov) {
        g_hb.ai = *ov;
    } else {
        memset(&g_hb.ai, 0, sizeof(g_hb.ai));
    }
    g_hb.ai_on = uai_get_enabled();
    __atomic_store_n(&g_hb.seq, s + 2u, __ATOMIC_RELEASE);
    hb_unlock();
    if (rt_edge || (ov && ov->mode != UHUD_MODE_HIDDEN)) uhud_poke_invalidate(test_mode || rt_edge);
}

void uhud_show_toast4(const char lbl4[4], u32 is_off_style, u64 now_ns, int test_mode) {
    hb_lock();
    u32 s = __atomic_load_n(&g_hb.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&g_hb.seq, s + 1u, __ATOMIC_RELEASE);
    g_hb.menu_open    = 0u;
    g_hb.toast_on     = 1u;
    g_hb.toast_is_off = is_off_style ? 1u : 0u;
    for (int i = 0; i < 4; ++i) g_hb.toast4[i] = lbl4[i];
    g_toast_expire_ns = now_ns + (u64)UM_TOAST_MS * 1000000ull;
    __atomic_store_n(&g_hb.seq, s + 2u, __ATOMIC_RELEASE);
    hb_unlock();
    uhud_poke_invalidate(test_mode || (lbl4[0]=='P' && lbl4[1]=='C'));
}

void uhud_clear_toast(void) {
    if (!g_hb.toast_on && !g_hb.menu_open) return;
    hb_lock();
    u32 s = __atomic_load_n(&g_hb.seq, __ATOMIC_RELAXED);
    __atomic_store_n(&g_hb.seq, s + 1u, __ATOMIC_RELEASE);
    g_hb.menu_open = 0u;
    g_hb.toast_on  = 0u;
    g_toast_expire_ns = 0ull;
    __atomic_store_n(&g_hb.seq, s + 2u, __ATOMIC_RELEASE);
    hb_unlock();
    uhud_poke_invalidate(1);
}

void uhud_refresh_visibility(int live_view, int test_mode) {
    if (!live_view) {
        hb_lock();
        u32 s = __atomic_load_n(&g_hb.seq, __ATOMIC_RELAXED);
        __atomic_store_n(&g_hb.seq, s + 1u, __ATOMIC_RELEASE);
        g_hb.menu_open = 0u;
        g_hb.toast_on  = 0u;
        g_hb.ai.mode   = UHUD_MODE_HIDDEN;
        __atomic_store_n(&g_hb.seq, s + 2u, __ATOMIC_RELEASE);
        hb_unlock();
        uhud_poke_invalidate(test_mode);
    }
}

void uhud_get_stats(u32 *ui_ticks, u32 *draws, u32 *green_draws, u32 *white_draws,
                    u32 *aux_draws, u32 *hides, u32 *rejects, u32 *invalidates, u32 *canvas_wh) {
    if (ui_ticks)    *ui_ticks    = __atomic_load_n(&g_hud_ui_ticks, __ATOMIC_RELAXED);
    if (draws)       *draws       = __atomic_load_n(&g_hud_draws, __ATOMIC_RELAXED);
    if (green_draws) *green_draws = __atomic_load_n(&g_hud_green_draws, __ATOMIC_RELAXED);
    if (white_draws) *white_draws = __atomic_load_n(&g_hud_white_draws, __ATOMIC_RELAXED);
    if (aux_draws)   *aux_draws   = 0u; /* Legacy HUD field counts rendered parts only. */
    if (hides)       *hides       = __atomic_load_n(&g_hud_hides, __ATOMIC_RELAXED);
    if (rejects)     *rejects     = __atomic_load_n(&g_hud_rejects, __ATOMIC_RELAXED);
    if (invalidates) *invalidates = __atomic_load_n(&g_hud_invalidates, __ATOMIC_RELAXED);
    if (canvas_wh)   *canvas_wh   = __atomic_load_n(&g_hud_canvas_wh, __ATOMIC_RELAXED);
}

/* Native settings + pre-capture shortcut. State 2 ignores the held
 * key through release after a long press, shutter or UI transition. */
static u32 g_um_c_down     = 0u;
static u64 g_um_c_press_ns = 0ull;
static u32 g_um_opens      = 0u;
static u32 g_um_presses    = 0u;

static void nr_v2_reset(void);
static void nr_v2_detach(void);

void umenu_reset(void) {
    g_um_c_down = 0u;
    g_um_c_press_ns = 0ull;
    g_um_opens = 0u;
    g_um_presses = 0u;
    nr_v2_reset();
}

int umenu_is_open(void) { return 0; }
void umenu_detach(void) {
    nr_v2_detach();
    umenu_force_close();
}
void umenu_force_close(void) {
    g_um_c_down = 2;
    uhud_clear_toast();
}
u32 umenu_get_opens(void)   { return g_um_opens; }
u32 umenu_get_presses(void) { return g_um_presses; }

static int umenu_item_selectable(u32 idx) {
    if (idx == UM_PC_STEP || idx == UM_PC_TOGGLE) return 1;
    u32 avail = uai_get_avail_mask();
    int has_all = uai_has_all_model();
    int has_any_ai = (avail != 0u || has_all) ? 1 : 0;
    if (!has_any_ai) return 0;
    if (idx == UM_AI_TOGGLE) return 1;
    if (!uai_get_enabled()) return 0;
    if (idx == UM_AI_ALL)  return has_all;
    if (idx == UM_AI_AUTO) return 1;
    if (idx == UM_AI_FAST) return uai_has_large() ? 1 : 0;
    if (idx == UM_AI_RT)   return 1;
    u32 cls = um_ai_item_to_cls(idx);
    return ((avail & (1u << cls)) != 0u) ? 1 : 0;
}

#include "unified_ptp_turbo.h"
#include "settings_impl.h"
#include "native_menu_bridge.h"
#include "language.inc"

/* Lock-free snapshot + owner-thread command channel bridging Sony's AppFw UI thread
 * with unified_bus's menu owner thread (zero cross-thread mutation of V2 state). */
static volatile u32 g_nr_snap_idx[NR_ROWS];
static volatile u32 g_nr_snap_row_en = 0x3Fu;
static volatile u64 g_nr_snap_opt_en = 0x007FFFFFu;
static const    u32 g_nr_speed_vals[2] = { 0u, 2u }; /* 0=标准(192), 1=高精度(256); 极速(1) removed */
static const    u32 g_nr_row_key[NR_ROWS] = {
    V2_DURATION, V2_AI, V2_SUBJECT, V2_SPEED, V2_RT, V2_FTDMF, EXT_TRIGGER, EXT_R21, EXT_MIN, EXT_CLICK, EXT_LOOP, EXT_TIMER, EXT_SEC
#if ENABLE_PTP_TURBO
    , EXT_PTP_TURBO
#endif
};
#include "preferences.inc"
static volatile u32 g_nr_ui_lock     = 0u;
static volatile u32 g_nr_cmd_seq     = 0u;
static volatile u32 g_nr_cmd_row     = 0u;
static volatile u32 g_nr_cmd_val     = 0u;
static volatile u32 g_nr_ack_seq     = 0u;
static volatile u32 g_nr_ack_ok      = 0u;
static volatile u32 g_nr_owner_alive = 0u;
static i32          g_nr_install_st  = 0;

static void nr_v2_refresh_snapshot(void) {
    u32 d_idx = duration_index(uprecap_get_enabled(), uprecap_get_win_ms());
    REL(g_nr_snap_idx[0], d_idx);
    REL(g_nr_snap_idx[1], settings_get(V2_AI));
    REL(g_nr_snap_idx[2], settings_get(V2_SUBJECT));
    REL(g_nr_snap_idx[3], (settings_get(V2_SPEED) == 2u) ? 1u : 0u);
    REL(g_nr_snap_idx[4], settings_get(V2_RT));
    REL(g_nr_snap_idx[5], settings_get(V2_FTDMF));
    REL(g_nr_snap_idx[6], ext_trigger);

    u32 has_ai = umenu_item_selectable(UM_AI_TOGGLE) ? 1u : 0u;
    u32 ai_on  = (has_ai && uai_get_enabled()) ? 1u : 0u;
    u32 rmask  = 1u | (has_ai << 1) | (ai_on ? 0x1Cu : 0u) | (1u << 5);
    REL(g_nr_snap_idx[7],burst_choice);
    for(u32 r=8;r<NR_ROWS;r++)REL(g_nr_snap_idx[r],settings_get(g_nr_row_key[r]));
    rmask|=((1u<<(NR_ROWS-6u))-1u)<<6;
    REL(g_nr_snap_row_en, rmask);

    u64 omask = 0u;
    u32 bit = 0u;
    for (u32 r = 0u; r < 8u; ++r) {
        u32 key = g_nr_row_key[r];
        for (u32 j = 0u; j < g_nr_row_sizes[r]; ++j, ++bit) {
            u32 val = (key == V2_DURATION) ? durations[j] : (key == V2_SPEED) ? g_nr_speed_vals[j] : j;
            if (settings_allowed(key, val)) omask |= (1ull << bit);
        }
    }
    REL(g_nr_snap_opt_en, omask);
}

static u32 nr_v2_ui_get_idx(u32 row) {
    return (row < NR_ROWS) ? ACQ(g_nr_snap_idx[row]) : 0u;
}

static int nr_v2_ui_row_en(u32 row) {
    if (row >= NR_ROWS) return 0;
    return ((ACQ(g_nr_snap_row_en) >> row) & 1u) ? 1 : 0;
}

static int nr_v2_ui_opt_ok(u32 row, u32 idx) {
    if (row >= NR_ROWS || idx >= g_nr_row_sizes[row]) return 0;
    if(row==12u){
        u32 m=ACQ(g_nr_snap_idx[8]);
        return (m || idx>=2u) && (m<15u || !idx);
    }
    if(row>=8u)return 1;
    u32 bit = g_nr_row_base[row] + idx;
    return ((ACQ(g_nr_snap_opt_en) >> bit) & 1u) ? 1 : 0;
}

extern void a1_menu_log(u32,u32,u32,u32);
int a1_menu_pending(void){return ACQ(g_nr_cmd_seq)!=ACQ(g_nr_ack_seq);}
static int nr_v2_ui_set_idx(u32 row, u32 idx) {
    if (row >= NR_ROWS || idx >= g_nr_row_sizes[row]) return 0;
    if (!ACQ(g_nr_owner_alive)){a1_menu_log(0,row,idx,4);return 0;}
    while (__atomic_test_and_set(&g_nr_ui_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
    g_nr_cmd_row = row;
    g_nr_cmd_val = idx;
    u32 seq = ACQ(g_nr_cmd_seq) + 1u;
    a1_menu_log(seq,row,idx,0);
    REL(g_nr_cmd_seq, seq);
    int ok = 0,acked=0;
    for (u32 w = 0u; w < 150u; ++w) {
        if (ACQ(g_nr_ack_seq) == seq) {
            acked=1;ok = ACQ(g_nr_ack_ok) ? 1 : 0;
            break;
        }
        ubus_sleep_us(1000u);
    }
    __atomic_clear(&g_nr_ui_lock, __ATOMIC_RELEASE);
    a1_menu_log(seq,row,idx,acked?(ok?1:2):3);
    return ok;
}

static const A1NativeMenuOps g_v2_nr_ops = {
    .get_idx     = nr_v2_ui_get_idx,
    .row_enabled = nr_v2_ui_row_en,
    .opt_allowed = nr_v2_ui_opt_ok,
    .set_idx     = nr_v2_ui_set_idx,
    .use_zh      = (int (*)(void))0,
};

static void nr_v2_reset(void) {
    memset(&pref,0,sizeof pref);ext_trigger=2;burst_choice=1u;a1_bulb_choice=900;a1_timer_on=a1_sound_choice=0;__atomic_store_n(&a1_loop_choice,1,__ATOMIC_RELEASE);
    REL(g_nr_owner_alive, 0u);
    REL(g_nr_cmd_seq, 0u);
    REL(g_nr_ack_seq, 0u);
    REL(g_nr_ack_ok, 0u);
    __atomic_clear(&g_nr_ui_lock, __ATOMIC_RELEASE);
    if (!__atomic_load_n(&g_nr_installed, __ATOMIC_ACQUIRE)) {
        g_nr_install_st = 0;
    }
    ufl23_reset();
}

static void nr_v2_detach(void) {
    REL(g_nr_owner_alive, 0u);
    ufl23_detach();
}

static void nr_v2_owner_tick(u32 cur_subj, u64 now_ns, int test_mode) {
    nr_v2_refresh_snapshot();
    REL(g_nr_owner_alive, 1u);
    if (!test_mode && g_nr_install_st == 0 && g_hud_appfw_base && g_hud_libobj_base) {
        int rc = a1_native_menu_try_install_bases((uintptr_t)g_hud_appfw_base,
                                                  (uintptr_t)g_hud_libobj_base,
                                                  &g_v2_nr_ops);
        if (rc != 0) g_nr_install_st = rc;
    }
    ufl23_owner_tick(now_ns, g_nr_install_st, test_mode);
    u32 req = ACQ(g_nr_cmd_seq);
    if (req != g_nr_ack_seq) {
        u32 row = g_nr_cmd_row;
        u32 idx = g_nr_cmd_val;
        if (!test_mode) uai_probe_card_now();
        int ok = 0;
        if (row < NR_ROWS && idx < g_nr_row_sizes[row]) {
            u32 key = g_nr_row_key[row];
            u32 val = (key == V2_DURATION) ? durations[idx] : (key == V2_SPEED) ? g_nr_speed_vals[idx] : idx;
            ok = settings_set(key, val, cur_subj, now_ns);
            if(ok && row < 13u)pref_mark(row,now_ns);
            if(ok && key==EXT_CLICK && !test_mode)++a1_sound_menu_seq;
        }
        nr_v2_refresh_snapshot();
        REL(g_nr_ack_ok, ok ? 1u : 0u);
        REL(g_nr_ack_seq, req);
        if(!test_mode)a1_menu_log(req,row,idx,ok?5:6);
    }
}

__attribute__((visibility("default"))) u32 unified_test_native_menu_state(void) {
    u32 tot = 0u;
    for (u32 i = 0u; i < NR_ROWS; ++i) tot += __atomic_load_n(&g_nr_commits[i], __ATOMIC_RELAXED);
    return (__atomic_load_n(&g_nr_installed, __ATOMIC_ACQUIRE) ? (1u << 31) : 0u) |
           ((tot & 0xFFFFu) << 15) |
           (__atomic_load_n(&g_nr_str_hits, __ATOMIC_RELAXED) & 0x7FFFu);
}

__attribute__((visibility("default"))) int unified_test_native_menu_try_install(u64 appfw_base, u64 libobj_base) {
    nr_v2_refresh_snapshot();
    return a1_native_menu_try_install_bases((uintptr_t)appfw_base, (uintptr_t)libobj_base, &g_v2_nr_ops);
}

__attribute__((visibility("default"))) u32 unified_test_native_menu_post_cmd(u32 row, u32 idx) {
    g_nr_cmd_row = row;
    g_nr_cmd_val = idx;
    u32 seq = ACQ(g_nr_cmd_seq) + 1u;
    REL(g_nr_cmd_seq, seq);
    return seq;
}

__attribute__((visibility("default"))) u32 unified_test_native_menu_poll_ack(u32 *out_ok) {
    if (out_ok) *out_ok = ACQ(g_nr_ack_ok);
    return ACQ(g_nr_ack_seq);
}

__attribute__((visibility("default"))) u32 unified_test_native_menu_read_snap(u32 row) {
    return nr_v2_ui_get_idx(row);
}
void umenu_poll(int s1, int s2, int c_key, int live_view, int shooting_now,
                u32 cur_subj, u64 now_ns, int test_mode) {
    nr_v2_owner_tick(cur_subj, now_ns, test_mode);
    if(!test_mode && g_nr_install_st>0 && live_view && !c_key && !s1 && !s2 && !shooting_now && !uprecap_is_busy()){
        pref_idle(cur_subj,now_ns);
        uptp_pref_idle(now_ns);
    }
    if (g_hb.toast_on && (!live_view || now_ns >= g_toast_expire_ns))
        uhud_clear_toast();
    if (live_view) uai_on_sony_subj_conflict_check(cur_subj, now_ns);
    if (!live_view || s1 || s2 || shooting_now || g_um_c_down == 2) {
        g_um_c_down = c_key ? 2u : 0u;
        return;
    }
    if (!g_um_c_down) {
        if (c_key) { g_um_c_down = 1; g_um_c_press_ns = now_ns; }
        return;
    }
    if (c_key && (now_ns < g_um_c_press_ns ||
        now_ns - g_um_c_press_ns < (u64)UM_LONG_MS * 1000000ull)) return;
    g_um_c_down = c_key ? 2u : 0u;
    ++g_um_presses;
    uprecap_on_menu_toggle(now_ns);
    pref_mark(0,now_ns);
    nr_v2_refresh_snapshot();
    u32 en = uprecap_get_enabled();
    uhud_show_toast4(en ? "PCON" : "PCOF", !en, now_ns, test_mode);
}

#include "audio_bank.inc"
