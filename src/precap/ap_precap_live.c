/*
 * ILCE-1 (gen-1) 4.00 Phase B v1.5: AP M4-Coordinated Resident + CP RAM Control Modules
 *
 * Strictly fixed to Sony ILCE-1 (gen-1) official firmware 4.00.
 * ZERO OSPI NOR flash writes; ZERO /dev/nflasha5 writes; ZERO RWX segments.
 * DT_NEEDED=["libdl.so.2"], imports <= {"dladdr", "dlsym"}.
 *
 * Compile modes:
 *   -DPRECAP_AP_MODE=1 -> build/a1-cp-precap-resident.so (linked with -Wl,-z,now -Wl,-z,nodelete, NO SONAME=libJit.so)
 *       Verifies Stage 1 CP UIPC v4 base + boot_gap all-zero, loads cp_precap.bin into
 *       CP VA 0x0010A000..0x0010AFFF (single 4 KiB page), flips L2 PTE 0x015E0028,
 *       attaches 2 verified CP bl hooks (0x003EFB52 & 0x003EC832), then runs the
 *       M4-coordinated AP resident monitor (180 ms S1 debounce, 38 read-only guards,
 *       half-press audio mute 7->5->7, zero C-key confirmation beeps, M4 AAA Private
 *       Sprite HUD banner via appFw.so + 0x50a02d0 .got.plt for 5-stop seconds cycle
 *       0.1/0.3/0.5/0.7/1.0s & OFF, PENDING_S1 seamless re-arm, libmpr.so CapIdTbl refill,
 *       whole-group SSR deferral with 256-slot non-destructive first-ev9 tag sync,
 *       lock-free stock SSR callbacks, ev2 N-E adjustment, zero-lamp S1 cancel +
 *       EID_BB_OUT 0x3012, Suspend-to-RAM survival with clean CP+HUD uninstall on power-switch
 *       OFF and automatic CP+HUD reinstall on wake, automatic 21,376 B CP status snapshots,
 *       and clean reverse-order CP+AP+HUD uninstall on USB replug).
 *       Receipts: /tmp_wbshd/a1-cp-precap-log.bin + /tmp_wbshd/a1-cp-precap-status.bin
 *
 *   -DPRECAP_AP_MODE=2 -> build/a1-cp-precap-status.so (standalone non-nodelete)
 *       100% pure read-only DMA dump (sen_dma_transfer(0) ONLY; 0 UIPC sends, 0 writes).
 *       Dumps 128 B PrecapStatusEnvelope + 21,248 B CP RAM = 21,376 B.
 *       Receipt: /tmp_wbshd/a1-cp-precap-status.bin
 *
 *   -DPRECAP_AP_MODE=3 -> build/a1-cp-precap-uninstall.so (standalone non-nodelete)
 *       Standalone idempotent reverse-order CP RAM uninstaller:
 *         1) restore 2 bl hooks (LDE -> STAGE) via UIPC v3 CAS
 *         2) 20 ms quiesce
 *         3) restore L2 PTE 0x015E0028 -> 0x0010A41F (and 0x015E002C if ever flipped)
 *         4) zero 0x0010A000..0x0010AFFF & 0x0010C000..0x001112FF + verify all-zero
 *       Receipt: /tmp_wbshd/a1-cp-precap-uninstall.bin
 */

#include "cp_precap/precap_abi.h"
#include "build/precap_blobs.h"

#ifndef PRECAP_AP_MODE
#define PRECAP_AP_MODE 2
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef int16_t  i16;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

enum {
    SYS_unlinkat   = 35,
    SYS_renameat   = 38,
    SYS_fstatfs    = 44,
    SYS_openat     = 56,
    SYS_close      = 57,
    SYS_read       = 63,
    SYS_write      = 64,
    SYS_nanosleep  = 101,
    SYS_clock_get  = 113,
    SYS_getpid     = 172,
    SYS_munmap     = 215,
    SYS_mmap       = 222,
    SYS_mprotect   = 226,
    PROT_READ      = 1,
    PROT_WRITE     = 2,
    PROT_EXEC      = 4,
    AT_FDCWD       = -100,
    O_RDONLY       = 0,
    O_WRONLY       = 1,
    O_CREAT        = 0100,
    O_TRUNC        = 01000,
    A64_O_DIR      = 0x4000,
    A64_O_RDWR_SYNC = 0x101002,
    CLOCK_REALTIME  = 0,
    CLOCK_MONOTONIC = 1,
};

extern void *dlsym(void *handle, const char *symbol);
#if PRECAP_AP_MODE == 1
struct dl_info { const char *file; void *base; const char *symbol; void *symbol_address; };
extern int dladdr(const void *, struct dl_info *);
#endif
#define RTLD_DEFAULT ((void *)0)

__attribute__((visibility("hidden"))) void *memset(void *dst, int c, unsigned long n) {
    u8 *p = (u8 *)dst;
    for (unsigned long i = 0; i < n; ++i) p[i] = (u8)c;
    return dst;
}

__attribute__((visibility("hidden"))) void *memcpy(void *dst, const void *src, unsigned long n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (unsigned long i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

static inline i64 sc6(i64 n, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    register i64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory", "cc");
    return x0;
}

#if PRECAP_AP_MODE == 1
static inline u8  load_u8(const void *p)  { u8  v; memcpy(&v, p, 1); return v; }
static inline u32 load_u32(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static inline u64 load_u64(const void *p) { u64 v; memcpy(&v, p, 8); return v; }
static inline void store_u64(void *p, u64 v) { memcpy(p, &v, 8); }
#endif

static u32 load_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#if PRECAP_AP_MODE == 1 || PRECAP_AP_MODE == 2
static u16 load_le16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}
#endif
#if PRECAP_AP_MODE != 2
static void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}
#endif

static u64 fnv1a_64(const u8 *b, u32 n) {
    u64 h = 14695981039346656037ull;
    for (u32 i = 0; i < n; ++i) {
        h ^= (u64)b[i];
        h *= 1099511628211ull;
    }
    return h;
}

static u64 clock_ns(i32 clk_id) {
    u64 ts[2] = {0, 0};
    sc6(SYS_clock_get, (i64)clk_id, (i64)ts, 0, 0, 0, 0);
    return ts[0] * 1000000000ull + ts[1];
}

typedef u64  (*dmm_alloc_fn)(u32 size, u32 *out_handle);
typedef void (*dmm_free_fn)(u32 handle);
typedef u32  (*sen_dma_fn)(u32 dir, u64 cp_addr, u64 ap_phys, u32 size);

#if PRECAP_AP_MODE != 2
typedef i32  (*osal_valloc_fn)(u32 route, void **out_msg, u32 size, i32 timeout);
typedef void (*osal_set_src_fn)(void *msg, u32 src);
typedef i32  (*osal_snd_fn)(u32 route, void *msg);
typedef i32  (*osal_free_fn)(u32 route, void *msg);
#endif

/* Shared CP DMA + Stage 1 UIPC v4 channel state */
static dmm_alloc_fn g_alloc = 0;
static dmm_free_fn  g_free  = 0;
static sen_dma_fn   g_dma   = 0;
static u64 g_phys = 0, g_map_base = 0, g_map_len = 0, g_mapped = 0;
static u32 g_handle = 0;
static u8  g_page[4096] __attribute__((aligned(64)));

#if PRECAP_AP_MODE != 2
static u8  g_zero512[512];
static osal_valloc_fn  g_valloc  = 0;
static osal_set_src_fn g_set_src = 0;
static osal_snd_fn     g_snd     = 0;
static osal_free_fn    g_free_m  = 0;
static u32             g_seq     = 0;
#endif

static int cp_dma_setup(void) {
    if (g_mapped) return 1;
    g_alloc = (dmm_alloc_fn)dlsym(RTLD_DEFAULT, "_Z9dmm_allocjPj");
    g_free  = (dmm_free_fn)dlsym(RTLD_DEFAULT, "_Z8dmm_freej");
    g_dma   = (sen_dma_fn)dlsym(RTLD_DEFAULT, "sen_dma_transfer");
    if (!g_alloc || !g_free || !g_dma) return 0;

    g_handle = 0;
    g_phys = g_alloc(4096u, &g_handle);
    if (!g_phys || (g_phys & 63ull) || g_phys < 0x400000000ull || g_phys + 4096ull > 0x500000000ull)
        return 0;

    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)"/dev/mem", A64_O_RDWR_SYNC, 0, 0, 0);
    if (fd < 0) {
        g_free(g_handle);
        g_handle = 0;
        g_phys = 0;
        return 0;
    }
    u64 lead = g_phys & 4095ull;
    g_map_len = (lead + 4096ull + 4095ull) & ~4095ull;
    i64 m = sc6(SYS_mmap, 0, (i64)g_map_len, 3, 1, fd, (i64)(g_phys - lead));
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (m < 0 || ((u64)m & 4095ull)) {
        g_free(g_handle);
        g_handle = 0;
        g_phys = 0;
        return 0;
    }
    g_map_base = (u64)m;
    g_mapped = g_map_base + lead;
    return 1;
}

static void cp_dma_teardown(void) {
    if (g_map_base && g_map_len) {
        sc6(SYS_munmap, (i64)g_map_base, (i64)g_map_len, 0, 0, 0, 0);
        g_map_base = 0;
        g_mapped = 0;
        g_map_len = 0;
    }
    if (g_free && g_handle) {
        g_free(g_handle);
        g_handle = 0;
        g_phys = 0;
    }
}

static int read_cp_ro(u32 cp_va, u8 *dst, u32 count) {
    if (!g_mapped || !g_dma || !count || count > 4096u) return 0;
    u32 aligned_va = cp_va & ~63u;
    u32 lead = cp_va - aligned_va;
    u32 aligned_len = (lead + count + 63u) & ~63u;
    if (aligned_len > 4096u) return 0;
    volatile u8 *p = (volatile u8 *)g_mapped;
    for (u32 i = 0; i < aligned_len; ++i) p[i] = 0xeeu;
    if (g_dma(0u, (u64)aligned_va, g_phys, aligned_len) != 0u) return 0;
    for (u32 i = 0; i < count; ++i) dst[i] = p[lead + i];
    return 1;
}

static int read_cp_u32(u32 cp_va, u32 *out) {
    u8 b[4];
    if (!read_cp_ro(cp_va, b, 4u)) return 0;
    *out = load_le32(b);
    return 1;
}

static int verify_cp_identity_and_stage1(u32 *out_l2_ro, u32 *out_s2, u32 *out_s3) {
    static const u32 id_addrs[4] = { 0x00128000u, 0x00256000u, 0x00348000u, 0x00897000u };
    static const u64 id_hashes[4] = {
        PRECAP_ID_FNV0, PRECAP_ID_FNV1, PRECAP_ID_FNV2, PRECAP_ID_FNV3
    };
    for (u32 i = 0; i < 4u; ++i) {
        if (!read_cp_ro(id_addrs[i], g_page, 4096u)) return -1;
        if (fnv1a_64(g_page, 4096u) != id_hashes[i]) return -2;
    }

    u32 l1_base = 0, l1_e = 0, l2_e = 0;
    if (!read_cp_u32(STAGE1_L1_PTR_VA, &l1_base)) return -3;
    if (l1_base < 0x00108000u || l1_base >= 0x02000000u || (l1_base & 0x3fffu)) return -4;
    if (!read_cp_u32(l1_base + (0x00fu * 4u), &l1_e)) return -5;
    if ((l1_e & 3u) != 1u) return -6;
    if (!read_cp_u32((l1_e & ~0x3ffu) + (0x41u * 4u), &l2_e)) return -7;
    if (out_l2_ro) *out_l2_ro = l2_e;

    u32 s2_u32 = 0, s3_u32 = 0;
    if (!read_cp_u32(STAGE1_HOOK_VA, &s2_u32)) return -8;
    if (!read_cp_u32(STAGE1_HANDLER_VA, &s3_u32)) return -9;
    if (out_s2) *out_s2 = s2_u32;
    if (out_s3) *out_s3 = s3_u32;

    if (l2_e != STAGE1_L2_RODATA_OK || s2_u32 != STAGE1_HOOK_U32 || s3_u32 != STAGE1_HANDLER_U32)
        return -10;
    return 0;
}

static void write_file_all(const char *path, const u8 *buf, u32 len) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0);
    if (fd < 0) return;
    u32 off = 0;
    while (off < len) {
        i64 w = sc6(SYS_write, fd, (i64)(buf + off), (i64)(len - off), 0, 0, 0);
        if (w <= 0) break;
        off += (u32)w;
    }
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
}

#if PRECAP_AP_MODE == 1 || PRECAP_AP_MODE == 2
/* Shared 21,376 B pure read-only CP status snapshot builder (MODE 1 resident + MODE 2 standalone) */
static u8 g_status_buf[sizeof(PrecapStatusEnvelope) + PRECAP_DATA_SIZE] __attribute__((aligned(64)));

static void capture_cp_status_snapshot_unlocked(u64 t0, u64 real0) {
    memset(g_status_buf, 0, sizeof(g_status_buf));

    PrecapStatusEnvelope *env = (PrecapStatusEnvelope *)g_status_buf;
    env->magic      = PRECAP_STATUS_MAGIC;
    env->version    = PRECAP_VERSION;
    env->ap_mono_ns = t0;
    env->ap_real_ns = real0;
    env->data_bytes = PRECAP_DATA_SIZE;

    if (!g_mapped) {
        env->dma_errs = 0x1000u;
        return;
    }

    u32 l2_ro = 0, s2 = 0, s3 = 0;
    int vrc = verify_cp_identity_and_stage1(&l2_ro, &s2, &s3);
    env->l2_00f41000 = l2_ro;
    env->cp_id_ok = (vrc == 0) ? 1u : 0u;

    u32 errs = 0;
    if (!read_cp_u32(PRECAP_L2_PTE0_VA, &env->l2_0010a000)) ++errs;
    if (!read_cp_u32(PRECAP_L2_PTE1_VA, &env->l2_0010b000)) ++errs;
    if (!read_cp_u32(HOOK_STAGE_VA, &env->hook_stage_u32)) ++errs;
    if (!read_cp_u32(HOOK_LDE_VA, &env->hook_lde_u32)) ++errs;

    if (!read_cp_u32(CP_VA_D_8,  &env->snap_d_8))  ++errs;
    if (!read_cp_u32(CP_VA_L_10, &env->snap_l_10)) ++errs;
    if (!read_cp_u32(CP_VA_L_20, &env->snap_l_20)) ++errs;
    if (!read_cp_u32(CP_VA_Q_0,  &env->snap_q_0))  ++errs;

    u8 tmp4[4];
    if (read_cp_ro(CP_VA_T_U16, tmp4, 2u)) env->snap_t_u16 = load_le16(tmp4); else ++errs;
    if (!read_cp_ro(CP_VA_FB3_0, env->snap_fb3, 3u)) ++errs;

    u8 *dst = g_status_buf + sizeof(PrecapStatusEnvelope);
    u32 off = 0;
    while (off < PRECAP_DATA_SIZE) {
        u32 chunk = PRECAP_DATA_SIZE - off;
        if (chunk > 4096u) chunk = 4096u;
        if (!read_cp_ro(PRECAP_CTRL_VA + off, dst + off, chunk)) ++errs;
        off += chunk;
    }

    env->dma_errs   = errs;
    env->data_fnv64 = fnv1a_64(dst, PRECAP_DATA_SIZE);
    env->elapsed_us = (u32)((clock_ns(CLOCK_MONOTONIC) - t0) / 1000ull);
}
#endif

#if PRECAP_AP_MODE != 2
static void sleep_us(u32 us) {
    u64 ts[2];
    ts[0] = us / 1000000u;
    ts[1] = (u64)(us % 1000000u) * 1000ull;
    sc6(SYS_nanosleep, (i64)ts, 0, 0, 0, 0, 0);
}

static int uipc_setup(u64 t0) {
    g_valloc  = (osal_valloc_fn)dlsym(RTLD_DEFAULT, "osal_valloc_msg_wait");
    g_set_src = (osal_set_src_fn)dlsym(RTLD_DEFAULT, "osal_set_msg_src");
    g_snd     = (osal_snd_fn)dlsym(RTLD_DEFAULT, "osal_snd_msg");
    g_free_m  = (osal_free_fn)dlsym(RTLD_DEFAULT, "osal_free_msg");
    if (!g_valloc || !g_snd || !g_free_m) return 0;
    g_seq = (u32)((t0 >> 8) & 0x00ffff00u) | 0xB2000000u;
    if (g_seq == 0u) g_seq = 0xB2000001u;
    return 1;
}

static u32 next_seq(void) {
    ++g_seq;
    if (g_seq == 0u) g_seq = 1u;
    return g_seq;
}

static int uipc_wait_status(u32 seq, u32 *out_res) {
    u8 st[16];
    for (u32 iter = 0; iter < 500u; ++iter) {
        sleep_us(iter < 25u ? 200u : 1000u);
        if (read_cp_ro(STAGE1_STATUS_VA, st, 16u)) {
            if (load_le32(st) == STAGE1_STATUS_MAGIC && load_le32(st + 4) == seq) {
                *out_res = load_le32(st + 8);
                return 0;
            }
        }
    }
    return -3;
}

static int uipc_send_v4(u32 dst_va, const u8 *data, u32 size, u32 *out_res) {
    u32 seq = next_seq();
    u32 msg_len = (size == 0u) ? 20u : (8u + 6u + size);
    void *msg = 0;
    if (g_valloc(STAGE1_UIPC_ROUTE, &msg, msg_len, 1000) != 0 || !msg) return -1;
    if (g_set_src) g_set_src(msg, STAGE1_UIPC_ROUTE);
    u8 *b = (u8 *)msg;
    b[0] = 0x7Eu;
    b[1] = 4u;
    b[2] = 0u;
    b[3] = 0u;
    put_le32(b + 4, seq);
    put_le32(b + 8, dst_va);
    b[12] = (u8)(size & 0xffu);
    b[13] = (u8)((size >> 8) & 0xffu);
    if (size == 0u) {
        b[14] = 0u;
        b[15] = 0u;
        put_le32(b + 16, seq);
    } else {
        for (u32 i = 0; i < size; ++i) b[14u + i] = data[i];
    }
    if (g_snd(STAGE1_UIPC_ROUTE, msg) != 0) {
        g_free_m(STAGE1_UIPC_ROUTE, msg);
        return -2;
    }
    return uipc_wait_status(seq, out_res);
}

static int uipc_cas_u32(u32 dst_va, u32 old_val, u32 new_val, u32 *out_res) {
    u32 seq = next_seq();
    void *msg = 0;
    if (g_valloc(STAGE1_UIPC_ROUTE, &msg, 20u, 1000) != 0 || !msg) return -1;
    if (g_set_src) g_set_src(msg, STAGE1_UIPC_ROUTE);
    u8 *b = (u8 *)msg;
    b[0] = 0x7Eu;
    b[1] = 3u;
    b[2] = 4u;
    b[3] = 0u;
    put_le32(b + 4, dst_va);
    put_le32(b + 8, old_val);
    put_le32(b + 12, new_val);
    put_le32(b + 16, seq);
    if (g_snd(STAGE1_UIPC_ROUTE, msg) != 0) {
        g_free_m(STAGE1_UIPC_ROUTE, msg);
        return -2;
    }
    return uipc_wait_status(seq, out_res);
}

#if PRECAP_AP_MODE == 1
static int uipc_write_buf(u32 dst_va, const u8 *src, u32 len) {
    u32 off = 0;
    while (off < len) {
        u32 chunk = len - off;
        if (chunk > 512u) chunk = 512u;
        u32 res = 99u;
        int rc = uipc_send_v4(dst_va + off, src + off, chunk, &res);
        if (rc != 0 || res != 0u) return -1;
        off += chunk;
    }
    return 0;
}
#endif

static int uipc_zero_range(u32 base_va, u32 total_len, u32 *out_chunks_sent) {
    u32 sent = 0;
    u32 off = 0;
    while (off < total_len) {
        u32 page_len = total_len - off;
        if (page_len > 4096u) page_len = 4096u;
        if (!read_cp_ro(base_va + off, g_page, page_len)) return -1;
        u32 sub = 0;
        while (sub < page_len) {
            u32 clen = page_len - sub;
            if (clen > 512u) clen = 512u;
            int nz = 0;
            for (u32 i = 0; i < clen; ++i) {
                if (g_page[sub + i] != 0u) { nz = 1; break; }
            }
            if (nz) {
                u32 res = 99u;
                int rc = uipc_send_v4(base_va + off + sub, g_zero512, clen, &res);
                if (rc != 0 || res != 0u) return -2;
                ++sent;
            }
            sub += clen;
        }
        off += page_len;
    }
    if (out_chunks_sent) *out_chunks_sent = sent;
    return 0;
}

static int count_nonzero_range(u32 base_va, u32 total_len, u32 *out_nz) {
    u32 nz = 0;
    u32 off = 0;
    while (off < total_len) {
        u32 plen = total_len - off;
        if (plen > 4096u) plen = 4096u;
        if (!read_cp_ro(base_va + off, g_page, plen)) return 0;
        for (u32 i = 0; i < plen; ++i) {
            if (g_page[i] != 0u) ++nz;
        }
        off += plen;
    }
    *out_nz = nz;
    return 1;
}

/* Phase 2 Movie Animal/Bird Eye AF pure-RAM CP 4-byte unlock sites (ILCE-1 4.00, zero BOOT_GAP) */
enum {
    CP_MB_P1_VA    = 0x007C4068u, /* f 0x6bc068: mov r4, r0 -> movs r4, #0 (prevents FC+0xfe=1) */
    CP_MB_P1_ORIG  = 0xF8884604u,
    CP_MB_P1_PATCH = 0xF8882400u,
    CP_MB_P2_VA    = 0x007C4080u, /* f 0x6bc080: cbnz r0, #0x7c40a2 -> nop (allows animal/bird in movie) */
    CP_MB_P2_ORIG  = 0x6820B978u,
    CP_MB_P2_PATCH = 0x6820BF00u,
};

#if PRECAP_AP_MODE == 1
static int cp_movie_bird_apply(void) {
    u32 c1 = 0, c2 = 0;
    if (!read_cp_u32(CP_MB_P1_VA, &c1) || !read_cp_u32(CP_MB_P2_VA, &c2)) return -1;
    if (c1 == CP_MB_P1_PATCH && c2 == CP_MB_P2_PATCH) return 1; /* already active */
    if (c1 != CP_MB_P1_ORIG  || c2 != CP_MB_P2_ORIG)  return -2;
    u32 res = 99u, rb = 0;
    if (uipc_cas_u32(CP_MB_P1_VA, CP_MB_P1_ORIG, CP_MB_P1_PATCH, &res) != 0 ||
        res != 0u || !read_cp_u32(CP_MB_P1_VA, &rb) || rb != CP_MB_P1_PATCH) {
        return -3;
    }
    res = 99u; rb = 0;
    if (uipc_cas_u32(CP_MB_P2_VA, CP_MB_P2_ORIG, CP_MB_P2_PATCH, &res) != 0 ||
        res != 0u || !read_cp_u32(CP_MB_P2_VA, &rb) || rb != CP_MB_P2_PATCH) {
        (void)uipc_cas_u32(CP_MB_P1_VA, CP_MB_P1_PATCH, CP_MB_P1_ORIG, &res);
        return -4;
    }
    return 0;
}
#endif

static void cp_movie_bird_restore(void) {
    u32 c2 = 0, c1 = 0, res = 99u;
    if (read_cp_u32(CP_MB_P2_VA, &c2) && c2 == CP_MB_P2_PATCH) {
        (void)uipc_cas_u32(CP_MB_P2_VA, CP_MB_P2_PATCH, CP_MB_P2_ORIG, &res);
    }
    res = 99u;
    if (read_cp_u32(CP_MB_P1_VA, &c1) && c1 == CP_MB_P1_PATCH) {
        (void)uipc_cas_u32(CP_MB_P1_VA, CP_MB_P1_PATCH, CP_MB_P1_ORIG, &res);
    }
}

/* Shared CP RAM reverse-order uninstall helper (used by both MODE 1 exit & MODE 3 standalone). */
static int cp_engine_uninstall(u32 *out_any_hook, u32 *out_code_nz, u32 *out_data_nz) {
    static const u32 hook_va[2]   = { HOOK_LDE_VA, HOOK_STAGE_VA };
    static const u32 hook_orig[2] = { HOOK_LDE_ORIG_U32, HOOK_STAGE_ORIG_U32 };
    static const u32 hook_new[2]  = { PRECAP_HOOK_LDE_PATCH_U32, PRECAP_HOOK_STAGE_PATCH_U32 };

    /* 0. Restore Phase 2 Movie Bird/Animal Eye AF 4-byte CP sites (P2 -> P1) if active */
    cp_movie_bird_restore();

    /* 1. Restore hooks in reverse order (LDE -> STAGE) */
    u32 any = 0;
    for (u32 i = 0; i < 2u; ++i) {
        u32 cur = 0;
        if (!read_cp_u32(hook_va[i], &cur)) return -11;
        if (cur == hook_orig[i]) continue;
        if (cur != hook_new[i]) return -12;
        u32 res = 99u, rb = 0;
        if (uipc_cas_u32(hook_va[i], hook_new[i], hook_orig[i], &res) != 0 ||
            res != 0u || !read_cp_u32(hook_va[i], &rb) || rb != hook_orig[i]) {
            return -13;
        }
        any = 1u;
    }
    if (out_any_hook) *out_any_hook = any;

    /* 2. 20 ms quiesce before marking code page XN=1 & zeroing */
    if (any) sleep_us(20000u);

    /* 3. Restore L2 PTE 0x015E0028 (and 0x015E002C if 2 pages were ever flipped) */
    u32 l2_0 = 0, l2_1 = 0;
    if (!read_cp_u32(PRECAP_L2_PTE0_VA, &l2_0)) return -14;
    if (l2_0 == PRECAP_L2_PTE0_EXEC) {
        u32 res = 99u;
        if (uipc_cas_u32(PRECAP_L2_PTE0_VA, PRECAP_L2_PTE0_EXEC, PRECAP_L2_PTE0_STOCK, &res) != 0 ||
            res != 0u || !read_cp_u32(PRECAP_L2_PTE0_VA, &l2_0) || l2_0 != PRECAP_L2_PTE0_STOCK) {
            return -15;
        }
    } else if (l2_0 != PRECAP_L2_PTE0_STOCK) {
        return -16;
    }
    if (read_cp_u32(PRECAP_L2_PTE1_VA, &l2_1) && l2_1 == PRECAP_L2_PTE1_EXEC) {
        u32 res = 99u;
        if (uipc_cas_u32(PRECAP_L2_PTE1_VA, PRECAP_L2_PTE1_EXEC, PRECAP_L2_PTE1_STOCK, &res) != 0 ||
            res != 0u) {
            return -17;
        }
    }

    /* 4. Zero code page(s) and data region and verify all-zero */
    u32 code_span = (PRECAP_CODE_PAGES > 1u) ? 8192u : 4096u;
    if (uipc_zero_range(PRECAP_CODE_VA, code_span, 0) != 0) return -18;
    if (uipc_zero_range(PRECAP_CTRL_VA, PRECAP_DATA_SIZE, 0) != 0) return -19;

    u32 c_nz = 99u, d_nz = 99u;
    if (!count_nonzero_range(PRECAP_CODE_VA, code_span, &c_nz)) return -20;
    if (!count_nonzero_range(PRECAP_CTRL_VA, PRECAP_DATA_SIZE, &d_nz)) return -21;
    if (out_code_nz) *out_code_nz = c_nz;
    if (out_data_nz) *out_data_nz = d_nz;
    if (c_nz != 0u || d_nz != 0u) return -22;
    return 0;
}
#endif /* PRECAP_AP_MODE != 2 */

/* =========================================================================
 * MODE 1: AP M4-COORDINATED RESIDENT + CP 30 FPS ENGINE (a1-cp-precap-resident.so)
 * ========================================================================= */
#if PRECAP_AP_MODE == 1

#ifndef AP_S1_DEBOUNCE_MS_CFG
#define AP_S1_DEBOUNCE_MS_CFG 50u
#endif
#ifndef AP_S1_REARM_DEBOUNCE_MS_CFG
#define AP_S1_REARM_DEBOUNCE_MS_CFG 50u
#endif

enum {
    LOG_MAGIC          = 0x31424350u, /* 'PCB1' */
    LOG_VERSION        = 1u,
    LOG_BUF_CAP        = 65536u,
    AP_POLL_MS         = 10u,
    AP_S1_DEBOUNCE_MS  = AP_S1_DEBOUNCE_MS_CFG,       /* V1.65: Snappy 50 ms S1 half-press debounce (overridable to 0 ms for A/B test) */
    AP_S1_REARM_DEBOUNCE_MS = AP_S1_REARM_DEBOUNCE_MS_CFG, /* V1.65: Fast 50 ms debounce for seamless back-to-back S2->S1 / PENDING_S1 re-arm */
    AP_EV7_RING_CAP    = 256u,        /* Aligned with live-proven M4_MAX_EV7_Q=256 */
    AP_FREE_Q_CAP      = 384u,        /* >= AP_EV7_RING_CAP + 128 margin */
    AP_C3_LONG_MS      = 700u,
    AP_C3_NOT_SET_VAL  = 0x506u,
    AP_CAPID_REFILL_STEP = 128u,
    AP_WAIT_CLOSE_MS   = 30000u,
    AP_CANCEL_TMO_MS   = 8000u,
    AP_CANCEL_QUIET_MS = 30u,         /* V1.61: Tightened 60->30 ms after ev8+ev2+CP drain for snappier re-arm */
    AP_SILENT_IDLE_RETRY_MS = 120u,   /* V1.65: Fast 120 ms full-buffer pickup when is_stock_capture_idle()==1 (stock dropped PC(8)) */
    AP_SILENT_RETRY_MS = 350u,        /* V1.64: Fallback guard interval (never races active frame-0 exposure) */
    AP_COMMIT_RETRY_MS = 120u,        /* V1.65: Fast 120 ms stock-idle auto-retry in ST_COMMITTING if S2 pressed while ev7==0 */
    AP_SILENT_RETRY_MAX = 60u,        /* V1.65: Up to 7.2 s (60 x 120 ms) continuous full-buffer auto-recovery while S1/S2 held */
    AP_POST_ROUND_COOLDOWN_MS = 100u, /* V1.64: Wait >=100 ms after ANY round end (commit OR cancel) before next PC(8) start */
    AP_CP_SILENT_CANCEL_MS = 550u,    /* V1.64: Empty-round cancel timeout (was 150 ms; must outlast 296-400 ms frame-0 exposure & gate on stock_cap_idle!) */
    AP_CP_SILENT_CLOSE_MS  = 550u,    /* V1.64: Empty-round commit close timeout (gated on stock_cap_idle!) */
    AP_RUNAWAY_IDLE_WD_MS  = 350u,    /* V1.68: Runaway PC(8) watchdog in ST_IDLE/ST_WAIT_NEUTRAL when !s1&&!s2 && !stock_idle */
    AP_RUNAWAY_DRAIN_WD_MS = 1000u,   /* V1.68: Runaway PC(8) watchdog in ST_WAIT_CLOSE/ST_CANCEL_DRAINING (past 600 ms slow frame 0) */
    AP_RUNAWAY_EV7_ARM_MS  = 200u,    /* V1.68: Snapshot ev7_seen 200 ms after stop; >=2 new frames while !s1&&!s2 triggers immediate stop */
    AP_RUNAWAY_WD_PERIOD_MS = 250u,   /* V1.68: Rate-limit idempotent watchdog send_ap_cp_capture(0) pulses */
    AP_RUNAWAY_WD_MAX      = 12u,     /* V1.68: Max consecutive watchdog stop pulses per non-idle episode */
    AP_WAKE_SETTLE_TICKS = 50u,       /* 500 ms live-view settle after Suspend-to-RAM wake before CP check/reinstall */
    MPR_ADD_CAP_ID_TBL_RVA = 0x0013068cu,

    /* Verified ILCE-1 (gen-1) 4.00 appFw.so ELF RVAs (from hardware-proven M4 v5m) */
    APPFW_ANCHOR_RVA          = 0x14fdbe4u,
    APPFW_FIND_SEQ_RVA        = 0x2bfbd38u,
    APPFW_SEQ_MGR_RVA         = 0x845d688u,
    SEQ_ID_STILL_RECORD       = 0x40eu,
    APPFW_SSR_VTABLE_RVA      = 0x502eb30u,
    SSR_OFF_VTABLE            = 0x000u,
    SSR_OFF_EV1_FN            = 0x050u,
    SSR_OFF_EV2_FN            = 0x078u,
    SSR_OFF_EV6_FN            = 0x118u,
    SSR_OFF_EV7_FN            = 0x140u,
    SSR_OFF_EV8_FN            = 0x168u,
    SSR_OFF_EV9_FN            = 0x190u,
    SSR_OFF_EV10_FN           = 0x1b8u,
    SSR_OFF_SLOT1_WRITING     = 0x3c0u,
    SSR_OFF_SLOT2_WRITING     = 0x3c4u,
    SSR_OFF_CAP_REC_DELTA     = 0x420u,
    SSR_OFF_WAIT_FIRST        = 0x424u,
    SSR_OFF_RENDEZVOUS        = 0xdd4u,
    SSR_OFF_AUTO_REVIEW       = 0xf54u,

    APPFW_EV1_THUNK_RVA       = 0x2e81978u,
    APPFW_EV2_THUNK_RVA       = 0x2e81984u,
    APPFW_EV6_THUNK_RVA       = 0x2e81960u,
    APPFW_EV7_THUNK_RVA       = 0x2e81990u,
    APPFW_EV8_THUNK_RVA       = 0x2e819c0u,
    APPFW_EV9_THUNK_RVA       = 0x2e819ccu,
    APPFW_EV10_THUNK_RVA      = 0x2e819d8u,

    APPFW_FREE_PAYLOAD_RVA    = 0x28e57b0u,
    APPFW_SET_CAP_START_RVA   = 0x2ea6600u,
    APPFW_SET_CAP_END_RVA     = 0x2ea6640u,
    APPFW_BB_OUT_RVA          = 0x2ea0f80u,
    APPFW_BB_OUT_IMPL_RVA     = 0x2f0b9e4u,
    APPFW_NEXT_SEQ_ID_RVA     = 0x2ef6d24u,
    APPFW_GET_ACQUIRE_ID_RVA  = 0x2439454u,
    APPFW_ADF_SET_PATH_RVA    = 0x2e9d7c0u,
    APPFW_GOT_DRAW_FB_RVA     = 0x50a02d0u, /* .got.plt (in_relro=False, rw-p): single caller A 0x14ffd90 */
    APPFW_UPM_MASK_RVA        = 0x88b0220u,
    APPFW_CAP_ACTIVE_FLAG_RVA = 0x8468ad0u,
    APPFW_BB_OUT_FLAG_RVA     = 0x8468dd4u,

    /* Phase 2 Native Video Human/Animal/Bird Eye AF: appFw.so FeatureManager key 7 + HAITA API + CP sync IPCs */
    APPFW_FM_KEY7_RVA         = 0x308e8c0u, /* PRM_FEATURE_MANAGER_animal_eye_af_in_movie[ILCE-1 idx=0]: 1->0 */
    APPFW_HAITA_MGR_PTR_RVA   = 0x722fe20u, /* g_haita_mgr singleton pointer */
    APPFW_HAITA_RELOAD_FM_RVA = 0x2110da0u, /* void Haita::reloadFeatureManager(void) */
    APPFW_HAITA_SYNC_EVAL_RVA = 0x2110ff0u, /* void Haita::syncAndEvaluate(void) (thread-safe) */
    APPFW_PROP_LOCK_RVA       = 0x2933e10u, /* void PropertyLock::lock(void *guard) */
    APPFW_PROP_UNLOCK_RVA     = 0x2933a1cu, /* void PropertyLock::unlock(void *guard) */
    APPFW_SET_DET_TGT_RVA     = 0x2ea17c0u, /* PID 0x4103 PID_SET_DETECTION_TARGET_MODE */
    APPFW_SET_FACE_AF_RVA     = 0x2ea18c0u, /* PID 0x40e8 set_face_af_mode_i */
    APPFW_SET_FACE_AF2_RVA    = 0x2ea4bc0u, /* PID 0x408c companion face AF IPC */
    APPFW_SET_MV_EYE_RVA      = 0x2ea1b80u, /* PID 0x4105 PID_SET_MOVIE_EYE_AF */

    PROP_SCREEN_TYPE_RVA      = 0x2435abcu,
    PROP_MOVIE_REC_STAT_RVA   = 0x2435da8u,
    PROP_MOVIE_EYE_AF_RVA     = 0x24360f0u, /* PRM_movie_eye_af (0=OFF, 1=ON) */
    PROP_STILL_SHOOT_STAT_RVA = 0x2437c48u,
    PROP_ENABLED_STILL_RVA    = 0x2437c98u,
    PROP_EE_START_EN_RVA      = 0x24384b4u,
    PROP_BULB_STATE_RVA       = 0x24386bcu,
    PROP_PLAYBACK_STAT_RVA    = 0x2438874u,
    PROP_SYSTEM_MODE_RVA      = 0x2438c0cu,
    PROP_SYSTEM_MODE_OPT_RVA  = 0x2438c5cu,
    PROP_SUSPENDING_RVA       = 0x2439b30u,
    PROP_AUTO_REV_STAT_RVA    = 0x2439c70u,
    PROP_WAIT_AUTO_REV_RVA    = 0x2439d38u,
    PROP_FOCUS_MAG_RVA        = 0x243a260u,
    PROP_PLAYBACK_TRANS_RVA   = 0x243bdb8u,
    PROP_EE_STATUS_RVA        = 0x243bf48u,
    PROP_USB_CONN_RVA         = 0x243c538u,
    PROP_USB_JACK_RVA         = 0x243c560u,
    PROP_WAIT_FIRST_STILL_RVA = 0x243c8a8u,
    PROP_WAIT_MODE_TRANS_RVA  = 0x243c9e8u,
    PROP_RESV_MODE_TRANS_RVA  = 0x243ca38u,
    PROP_MODE_TRANS_STAT_RVA  = 0x243ca60u,
    PROP_HDMI_CONNECT_RVA     = 0x243d2a8u,
    PROP_PANEL_TILT_RVA       = 0x243d410u,
    PROP_POWER_OFF_RVA        = 0x243e4f0u,
    PROP_STILL_FMT_RVA        = 0x243f738u,
    PROP_MENU_DRIVE_RVA       = 0x24414c0u,
    PROP_SILENT_MODE_RVA      = 0x2441948u,
    PROP_SHUTTER_TYPE_RVA     = 0x2441a38u,
    PROP_SHUTTER_AD_TYPE_RVA  = 0x2441a60u,
    PROP_FACE_PRIO_RVA        = 0x2443270u, /* PRM_setting_face_priority_in_af (0=ON, 1=OFF, 2=INVALID) */
    PROP_SUBJ_DET_RVA         = 0x2443298u, /* PRM_setting_subject_detection (0=HUMAN, 2=ANIMAL, 3=BIRD) */
    PROP_C1_ASSIGN_RVA        = 0x2444f58u,
    PROP_C2_ASSIGN_RVA        = 0x2444f80u,
    PROP_C3_ASSIGN_RVA        = 0x2444fa8u,
    PROP_C4_ASSIGN_RVA        = 0x2444fd0u,
    PROP_AUTO_REV_SET_RVA     = 0x24461ecu,
    PROP_AUDIO_SIG_RVA        = 0x24463a4u,
    PROP_SHUTTER_SPD_RVA      = 0x2447188u,
    PROP_CONT_OPT_RVA         = 0x24474a8u,
    PROP_MOVIE_REC_STATE_RVA  = 0x2451424u,
    PROP_POWER_SAVE_RVA       = 0x2455b60u,
    PROP_DISPLAY_OUTPUT_RVA   = 0x24568d0u,
    PROP_TOP_SCREEN_ID_RVA    = 0x245cfc0u,
    PROP_USB_ACTIVE_FN_RVA    = 0x246d270u,
    PROP_SCREEN_ENLARGE_RVA   = 0x246d744u,
    PROP_EVF_SWITCH_RVA       = 0x2470df4u,
    PROP_EXP_MODE_TRANS_RVA   = 0x2474388u,

    LIBOBJ_INFRA_SINGLETON_RVA = 0x2d0eb0u,
    LIBOBJ_DRAW_FB_RVA         = 0x170968u, /* ux::gfxeng::GraphicsEngine::drawFramebuffer() */
    LIBOBJ_WGTSYS_INST_RVA     = 0x1724a4u, /* UXEngine::wgtsys() */
    LIBOBJ_GFXENG_INST_RVA     = 0x172460u, /* UXEngine::gfxeng() */
    LIBOBJ_GET_LAYER_RVA       = 0x1776b8u, /* WidgetSystem::getLayer(const ID&) */
    LIBOBJ_ROOT_OF_RVA         = 0x168828u, /* GfxLayer::rootOf() (+0x28) */
    LIBOBJ_ROOT_VPTR_RVA       = 0x260f30u, /* Expected vptr of GfxLayer root node */
    LIBOBJ_SPRITE_C1_RVA       = 0x169c7cu, /* Sprite::Sprite() (0xf8 B in-place) */
    LIBOBJ_SPRITE_INIT_PAR_RVA = 0x16a8acu, /* Sprite::initOnParent(u16 count, void *parent) */
    LIBOBJ_SPRITE_SET_CNT_RVA  = 0x169ce0u, /* Sprite::setCurRectNum(u16 count) */
    LIBOBJ_SPRITE_SET_POS_RVA  = 0x169e40u, /* Sprite::setPos(u16 i, const V2*) */
    LIBOBJ_SPRITE_SET_SIZE_RVA = 0x16a1d4u, /* Sprite::setSize(u16 i, float w, float h) */
    LIBOBJ_SPRITE_SET_COL_RVA  = 0x16a450u, /* Sprite::setColor(u16 i, const Color4*) */
    LIBOBJ_ELEM_VISIBLE_RVA    = 0x163ab0u, /* Element::setVisible(u8 show) */
    LIBOBJ_ELEM_DETACH_RVA     = 0x1639fcu, /* Element::detach() */
    LIBOBJ_SPRITE_D1_RVA       = 0x169be8u, /* Sprite::~Sprite() (D1 non-deleting!) */
    LIBOBJ_GFX_INVALIDATE_RVA  = 0x16f8c4u, /* GraphicsEngine::invalidate() */
    LIBOBJ_GFX_CANVAS_W_RVA    = 0x16f60cu, /* GraphicsEngine::getFramebufferWidth() */
    LIBOBJ_GFX_CANVAS_H_RVA    = 0x16f610u, /* GraphicsEngine::getFramebufferHeight() */
    LIBOBJ_AAA_LAYER_ID        = 0x8001653fu,
    HUD_SPRITE_CAP             = 64u,
    HUD_SHOW_DURATION_MS       = 2000u,
    HUD_EVT_RING_CAP           = 32u,

    HUD_MODE_OFF               = 0u,
    HUD_MODE_100MS             = 1u,
    HUD_MODE_300MS             = 2u,
    HUD_MODE_500MS             = 3u,
    HUD_MODE_700MS             = 4u,
    HUD_MODE_1000MS            = 5u,

    HUD_ACT_HOOK_INSTALLED     = 1u,
    HUD_ACT_HOOK_SKIPPED       = 2u,
    HUD_ACT_SPRITE_CREATED     = 3u,
    HUD_ACT_SHOW               = 4u,
    HUD_ACT_HIDE               = 5u,
    HUD_ACT_SWAP2_CLEAR        = 6u,
    HUD_ACT_REJECT             = 7u,
    HUD_ACT_ROOT_LOST          = 8u,
    HUD_ACT_TEARDOWN_OK        = 9u,
    HUD_ACT_TEARDOWN_TMO       = 10u,
    HUD_ACT_SUSPEND_PAUSE      = 11u,
    HUD_ACT_SUSPEND_RESUME     = 12u,
    HUD_ACT_MOVIE_BIRD_OK      = 13u,
    HUD_ACT_MOVIE_BIRD_SKIP    = 14u,
    KEY_CODE_S1                = 0x1f1u,
    KEY_CODE_S2                = 0x0a7u,
    KEY_CODE_C1                = 0x0066u,
    KEY_CODE_C2                = 0x70e7u,
    KEY_CODE_C3                = 0x70ecu,
    KEY_CODE_C4                = 0x01f8u,

    EV7_TAG_OFF                = 0x0cu,  /* Verified appFw.so 0x2e813c4: ldr w0, [x21, #0xc] */
    EV9_TAG_OFF                = 0x748u, /* Verified a1-cp-precap-blueprint & intercept-audit */

    ST_UNARMED         = 0u,
    ST_WAIT_NEUTRAL    = 1u,
    ST_IDLE            = 2u,
    ST_ROLLING         = 3u,
    ST_COMMITTING      = 4u,
    ST_WAIT_CLOSE      = 5u,
    ST_CANCEL_DRAINING = 6u,
    ST_DONE            = 7u,
    ST_SUSPENDED       = 8u,

    REC_BEGIN          = 1u,
    REC_CP_INSTALLED   = 2u,
    REC_ROUND_START    = 3u,
    REC_COMMIT_SYNC    = 4u,
    REC_EV2            = 5u,
    REC_BB_OUT         = 6u,
    REC_ROUND_END      = 7u,
    REC_KEY_ACTION     = 8u,
    REC_CP_UNINSTALLED = 9u,
    REC_ERROR          = 10u,
    REC_DONE           = 11u,
    REC_HUD_EVENT      = 12u,

    TERM_POWER_OFF     = 1u,
    TERM_SUSPEND       = 2u,
    TERM_USB_REPLUG    = 3u,
    TERM_MANUAL_EXIT   = 4u,
    TERM_ERROR         = 5u,
};

typedef void (*ssr_ev_fn)(void *ssr, void *payload);
typedef void (*free_payload_fn)(void *payload);
typedef void *(*find_seq_fn)(void *seq_mgr, u32 seq_id);
typedef void (*set_capture_fn)(const u32 in_3[3], u32 *out_status);
typedef void (*bb_out_fn)(const u32 *seq_ptr, u32 *out_status);
typedef u32  (*next_seq_id_fn)(void);
typedef const void *(*prop_ptr_fn)(void);
typedef void (*adf_set_path_fn)(const u32 in_3[3], u32 *out_status);
typedef u32  (*mpr_add_cap_id_tbl_fn)(void *local_time_or_null);
typedef int  (*pthread_create_fn)(u64 *, const void *, void *(*)(void *), void *);
typedef int  (*pthread_detach_fn)(u64);
typedef void (*void_fn_0)(void);
typedef void (*prop_lock_fn)(void *);

struct hud_v2     { float x; float y; };
struct hud_color4 { u8 r; u8 g; u8 b; u8 a; };
typedef void  (*obj_draw_fb_fn)(void *gfx_engine);
typedef void *(*obj_singleton_fn)(void);
typedef void *(*obj_get_layer_fn)(void *ws, const u32 *id);
typedef void *(*obj_root_of_fn)(void *gfx_layer);
typedef void  (*obj_sprite_c1_fn)(void *sprite);
typedef void  (*obj_sprite_init_par_fn)(void *sprite, u16 count, void *parent);
typedef void  (*obj_sprite_set_cnt_fn)(void *sprite, u16 count);
typedef void  (*obj_sprite_set_pos_fn)(void *sprite, u16 idx, const struct hud_v2 *pos);
typedef void  (*obj_sprite_set_size_fn)(void *sprite, u16 idx, float w, float h);
typedef void  (*obj_sprite_set_col_fn)(void *sprite, u16 idx, const struct hud_color4 *col);
typedef void  (*obj_elem_visible_fn)(void *elem, u8 show);
typedef void  (*obj_elem_detach_fn)(void *elem);
typedef void  (*obj_sprite_d1_fn)(void *sprite);
typedef void  (*obj_gfx_invalidate_fn)(void);
typedef u16   (*obj_gfx_dim_fn)(void *gfx_engine);

struct hud_evt_item {
    u64 ts_ns;
    u32 action;
    u32 mode_idx;
    u32 rect_count;
    u32 canvas_wh;
    u32 swaps_rem;
    u32 detail;
};

struct ev7_slot {
    void *payload;
    u32   tag;
    u32   pad;
    u64   ts_ns;
};

struct ap_env {
    u64 appfw_base;
    u64 libobj_base;
    u8 *ssr;
    ssr_ev_fn orig_ev1, orig_ev2, orig_ev6, orig_ev7, orig_ev8, orig_ev9, orig_ev10;
    free_payload_fn free_payload;
    find_seq_fn     find_seq;
    set_capture_fn  set_cap_start;
    set_capture_fn  set_cap_end;
    bb_out_fn       send_bb_out;
    next_seq_id_fn  next_seq_id;
    prop_ptr_fn     get_acquire_id_ptr;
    adf_set_path_fn adf_sys_set_path;
    mpr_add_cap_id_tbl_fn mpr_add_cap_id_tbl;
    /* Optional fail-safe ILCE-1 4.00 libObj.so HUD functions (17+4 instruction fingerprints) */
    u32 hud_capable;
    obj_draw_fb_fn         obj_draw_fb;
    obj_singleton_fn       obj_wgtsys;
    obj_singleton_fn       obj_gfxeng;
    obj_get_layer_fn       obj_get_layer;
    obj_root_of_fn         obj_root_of;
    obj_sprite_c1_fn       obj_sprite_c1;
    obj_sprite_init_par_fn obj_init_parent;
    obj_sprite_set_cnt_fn  obj_set_count;
    obj_sprite_set_pos_fn  obj_set_pos;
    obj_sprite_set_size_fn obj_set_size;
    obj_sprite_set_col_fn  obj_set_color;
    obj_elem_visible_fn    obj_visible;
    obj_elem_detach_fn     obj_detach;
    obj_sprite_d1_fn       obj_sprite_d1;
    obj_gfx_invalidate_fn  obj_invalidate;
    obj_gfx_dim_fn         obj_canvas_w;
    obj_gfx_dim_fn         obj_canvas_h;
    const volatile u8 *key_cache;
    u32 key_count;
    i32 idx_s1, idx_s2, idx_c[4];
};

static struct ap_env g_env;
static volatile u32 g_spin = 0;
static int g_test_mode = 0;
static u8  g_log[LOG_BUF_CAP];
static u32 g_log_len = 0;

/* Runtime config & state (seconds-based 5-stop window: 0.1 / 0.3 / 0.5 / 0.7 / 1.0 s; NO card config) */
static u32 g_enabled = 1u;
static u32 g_target_win_ms = PRECAP_DEFAULT_WIN_MS; /* 100 / 300 / 500 / 700 / 1000 ms */
static u32 g_mute_audio = 1u;
static u32 g_survive_suspend = 1u;
static u32 g_card_mode = 0u;
static u64 g_boot_appfw = 0ull, g_boot_libobj = 0ull;
static u32 g_cp_installed = 0u;
static u32 g_cp_mb_unlocked = 0u;
static u32 g_ap_mb_unlocked = 0u;
static u32 g_hooks_active = 0u;
static u32 g_audio_muted = 0u;
static u32 g_audio_orig_sig = 0u;
static u32 g_state = ST_UNARMED;
static u32 g_final_reason = 0u;
static u32 g_usb_seen_unplugged = 0u;
static u64 g_usb_unplug_ns = 0ull;
static u32 g_wake_clean_ticks = 0u;
static u32 g_wake_retry_cnt = 0u;
static u32 g_s1_hold_active = 0u;
static u32 g_s1_rearm_fast = 0u;
static u64 g_s1_press_ns = 0ull;
static u32 g_s1_clean_ticks = 0u;
static u32 g_s1_rej_logged = 0u;
static u32 g_s1_rej_total = 0u;
static u64 g_wait_neutral_ns = 0ull;
static u64 g_last_round_end_ns = 0ull;
static u32 g_pc_sent = 0u;            /* V1.68: Exact CP slot[8].active latch mirror (set on start, cleared ONLY on end) */
static u32 g_pc_ever_sent = 0u;       /* V1.68: True once plugin has sent PC(8) start since boot/resume */
static u64 g_wd_release_ns = 0ull;    /* V1.68: Continuous !s1&&!s2&&!stock_idle start timestamp */
static u64 g_wd_last_stop_ns = 0ull;  /* V1.68: Last watchdog send_ap_cp_capture(0) timestamp */
static u32 g_wd_stop_cnt = 0u;        /* V1.68: Consecutive watchdog pulses in current episode */
static u32 g_cp_fault_latched = 0u;   /* V1.69: Latched if CP enters CP_ST_FAULT_FROZEN -> auto-disable */
static u32 g_c3_down = 0u, g_c3_long_fired = 0u;
static u64 g_c3_press_ns = 0ull;
static u32 g_round_epoch = 0u;
static u32 g_rounds_done = 0u, g_total_commits = 0u, g_total_cancels = 0u;
static u32 g_total_ev7_seen = 0u, g_capid_last_refill = 0u;

/* M4 v5m In-Camera AAA Private Sprite HUD (AppFw UI thread via appFw.so + 0x50a02d0 .got.plt).
 * Lock-free atomic handshake: hook_drawFramebuffer NEVER acquires g_spin (zero deadlock risk). */
static u8  g_hud_sprite_mem[0x100] __attribute__((aligned(16)));
static u64 g_hud_req           = 0ull; /* bit63=teardown, bit62=want_show, bits32..37=mode, bits0..31=seq */
static u32 g_hud_got_hooked    = 0u;
static u32 g_hud_hook_checked  = 0u;
static u32 g_hud_teardown_sent = 0u;
static u32 g_hud_teardown_done = 0u;
static u32 g_hud_ui_ticks      = 0u;
static u32 g_hud_constructed   = 0u;
static u32 g_hud_attached      = 0u;
static u32 g_hud_visible       = 0u;
static u32 g_hud_drawn_seq     = 0u;
static u32 g_hud_drawn_canvas  = 0u;
static u32 g_hud_swaps_rem     = 0u;
static void *g_hud_root        = 0;

static struct hud_evt_item g_hud_evts[HUD_EVT_RING_CAP];
static u32 g_hud_evt_wr        = 0u;
static u32 g_hud_evt_rd        = 0u;

/* Monitor-thread-only HUD timer & display-route stability snapshot */
static u32 g_hud_want_show     = 0u;
static u32 g_hud_mode_idx      = HUD_MODE_500MS;
static u32 g_hud_req_seq       = 0u;
static u64 g_hud_hide_at_ns    = 0ull;
static u32 g_hud_route_out     = 0u;
static u32 g_hud_route_hdmi    = 0u;
static u32 g_hud_route_evf     = 0u;
static u32 g_hud_route_tilt    = 0u;

/* Per-round AP SSR coordination state */
static u32   g_r_pc_active = 0u;
static u32   g_r_need_pc_stop = 0u;   /* V1.68: Set by hook_ev2 so monitor immediately calls send_ap_cp_capture(0) */
static u32   g_r_need_cp_cancel = 0u; /* V1.68: Set by hook_ev2 / abort so monitor immediately sends CP_CMD_CANCEL */
static u32   g_r_need_cp_commit = 0u; /* V1.69: Retry count remaining if CP_CMD_COMMIT UIPC send failed */
static u32   g_r_wd_ev7_armed = 0u;   /* V1.68: 1 once ev7_seen snapshot captured AP_RUNAWAY_EV7_ARM_MS after stop */
static u32   g_r_wd_ev7_snap = 0u;    /* V1.68: ev7_seen snapshot after stop to detect ongoing continuous shooting */
static u32   g_r_win_ms = PRECAP_DEFAULT_WIN_MS;
static u32   g_r_pending_s1 = 0u, g_r_pending_s1_low = 0u;
static u64   g_r_pending_s1_ts = 0ull;
static u64   g_r_start_ns = 0ull, g_r_last_start_ns = 0ull, g_r_stop_ns = 0ull, g_r_ev8_ns = 0ull;
static u32   g_r_start_retries = 0u;
static void *g_r_held_ev6 = 0, *g_r_held_ev1 = 0, *g_r_held_ev2 = 0, *g_r_held_ev8 = 0;
static struct ev7_slot g_ev7_ring[AP_EV7_RING_CAP];
static u32   g_ev7_head = 0u, g_ev7_count = 0u;
static u32   g_r_tag_ring[AP_EV7_RING_CAP];
static u32   g_r_tag_cnt = 0u;
static u32   g_r_ev6_fwd = 0u, g_r_ev9_synced = 0u;
static u32   g_r_sync_flushing = 0u, g_r_defer_ev9_cnt = 0u;
static void *g_r_defer_ev9[AP_EV7_RING_CAP];       /* V1.69: Expanded 16 -> 256 (matching AP_EV7_RING_CAP) */
static void *g_r_defer_ev9_drain[AP_EV7_RING_CAP]; /* V1.69: Monitor-thread drain buffer (0 stack growth) */
static u32   g_r_ev7_seen = 0u, g_r_ev7_pruned = 0u, g_r_ev7_sync_drop = 0u;
static u32   g_r_ev9_seen = 0u, g_r_ev10_seen = 0u;
static u32   g_r_ev2_seen = 0u, g_r_ev8_seen = 0u, g_r_ev8_swallowed = 0u, g_r_bb_out_sent = 0u;
static u64   g_r_ev2_orig = 0ull, g_r_ev2_adj = 0ull;
static u32   g_r_first_tag = 0u;
static void *g_free_q[AP_FREE_Q_CAP];
static u32   g_free_q_cnt = 0u;

static inline void lock_acq(void) {
    while (__atomic_test_and_set(&g_spin, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void lock_rel(void) {
    __atomic_clear(&g_spin, __ATOMIC_RELEASE);
}

struct log_hdr { u32 kind; u32 size; u64 ts_ns; };

static void log_append(u32 kind, const void *payload, u32 size) {
    u32 need = (u32)sizeof(struct log_hdr) + size;
    if (g_log_len + need > LOG_BUF_CAP) return;
    struct log_hdr h = { kind, size, clock_ns(CLOCK_MONOTONIC) };
    memcpy(g_log + g_log_len, &h, sizeof(h));
    g_log_len += (u32)sizeof(h);
    if (size && payload) {
        memcpy(g_log + g_log_len, payload, size);
        g_log_len += size;
    }
}

static void log_err(u32 code, i64 detail) {
    struct { u32 code; u32 pad; i64 detail; } e = { code, 0u, detail };
    log_append(REC_ERROR, &e, (u32)sizeof(e));
}

static void flush_log(void) {
    if (g_test_mode) return;
    write_file_all("/tmp_wbshd/a1-cp-precap-log.tmp", g_log, g_log_len);
    sc6(SYS_renameat, AT_FDCWD, (i64)"/tmp_wbshd/a1-cp-precap-log.tmp",
        AT_FDCWD, (i64)"/tmp_wbshd/a1-cp-precap-log.bin", 0, 0);
}

/* P0-1: Resident-side pure read-only 21,376 B CP status snapshot writer.
 * Because resident.so is linked with DF_1_NODELETE, glibc caches /tmp/jiritsu/libJit.so
 * for the boot session, so resident.so writes /tmp_wbshd/a1-cp-precap-status.bin directly
 * for PC-side pure read-only `fetch-status` (0x4011) without uploading any second .so.
 */
static void write_cp_status_snapshot_unlocked(void) {
    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    u64 real0 = clock_ns(CLOCK_REALTIME);
    capture_cp_status_snapshot_unlocked(t0, real0);
    write_file_all("/tmp_wbshd/a1-cp-precap-status.tmp", g_status_buf, (u32)sizeof(g_status_buf));
    sc6(SYS_renameat, AT_FDCWD, (i64)"/tmp_wbshd/a1-cp-precap-status.tmp",
        AT_FDCWD, (i64)"/tmp_wbshd/a1-cp-precap-status.bin", 0, 0);
}

static inline u32 rd_prop_u32(u64 rva) {
    prop_ptr_fn fn = (prop_ptr_fn)(g_env.appfw_base + rva);
    const void *p = fn();
    return p ? load_u32(p) : 0xffffffffu;
}
static inline u32 rd_prop_u32_idx(u64 rva, u32 idx) {
    prop_ptr_fn fn = (prop_ptr_fn)(g_env.appfw_base + rva);
    const u8 *p = (const u8 *)fn();
    return p ? load_u32(p + (u64)idx * 4u) : 0xffffffffu;
}
static inline u32 rd_prop_u8(u64 rva) {
    prop_ptr_fn fn = (prop_ptr_fn)(g_env.appfw_base + rva);
    const void *p = fn();
    return p ? (u32)load_u8(p) : 0xffffffffu;
}

static int cp_send_cmd(u32 mode, u32 k, u32 epoch, u32 flags) {
    if (!g_cp_installed) return -1;
    u8 buf[16];
    put_le32(buf + 0u, mode);
    put_le32(buf + 4u, k);
    put_le32(buf + 8u, epoch);
    put_le32(buf + 12u, flags);
    u32 res = 99u;
    int rc = uipc_send_v4(PRECAP_CMD_VA, buf, 16u, &res);
    return (rc == 0 && res == 0u) ? 0 : -2;
}

static u32 normalize_win_ms(u32 v) {
    if (v == 100u || v == 300u || v == 500u || v == 700u || v == 1000u) return v;
    return PRECAP_DEFAULT_WIN_MS;
}

static u32 next_win_ms(u32 cur) {
    if (cur == 100u)  return 300u;
    if (cur == 300u)  return 500u;
    if (cur == 500u)  return 700u;
    if (cur == 700u)  return 1000u;
    if (cur == 1000u) return 100u;
    return PRECAP_DEFAULT_WIN_MS;
}

/* ---------- M4 v5m In-Camera AAA Private Sprite HUD (AppFw UI thread via .got.plt) ---------- */

static inline u32 hud_mode_from_cfg(u32 enabled, u32 win_ms) {
    if (!enabled) return HUD_MODE_OFF;
    if (win_ms == 100u)  return HUD_MODE_100MS;
    if (win_ms == 300u)  return HUD_MODE_300MS;
    if (win_ms == 500u)  return HUD_MODE_500MS;
    if (win_ms == 700u)  return HUD_MODE_700MS;
    if (win_ms == 1000u) return HUD_MODE_1000MS;
    return HUD_MODE_500MS;
}

static inline u64 hud_pack_req(u32 seq, u32 mode_idx, u32 want_show, u32 teardown) {
    return ((u64)(teardown & 1u) << 63) |
           ((u64)(want_show & 1u) << 62) |
           ((u64)(mode_idx & 0x3fu) << 32) |
           (u64)seq;
}

/* Lock-free push from AppFw UI thread (NEVER acquires g_spin!) */
static void hud_push_evt_ui(u32 action, u32 mode_idx, u32 rect_count,
                            u32 canvas_wh, u32 swaps_rem, u32 detail) {
    u32 wr = __atomic_load_n(&g_hud_evt_wr, __ATOMIC_RELAXED);
    u32 rd = __atomic_load_n(&g_hud_evt_rd, __ATOMIC_ACQUIRE);
    if (wr - rd >= HUD_EVT_RING_CAP) return;
    struct hud_evt_item *it = &g_hud_evts[wr & (HUD_EVT_RING_CAP - 1u)];
    it->ts_ns      = clock_ns(CLOCK_MONOTONIC);
    it->action     = action;
    it->mode_idx   = mode_idx;
    it->rect_count = rect_count;
    it->canvas_wh  = canvas_wh;
    it->swaps_rem  = swaps_rem;
    it->detail     = detail;
    __atomic_store_n(&g_hud_evt_wr, wr + 1u, __ATOMIC_RELEASE);
}

/* Monitor-thread drain into REC_HUD_EVENT (caller holds g_spin) */
static void hud_drain_evts_locked(void) {
    u32 rd = __atomic_load_n(&g_hud_evt_rd, __ATOMIC_RELAXED);
    u32 wr = __atomic_load_n(&g_hud_evt_wr, __ATOMIC_ACQUIRE);
    while (rd != wr) {
        const struct hud_evt_item *it = &g_hud_evts[rd & (HUD_EVT_RING_CAP - 1u)];
        struct {
            u32 action;
            u32 mode_idx;
            u32 rect_count;
            u32 canvas_wh;
            u32 swaps_rem;
            u32 detail;
            u32 ui_ticks;
            u32 got_hooked;
        } rec = {
            it->action, it->mode_idx, it->rect_count, it->canvas_wh,
            it->swaps_rem, it->detail,
            __atomic_load_n(&g_hud_ui_ticks, __ATOMIC_RELAXED),
            __atomic_load_n(&g_hud_got_hooked, __ATOMIC_RELAXED),
        };
        log_append(REC_HUD_EVENT, &rec, (u32)sizeof(rec));
        ++rd;
    }
    __atomic_store_n(&g_hud_evt_rd, rd, __ATOMIC_RELEASE);
}

static void hud_emit_mon_evt_locked(u32 action, u32 mode_idx, u32 detail) {
    struct {
        u32 action;
        u32 mode_idx;
        u32 rect_count;
        u32 canvas_wh;
        u32 swaps_rem;
        u32 detail;
        u32 ui_ticks;
        u32 got_hooked;
    } rec = {
        action, mode_idx, 0u, 0u, 0u, detail,
        __atomic_load_n(&g_hud_ui_ticks, __ATOMIC_RELAXED),
        __atomic_load_n(&g_hud_got_hooked, __ATOMIC_RELAXED),
    };
    log_append(REC_HUD_EVENT, &rec, (u32)sizeof(rec));
}

struct hud_rect_spec {
    u16 x, y, w, h;
    struct hud_color4 col;
};

static void hud_add_rect(struct hud_rect_spec *arr, u32 *cnt,
                         u32 x, u32 y, u32 w, u32 h, struct hud_color4 col) {
    if (*cnt >= HUD_SPRITE_CAP) return;
    /* Hard clamp inside verified safe bottom zone: Landscape [190,450)x[374,428) OR Portrait [110,370)x[510,564) */
    int in_land = (x >= 190u && y >= 374u && x + w <= 450u && y + h <= 428u);
    int in_port = (x >= 110u && y >= 510u && x + w <= 370u && y + h <= 564u);
    if (w == 0u || h == 0u || (!in_land && !in_port)) return;
    struct hud_rect_spec *r = &arr[(*cnt)++];
    r->x = (u16)x; r->y = (u16)y; r->w = (u16)w; r->h = (u16)h;
    r->col = col;
}

/* Crisp 16x22 pixel-art stroke glyphs (stroke=4px, 1..5 rects per glyph, total <= 47 <= 64 rects) */
static void hud_draw_glyph(struct hud_rect_spec *arr, u32 *cnt, char ch,
                           u32 x, u32 y, struct hud_color4 c) {
    const u32 w = 16u, h = 22u, t = 4u, ym = y + 9u, yb = y + h - t;
    switch (ch) {
    case 'P':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, ym - y - t, c);
        break;
    case 'R':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, ym - y - t, c);
        hud_add_rect(arr, cnt, x + w - t, ym + t, t, h - (ym + t - y), c);
        break;
    case 'E':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t - 2u, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - t, t, c);
        break;
    case 'C':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - t, t, c);
        break;
    case 'A':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + w - t, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - 2u * t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - 2u * t, t, c);
        break;
    case '0':
    case 'O':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + w - t, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - 2u * t, t, c);
        hud_add_rect(arr, cnt, x + t, yb, w - 2u * t, t, c);
        break;
    case '1':
        hud_add_rect(arr, cnt, x + 6u, y, t, h, c);
        hud_add_rect(arr, cnt, x + 2u, y + 2u, 4u, t, c);
        hud_add_rect(arr, cnt, x + 2u, yb, 12u, t, c);
        break;
    case '3':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x + 2u, ym, w - 2u, t, c);
        hud_add_rect(arr, cnt, x, yb, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, h - 2u * t, c);
        break;
    case '5':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x, y + t, t, ym - y - t, c);
        hud_add_rect(arr, cnt, x, ym, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, ym + t, t, yb - ym - t, c);
        hud_add_rect(arr, cnt, x, yb, w, t, c);
        break;
    case '7':
        hud_add_rect(arr, cnt, x, y, w, t, c);
        hud_add_rect(arr, cnt, x + w - t, y + t, t, h - t, c);
        break;
    case 's': {
        /* Distinct short lowercase 's' (12x14 px, bottom-aligned, 3px strokes) so it NEVER looks like '5'! */
        const u32 sy = y + 8u, st = 3u;
        hud_add_rect(arr, cnt, x + 2u, sy,      10u, st, c);
        hud_add_rect(arr, cnt, x,      sy + 2u, st,  4u, c);
        hud_add_rect(arr, cnt, x + 2u, sy + 5u,  8u, st, c);
        hud_add_rect(arr, cnt, x + 9u, sy + 7u, st,  5u, c);
        hud_add_rect(arr, cnt, x,      sy + 11u, 10u, st, c);
        break;
    }
    case 'F':
        hud_add_rect(arr, cnt, x, y, t, h, c);
        hud_add_rect(arr, cnt, x + t, y, w - t, t, c);
        hud_add_rect(arr, cnt, x + t, ym, w - t - 2u, t, c);
        break;
    case '.':
        hud_add_rect(arr, cnt, x, yb, t, t, c);
        break;
    default:
        break;
    }
}

static u32 hud_render_banner_ui(void *sprite, u32 mode_idx, u32 ox, u32 oy) {
    struct hud_rect_spec rects[HUD_SPRITE_CAP];
    u32 cnt = 0u;
    int is_on = (mode_idx != HUD_MODE_OFF);
    struct hud_color4 col_border = is_on ? (struct hud_color4){255u, 153u, 0u, 255u}
                                         : (struct hud_color4){128u, 128u, 128u, 255u};
    struct hud_color4 col_bg     = {20u, 20u, 20u, 255u};
    struct hud_color4 col_white  = {245u, 245u, 245u, 255u};
    struct hud_color4 col_val    = is_on ? (struct hud_color4){255u, 160u, 0u, 255u}
                                         : (struct hud_color4){165u, 165u, 165u, 255u};
    struct hud_color4 col_dim    = {68u, 68u, 68u, 255u};

    /* Card background + Sony-orange left accent pill (260x54 px anchored at (ox, oy)) */
    hud_add_rect(rects, &cnt, ox +   0u, oy +  0u, 260u, 54u, col_border);
    hud_add_rect(rects, &cnt, ox +   2u, oy +  2u, 256u, 50u, col_bg);
    hud_add_rect(rects, &cnt, ox +   8u, oy +  8u,   6u, 38u, col_border);

    /* "PRECAP" label (ox+24..ox+140, oy+9..oy+31) */
    static const char lbl[6] = {'P', 'R', 'E', 'C', 'A', 'P'};
    for (u32 i = 0u; i < 6u; ++i) {
        hud_draw_glyph(rects, &cnt, lbl[i], ox + 24u + i * 20u, oy + 9u, col_white);
    }

    /* Value text: "0.1s" / "0.3s" / "0.5s" / "0.7s" / "1.0s" / "OFF" */
    struct hud_color4 col_unit = {220u, 225u, 230u, 255u};
    if (mode_idx == HUD_MODE_OFF) {
        hud_draw_glyph(rects, &cnt, 'O', ox + 158u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 'F', ox + 178u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 'F', ox + 198u, oy + 9u, col_val);
    } else {
        char d0 = '0', d1 = '5';
        if (mode_idx == HUD_MODE_100MS)       { d0 = '0'; d1 = '1'; }
        else if (mode_idx == HUD_MODE_300MS)  { d0 = '0'; d1 = '3'; }
        else if (mode_idx == HUD_MODE_500MS)  { d0 = '0'; d1 = '5'; }
        else if (mode_idx == HUD_MODE_700MS)  { d0 = '0'; d1 = '7'; }
        else if (mode_idx == HUD_MODE_1000MS) { d0 = '1'; d1 = '0'; }
        hud_draw_glyph(rects, &cnt, d0,  ox + 154u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, '.', ox + 174u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, d1,  ox + 182u, oy + 9u, col_val);
        hud_draw_glyph(rects, &cnt, 's', ox + 203u, oy + 9u, col_unit);
    }

    /* 5 duration pips below text (1..5 lit orange for 0.1s..1.0s, 0 lit for OFF; max total rects = 47 <= 64) */
    u32 lit = (mode_idx <= HUD_MODE_1000MS) ? mode_idx : 0u;
    for (u32 p = 0u; p < 5u; ++p) {
        hud_add_rect(rects, &cnt, ox + 24u + p * 39u, oy + 41u, 30u, 4u, (p < lit) ? col_border : col_dim);
    }

    g_env.obj_set_count(sprite, (u16)cnt);
    for (u32 i = 0u; i < cnt; ++i) {
        struct hud_v2 pos = {(float)rects[i].x, (float)rects[i].y};
        g_env.obj_set_pos(sprite, (u16)i, &pos);
        g_env.obj_set_size(sprite, (u16)i, (float)rects[i].w, (float)rects[i].h);
        g_env.obj_set_color(sprite, (u16)i, &rects[i].col);
    }
    return cnt;
}

/* Runs strictly on AppFw UI thread at A 0x14ffd90, BEFORE O 0x170968 (drawFramebuffer) begins! */
static void hook_drawFramebuffer(void *gfx_engine) {
    obj_draw_fb_fn orig_draw = g_env.obj_draw_fb;
    __atomic_fetch_add(&g_hud_ui_ticks, 1u, __ATOMIC_RELAXED);

    u64 req = __atomic_load_n(&g_hud_req, __ATOMIC_ACQUIRE);
    u32 teardown  = (u32)((req >> 63) & 1ull);
    u32 want_show = (u32)((req >> 62) & 1ull);
    u32 mode_idx  = (u32)((req >> 32) & 0x3full);
    u32 req_seq   = (u32)(req & 0xffffffffull);

    /* Fast pass-through when hidden & idle (99.9% of all UI cycles) */
    if (!teardown && !want_show && !g_hud_visible && g_hud_swaps_rem == 0u) {
        if (orig_draw) orig_draw(gfx_engine);
        return;
    }

    /* Validate live AAA layer & root vptr before any Sprite operation */
    void *aaa_root = 0;
    u32 canvas_wh = 0u;
    if (g_env.hud_capable && gfx_engine) {
        void *ws = g_env.obj_wgtsys();
        if (ws) {
            u32 aaa_id = LIBOBJ_AAA_LAYER_ID;
            void *layer = g_env.obj_get_layer(ws, &aaa_id);
            if (layer) {
                void *gfx_layer = (void *)load_u64((const u8 *)layer + 0x68u);
                if (gfx_layer) {
                    void *r = g_env.obj_root_of(gfx_layer);
                    if (r && load_u64(r) == g_env.libobj_base + LIBOBJ_ROOT_VPTR_RVA) {
                        aaa_root = r;
                    }
                }
            }
        }
        u16 cw = g_env.obj_canvas_w(gfx_engine);
        u16 ch = g_env.obj_canvas_h(gfx_engine);
        canvas_wh = ((u32)cw << 16) | (u32)ch;
    }

    /* Guard against stock AAA layer rebuild: never dereference a stale parent root! */
    if (g_hud_attached && (!aaa_root || aaa_root != g_hud_root)) {
        g_hud_attached  = 0u;
        g_hud_visible   = 0u;
        g_hud_swaps_rem = 0u;
        g_hud_root      = 0;
        hud_push_evt_ui(HUD_ACT_ROOT_LOST, mode_idx, 0u, canvas_wh, 0u, 1u);
    }

    /* Teardown sequence: hide (2 swaps) -> detach + invalidate (2 swaps) -> spriteD1 -> restore GOT */
    if (teardown) {
        if (g_hud_visible && g_hud_attached) {
            g_env.obj_visible(g_hud_sprite_mem, 0u);
            g_hud_visible = 0u;
            g_env.obj_invalidate();
            g_hud_swaps_rem = 1u;
            hud_push_evt_ui(HUD_ACT_HIDE, mode_idx, 0u, canvas_wh, g_hud_swaps_rem, 1u);
            if (orig_draw) orig_draw(gfx_engine);
            return;
        }
        if (g_hud_swaps_rem > 0u) {
            g_env.obj_invalidate();
            --g_hud_swaps_rem;
            if (g_hud_swaps_rem == 0u) {
                hud_push_evt_ui(HUD_ACT_SWAP2_CLEAR, mode_idx, 0u, canvas_wh, 0u, 1u);
            }
            if (orig_draw) orig_draw(gfx_engine);
            return;
        }
        if (g_hud_attached) {
            g_env.obj_detach(g_hud_sprite_mem);
            g_hud_attached = 0u;
            g_hud_root = 0;
            g_env.obj_invalidate();
            g_hud_swaps_rem = 1u;
            if (orig_draw) orig_draw(gfx_engine);
            return;
        }
        if (g_hud_constructed) {
            g_env.obj_sprite_d1(g_hud_sprite_mem);
            g_hud_constructed = 0u;
        }
        __atomic_store_n((u64 *)(g_env.appfw_base + APPFW_GOT_DRAW_FB_RVA),
                         (u64)(void *)orig_draw, __ATOMIC_RELEASE);
        __atomic_store_n(&g_hud_got_hooked, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&g_hud_teardown_done, 1u, __ATOMIC_RELEASE);
        hud_push_evt_ui(HUD_ACT_TEARDOWN_OK, mode_idx, 0u, canvas_wh, 0u, 0u);
        if (orig_draw) orig_draw(gfx_engine);
        return;
    }

    /* Show / Update path: supports Landscape 640x480 & Portrait 480x640 */
    if (want_show) {
        int is_land = (canvas_wh == ((640u << 16) | 480u));
        int is_port = (canvas_wh == ((480u << 16) | 640u));
        if (!aaa_root || (!is_land && !is_port)) {
            if (g_hud_visible && g_hud_attached) {
                g_env.obj_visible(g_hud_sprite_mem, 0u);
                g_hud_visible = 0u;
                g_env.obj_invalidate();
                g_hud_swaps_rem = 1u;
            }
            hud_push_evt_ui(HUD_ACT_REJECT, mode_idx, 0u, canvas_wh, 0u, aaa_root ? 2u : 1u);
            if (orig_draw) orig_draw(gfx_engine);
            return;
        }
        if (!g_hud_constructed) {
            memset(g_hud_sprite_mem, 0, sizeof(g_hud_sprite_mem));
            g_env.obj_sprite_c1(g_hud_sprite_mem);
            g_env.obj_visible(g_hud_sprite_mem, 0u);
            g_env.obj_init_parent(g_hud_sprite_mem, (u16)HUD_SPRITE_CAP, aaa_root);
            g_env.obj_visible(g_hud_sprite_mem, 0u);
            g_hud_constructed = 1u;
            g_hud_attached    = 1u;
            g_hud_root        = aaa_root;
            hud_push_evt_ui(HUD_ACT_SPRITE_CREATED, mode_idx, HUD_SPRITE_CAP, canvas_wh, 0u, 0u);
        } else if (!g_hud_attached) {
            if (orig_draw) orig_draw(gfx_engine);
            return;
        }
        if (req_seq != g_hud_drawn_seq || !g_hud_visible || canvas_wh != g_hud_drawn_canvas) {
            u32 ox = is_port ? 110u : 190u;
            u32 oy = is_port ? 510u : 374u;
            u32 rc = hud_render_banner_ui(g_hud_sprite_mem, mode_idx, ox, oy);
            g_env.obj_visible(g_hud_sprite_mem, 1u);
            g_env.obj_invalidate(); /* Swap 1: paints Surface A */
            g_hud_visible      = 1u;
            g_hud_drawn_seq    = req_seq;
            g_hud_drawn_canvas = canvas_wh;
            g_hud_swaps_rem    = 1u; /* Swap 2: paints Surface B */
            hud_push_evt_ui(HUD_ACT_SHOW, mode_idx, rc, canvas_wh, g_hud_swaps_rem, req_seq);
        } else if (g_hud_swaps_rem > 0u) {
            g_env.obj_invalidate();
            --g_hud_swaps_rem;
        }
        if (orig_draw) orig_draw(gfx_engine);
        return;
    }

    /* Hide path: Swap 1 hides + invalidates Surface A; Swap 2 invalidates Surface B (zero ghosting) */
    if (g_hud_visible && g_hud_attached) {
        g_env.obj_visible(g_hud_sprite_mem, 0u);
        g_hud_visible = 0u;
        g_env.obj_invalidate();
        g_hud_swaps_rem = 1u;
        hud_push_evt_ui(HUD_ACT_HIDE, mode_idx, 0u, canvas_wh, g_hud_swaps_rem, 0u);
    } else if (g_hud_swaps_rem > 0u) {
        g_env.obj_invalidate();
        --g_hud_swaps_rem;
        if (g_hud_swaps_rem == 0u) {
            hud_push_evt_ui(HUD_ACT_SWAP2_CLEAR, mode_idx, 0u, canvas_wh, 0u, 0u);
        }
    }
    if (orig_draw) orig_draw(gfx_engine);
}

static void try_install_hud_hook_locked(void) {
    if (g_hud_hook_checked || !g_env.hud_capable) return;
    if (__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) return;
    g_hud_hook_checked = 1u;
    u64 *got_slot = (u64 *)(g_env.appfw_base + APPFW_GOT_DRAW_FB_RVA);
    u64 cur_val = __atomic_load_n(got_slot, __ATOMIC_ACQUIRE);
    u64 exp_val = (u64)(void *)g_env.obj_draw_fb;
    if (cur_val != exp_val) {
        hud_emit_mon_evt_locked(HUD_ACT_HOOK_SKIPPED, 0u, (u32)(cur_val & 0xffffffffu));
        return;
    }
    __atomic_store_n(got_slot, (u64)(void *)hook_drawFramebuffer, __ATOMIC_RELEASE);
    __atomic_store_n(&g_hud_got_hooked, 1u, __ATOMIC_RELEASE);
    hud_emit_mon_evt_locked(HUD_ACT_HOOK_INSTALLED, hud_mode_from_cfg(g_enabled, g_target_win_ms), 0u);
    flush_log();
}

static void hud_request_show_locked(u32 enabled, u32 win_ms, u64 t_now) {
    if (!__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) return;
    if (g_hud_teardown_sent) return;
    g_hud_route_out  = rd_prop_u32(PROP_DISPLAY_OUTPUT_RVA);
    g_hud_route_hdmi = rd_prop_u32(PROP_HDMI_CONNECT_RVA);
    g_hud_route_evf  = rd_prop_u32(PROP_EVF_SWITCH_RVA);
    g_hud_route_tilt = rd_prop_u32(PROP_PANEL_TILT_RVA);
    g_hud_mode_idx   = hud_mode_from_cfg(enabled, win_ms);
    g_hud_want_show  = 1u;
    ++g_hud_req_seq;
    g_hud_hide_at_ns = t_now + (u64)HUD_SHOW_DURATION_MS * 1000000ull;
    __atomic_store_n(&g_hud_req, hud_pack_req(g_hud_req_seq, g_hud_mode_idx, 1u, 0u), __ATOMIC_RELEASE);
}

static void hud_request_hide_locked(void) {
    if (!g_hud_want_show) return;
    g_hud_want_show = 0u;
    if (!g_hud_teardown_sent) {
        __atomic_store_n(&g_hud_req, hud_pack_req(g_hud_req_seq, g_hud_mode_idx, 0u, 0u), __ATOMIC_RELEASE);
    }
}

static void teardown_hud_before_exit_unlocked(void) {
    if (!__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) return;
    g_hud_want_show = 0u;
    g_hud_teardown_sent = 1u;
    __atomic_store_n(&g_hud_req, hud_pack_req(g_hud_req_seq, g_hud_mode_idx, 0u, 1u), __ATOMIC_RELEASE);
    if (!g_test_mode) {
        for (int i = 0; i < 40; ++i) {
            if (__atomic_load_n(&g_hud_teardown_done, __ATOMIC_ACQUIRE)) break;
            sleep_us(10000u);
        }
    }
    if (!__atomic_load_n(&g_hud_teardown_done, __ATOMIC_ACQUIRE)) {
        if (!g_hud_constructed && !g_hud_attached) {
            __atomic_store_n((u64 *)(g_env.appfw_base + APPFW_GOT_DRAW_FB_RVA),
                             (u64)(void *)g_env.obj_draw_fb, __ATOMIC_RELEASE);
            __atomic_store_n(&g_hud_got_hooked, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&g_hud_teardown_done, 1u, __ATOMIC_RELEASE);
            lock_acq();
            hud_emit_mon_evt_locked(HUD_ACT_TEARDOWN_OK, g_hud_mode_idx, 2u);
            lock_rel();
        } else {
            lock_acq();
            hud_emit_mon_evt_locked(HUD_ACT_TEARDOWN_TMO, g_hud_mode_idx, g_hud_attached);
            lock_rel();
        }
    }
    lock_acq();
    hud_drain_evts_locked();
    lock_rel();
}

static int resolve_optional_hud(void) {
    g_env.hud_capable = 0u;
    if (!g_env.appfw_base || !g_env.libobj_base) return 0;
    u64 ob = g_env.libobj_base;
    if (load_u32((const void *)(ob + LIBOBJ_DRAW_FB_RVA))         != 0xa9bc7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_WGTSYS_INST_RVA))     != 0x17fb951bu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_GFXENG_INST_RVA))     != 0x17fb9710u) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_GET_LAYER_RVA))       != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_ROOT_OF_RVA))         != 0x9100a000u) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_C1_RVA))       != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_INIT_PAR_RVA)) != 0xa9bd7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_SET_CNT_RVA))  != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_SET_POS_RVA))  != 0xa9bd7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_SET_SIZE_RVA)) != 0xa9bd7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_SET_COL_RVA))  != 0xa9bd7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_ELEM_VISIBLE_RVA))    != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_ELEM_DETACH_RVA))     != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_SPRITE_D1_RVA))       != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_GFX_INVALIDATE_RVA))  != 0xa9be7bfdu) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_GFX_CANVAS_W_RVA))    != 0x17ffbe91u) return 0;
    if (load_u32((const void *)(ob + LIBOBJ_GFX_CANVAS_H_RVA))    != 0x17ffbe9au) return 0;
    u64 ab = g_env.appfw_base;
    if (load_u32((const void *)(ab + PROP_DISPLAY_OUTPUT_RVA))    != 0x90026ee0u) return 0;
    if (load_u32((const void *)(ab + PROP_HDMI_CONNECT_RVA))      != 0xb0026fa0u) return 0;
    if (load_u32((const void *)(ab + PROP_EVF_SWITCH_RVA))        != 0xd0026e00u) return 0;
    if (load_u32((const void *)(ab + PROP_PANEL_TILT_RVA))        != 0xb0026fa0u) return 0;

    g_env.obj_draw_fb     = (obj_draw_fb_fn)(ob + LIBOBJ_DRAW_FB_RVA);
    g_env.obj_wgtsys      = (obj_singleton_fn)(ob + LIBOBJ_WGTSYS_INST_RVA);
    g_env.obj_gfxeng      = (obj_singleton_fn)(ob + LIBOBJ_GFXENG_INST_RVA);
    g_env.obj_get_layer   = (obj_get_layer_fn)(ob + LIBOBJ_GET_LAYER_RVA);
    g_env.obj_root_of     = (obj_root_of_fn)(ob + LIBOBJ_ROOT_OF_RVA);
    g_env.obj_sprite_c1   = (obj_sprite_c1_fn)(ob + LIBOBJ_SPRITE_C1_RVA);
    g_env.obj_init_parent = (obj_sprite_init_par_fn)(ob + LIBOBJ_SPRITE_INIT_PAR_RVA);
    g_env.obj_set_count   = (obj_sprite_set_cnt_fn)(ob + LIBOBJ_SPRITE_SET_CNT_RVA);
    g_env.obj_set_pos     = (obj_sprite_set_pos_fn)(ob + LIBOBJ_SPRITE_SET_POS_RVA);
    g_env.obj_set_size    = (obj_sprite_set_size_fn)(ob + LIBOBJ_SPRITE_SET_SIZE_RVA);
    g_env.obj_set_color   = (obj_sprite_set_col_fn)(ob + LIBOBJ_SPRITE_SET_COL_RVA);
    g_env.obj_visible     = (obj_elem_visible_fn)(ob + LIBOBJ_ELEM_VISIBLE_RVA);
    g_env.obj_detach      = (obj_elem_detach_fn)(ob + LIBOBJ_ELEM_DETACH_RVA);
    g_env.obj_sprite_d1   = (obj_sprite_d1_fn)(ob + LIBOBJ_SPRITE_D1_RVA);
    g_env.obj_invalidate  = (obj_gfx_invalidate_fn)(ob + LIBOBJ_GFX_INVALIDATE_RVA);
    g_env.obj_canvas_w    = (obj_gfx_dim_fn)(ob + LIBOBJ_GFX_CANVAS_W_RVA);
    g_env.obj_canvas_h    = (obj_gfx_dim_fn)(ob + LIBOBJ_GFX_CANVAS_H_RVA);
    g_env.hud_capable     = 1u;
    return 1;
}

static void maybe_refill_capid_unlocked(int force) {
    mpr_add_cap_id_tbl_fn fn = g_env.mpr_add_cap_id_tbl;
    if (!fn) return;
    lock_acq();
    u32 cur = g_total_ev7_seen + g_r_ev7_seen;
    u32 delta = cur - g_capid_last_refill;
    int do_refill = (delta > 0u && (force || delta >= AP_CAPID_REFILL_STEP)) ? 1 : 0;
    if (do_refill) g_capid_last_refill = cur;
    lock_rel();
    if (do_refill) (void)fn((void *)0);
}

static int cp_engine_install(u32 init_win_ms) {
    u32 l2_ro = 0, s2 = 0, s3 = 0;
    if (verify_cp_identity_and_stage1(&l2_ro, &s2, &s3) != 0) return -1;

    u32 ping_res = 99u;
    if (uipc_send_v4(0x00F41F40u, 0, 0u, &ping_res) != 0 || ping_res != 7u) return -2;

    u32 l2_0 = 0, h1 = 0, h2 = 0;
    if (!read_cp_u32(PRECAP_L2_PTE0_VA, &l2_0) ||
        !read_cp_u32(HOOK_STAGE_VA, &h1) ||
        !read_cp_u32(HOOK_LDE_VA, &h2)) return -3;
    if (l2_0 != PRECAP_L2_PTE0_STOCK || h1 != HOOK_STAGE_ORIG_U32 || h2 != HOOK_LDE_ORIG_U32)
        return -4;

    u32 code_span = (PRECAP_CODE_PAGES > 1u) ? 8192u : 4096u;
    u32 c_nz = 99u, d_nz = 99u;
    if (!count_nonzero_range(PRECAP_CODE_VA, code_span, &c_nz) || c_nz != 0u) return -5;
    if (!count_nonzero_range(PRECAP_CTRL_VA, PRECAP_DATA_SIZE, &d_nz) || d_nz != 0u) return -6;

    /* 1. Initialize 256 B PrecapCtrl header in BYPASS mode */
    u8 hdr[256];
    memset(hdr, 0, sizeof(hdr));
    put_le32(hdr + 0x00u, PRECAP_MAGIC);
    put_le32(hdr + 0x04u, PRECAP_VERSION);
    put_le32(hdr + 0x08u, PRECAP_CODE_BIN_LEN);
    put_le32(hdr + 0x0Cu, PRECAP_CODE_PAGES);
    put_le32(hdr + 0x10u, CP_CMD_BYPASS);
    put_le32(hdr + 0x14u, PRECAP_MAX_K);
    put_le32(hdr + 0x18u, 0u);
    put_le32(hdr + 0x1Cu, PRECAP_CMD_FLAGS_PACK(
        CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW, init_win_ms));
    if (uipc_write_buf(PRECAP_CTRL_VA, hdr, 256u) != 0) return -7;

    /* 2. Write cp_precap.bin to 0x0010A000 and verify FNV-1a */
    if (uipc_write_buf(PRECAP_CODE_VA, g_cp_precap_bin, PRECAP_CODE_BIN_LEN) != 0) return -8;
    if (!read_cp_ro(PRECAP_CODE_VA, g_page, 4096u) ||
        fnv1a_64(g_page, 4096u) != PRECAP_CODE_PAGE0_FNV64) return -9;

    /* 3. Flip L2 PTE 0x015E0028 (and 0x015E002C if > 4 KiB) to RX (XN=0) */
    u32 pte_res = 99u;
    if (uipc_cas_u32(PRECAP_L2_PTE0_VA, PRECAP_L2_PTE0_STOCK, PRECAP_L2_PTE0_EXEC, &pte_res) != 0 ||
        pte_res != 0u || !read_cp_u32(PRECAP_L2_PTE0_VA, &l2_0) || l2_0 != PRECAP_L2_PTE0_EXEC) {
        return -10;
    }
    if (PRECAP_CODE_PAGES > 1u) {
        if (uipc_cas_u32(PRECAP_L2_PTE1_VA, PRECAP_L2_PTE1_STOCK, PRECAP_L2_PTE1_EXEC, &pte_res) != 0 ||
            pte_res != 0u) {
            (void)uipc_cas_u32(PRECAP_L2_PTE0_VA, PRECAP_L2_PTE0_EXEC, PRECAP_L2_PTE0_STOCK, &pte_res);
            return -11;
        }
    }

    /* 4. Attach 2 bl hooks atomically via UIPC v3 CAS (rollback on failure) */
    static const u32 hook_va[2]   = { HOOK_STAGE_VA, HOOK_LDE_VA };
    static const u32 hook_orig[2] = { HOOK_STAGE_ORIG_U32, HOOK_LDE_ORIG_U32 };
    static const u32 hook_new[2]  = { PRECAP_HOOK_STAGE_PATCH_U32, PRECAP_HOOK_LDE_PATCH_U32 };
    for (u32 i = 0; i < 2u; ++i) {
        u32 res = 99u, rb = 0;
        if (uipc_cas_u32(hook_va[i], hook_orig[i], hook_new[i], &res) != 0 ||
            res != 0u || !read_cp_u32(hook_va[i], &rb) || rb != hook_new[i]) {
            if (i == 1u) {
                (void)uipc_cas_u32(hook_va[0], hook_new[0], hook_orig[0], &res);
            }
            (void)uipc_cas_u32(PRECAP_L2_PTE0_VA, PRECAP_L2_PTE0_EXEC, PRECAP_L2_PTE0_STOCK, &res);
            return -12;
        }
    }
    g_cp_installed = 1u;
    int mb_cp_rc = cp_movie_bird_apply();
    if (mb_cp_rc >= 0) g_cp_mb_unlocked = 1u;
    struct { u32 code_len; u32 l2_0; u32 h1; u32 h2; } rec = {
        PRECAP_CODE_BIN_LEN, l2_0, hook_new[0], hook_new[1]
    };
    log_append(REC_CP_INSTALLED, &rec, (u32)sizeof(rec));
    return 0;
}

/* Phase 2 AP-side native Video Animal/Bird Eye AF menu unlock (ILCE-1 4.00):
 * Patches appFw.so FeatureManager key 7 (RVA 0x308e8c0: 1 NOT_SUPPORT -> 0 SUPPORT) in private
 * CoW RAM (never RWX: mprotect RW -> write -> restore RX), then invokes Sony's own thread-safe
 * Haita::reloadFeatureManager() + Haita::syncAndEvaluate() to lift HAITA rule 0x67c immediately. */
static int ap_movie_bird_set_key7(u32 new_val) {
    u64 ab = g_env.appfw_base;
    if (!ab) return -1;
    if (load_u32((const void *)(ab + APPFW_HAITA_RELOAD_FM_RVA)) != 0xf00288e0u ||
        load_u32((const void *)(ab + APPFW_HAITA_SYNC_EVAL_RVA)) != 0xa9bd7bfdu ||
        load_u32((const void *)(ab + APPFW_PROP_LOCK_RVA))       != 0xa9b97bfdu ||
        load_u32((const void *)(ab + APPFW_PROP_UNLOCK_RVA))     != 0xa9b97bfdu) {
        return -2;
    }
    if (load_u64((const void *)(ab + APPFW_HAITA_MGR_PTR_RVA)) == 0ull) return -3;

    volatile u32 *k7 = (volatile u32 *)(ab + APPFW_FM_KEY7_RVA);
    u32 cur = *k7;
    if (cur == new_val) return 1;
    if (cur != 0u && cur != 1u) return -4;

    u64 page = (ab + APPFW_FM_KEY7_RVA) & ~4095ull;
    if (sc6(SYS_mprotect, (i64)page, 4096, PROT_READ | PROT_WRITE, 0, 0, 0) < 0) return -5;
    *k7 = new_val;
    __asm__ volatile("dsb ish" ::: "memory");
    (void)sc6(SYS_mprotect, (i64)page, 4096, PROT_READ | PROT_EXEC, 0, 0, 0);

    prop_lock_fn p_lock   = (prop_lock_fn)(ab + APPFW_PROP_LOCK_RVA);
    prop_lock_fn p_unlock = (prop_lock_fn)(ab + APPFW_PROP_UNLOCK_RVA);
    void_fn_0    h_reload = (void_fn_0)(ab + APPFW_HAITA_RELOAD_FM_RVA);
    void_fn_0    h_sync   = (void_fn_0)(ab + APPFW_HAITA_SYNC_EVAL_RVA);

    u64 guard[2] = { 0ull, 0ull };
    p_lock(guard);
    h_reload();
    p_unlock(guard);
    h_sync();
    return 0;
}

/* V1.60: Push un-inhibited AP eye/subject properties to CP immediately after cold-boot key 7 unlock
 * (and Movie-mode suspend wake). During cold boot BEFORE A1PLUGIN.SO loads, appFw.so ran with stock
 * key 7=1 (NOT_SUPPORT) so HAITA 0x67c inhibited PRM_setting_face_priority_in_af to 2 (INVALID) and
 * sent PID 0x40e8=OFF / 0x408c=OFF to CP. Haita::syncAndEvaluate() restores AP RAM properties back
 * to 0 (ON) but does not re-dispatch CP IPCs; re-sending Sony's 4 stock synchronous IPCs eliminates
 * the need to manually toggle Subject Detection once after a battery-swap cold boot! */
static u32 ap_movie_bird_sync_cp_unlocked(void) {
    u64 ab = g_env.appfw_base;
    if (!ab || !g_env.next_seq_id) return 0u;
    if (load_u32((const void *)(ab + APPFW_PROP_LOCK_RVA))   != 0xa9b97bfdu ||
        load_u32((const void *)(ab + APPFW_PROP_UNLOCK_RVA)) != 0xa9b97bfdu ||
        load_u32((const void *)(ab + APPFW_SET_DET_TGT_RVA)) != 0xa9be7bfdu ||
        load_u32((const void *)(ab + APPFW_SET_FACE_AF_RVA)) != 0xa9be7bfdu ||
        load_u32((const void *)(ab + APPFW_SET_FACE_AF2_RVA))!= 0xa9be7bfdu ||
        load_u32((const void *)(ab + APPFW_SET_MV_EYE_RVA))  != 0xa9be7bfdu) {
        return 0u;
    }

    prop_lock_fn p_lock   = (prop_lock_fn)(ab + APPFW_PROP_LOCK_RVA);
    prop_lock_fn p_unlock = (prop_lock_fn)(ab + APPFW_PROP_UNLOCK_RVA);
    u64 guard[2] = { 0ull, 0ull };
    p_lock(guard);
    u32 subj_det  = rd_prop_u32(PROP_SUBJ_DET_RVA);
    u32 face_prio = rd_prop_u32(PROP_FACE_PRIO_RVA);
    u32 movie_eye = rd_prop_u32(PROP_MOVIE_EYE_AF_RVA);
    p_unlock(guard);

    typedef void (*cp_ipc_u32_fn)(const u32 *in_buf, u32 *out_status);
    cp_ipc_u32_fn fn_det_tgt  = (cp_ipc_u32_fn)(ab + APPFW_SET_DET_TGT_RVA);
    cp_ipc_u32_fn fn_face_af  = (cp_ipc_u32_fn)(ab + APPFW_SET_FACE_AF_RVA);
    cp_ipc_u32_fn fn_face_af2 = (cp_ipc_u32_fn)(ab + APPFW_SET_FACE_AF2_RVA);
    cp_ipc_u32_fn fn_mv_eye   = (cp_ipc_u32_fn)(ab + APPFW_SET_MV_EYE_RVA);

    u32 mask = 0u;
    if (subj_det == 0u || subj_det == 2u || subj_det == 3u) {
        u32 in_2[2] = { g_env.next_seq_id(), subj_det };
        u32 out_st = 0xffffffffu;
        fn_det_tgt(in_2, &out_st);
        mask |= 1u;
    }
    if (face_prio <= 2u) {
        u32 in_3[3] = { g_env.next_seq_id(), face_prio, 0u };
        u32 out_st = 0xffffffffu;
        fn_face_af(in_3, &out_st);
        mask |= 2u;
        u32 in_2[2] = { g_env.next_seq_id(), face_prio };
        out_st = 0xffffffffu;
        fn_face_af2(in_2, &out_st);
        mask |= 4u;
    }
    if (movie_eye <= 1u) {
        u32 in_2[2] = { g_env.next_seq_id(), movie_eye };
        u32 out_st = 0xffffffffu;
        fn_mv_eye(in_2, &out_st);
        mask |= 8u;
    }
    return mask;
}

static void queue_free_locked(void *p) {
    if (!p) return;
    if (g_free_q_cnt < AP_FREE_Q_CAP) g_free_q[g_free_q_cnt++] = p;
}

static void drain_free_q_unlocked(void) {
    void *local[AP_FREE_Q_CAP];
    u32 n = 0;
    lock_acq();
    n = g_free_q_cnt;
    if (n > 0u) {
        memcpy(local, g_free_q, (unsigned long)n * sizeof(void *));
        g_free_q_cnt = 0u;
    }
    lock_rel();
    if (g_env.free_payload) {
        for (u32 i = 0; i < n; ++i) g_env.free_payload(local[i]);
    }
}

static void send_ap_cp_capture(int start) {
    u32 acq = 0u;
    if (g_env.get_acquire_id_ptr) {
        const void *p = g_env.get_acquire_id_ptr();
        if (p) acq = load_u32(p);
    }
    u32 seq = g_env.next_seq_id ? g_env.next_seq_id() : 0u;
    u32 in_3[3] = { seq, 3u /* CAM_S2_TRIGGER_PC */, acq };
    u32 out_st = 0xffffffffu;
    if (start && g_env.set_cap_start) {
        g_pc_sent = 1u;
        g_pc_ever_sent = 1u;
        g_env.set_cap_start(in_3, &out_st);
        if (out_st != 0u) {
            lock_acq();
            log_err(213u, (i64)((1ull << 32) | (u64)out_st));
            lock_rel();
        }
    } else if (!start && g_env.set_cap_end) {
        g_env.set_cap_end(in_3, &out_st);
        g_pc_sent = 0u;
        if (out_st != 0u) {
            lock_acq();
            log_err(213u, (i64)((u64)out_st));
            lock_rel();
        }
    }
}

static u32 send_ap_cp_bb_out(u32 *out_seq) {
    u32 seq = g_env.next_seq_id ? g_env.next_seq_id() : 0u;
    if (out_seq) *out_seq = seq;
    u32 out_st = 0xffffffffu;
    if (g_env.send_bb_out) g_env.send_bb_out(&seq, &out_st);
    return out_st;
}

static void set_audio_mute_unlocked(int mute, u32 orig_sig) {
    if (!g_env.adf_sys_set_path) return;
    if (mute && !g_audio_muted) {
        u32 in_3[3] = { 3u, 1u, 1u }; /* 7 -> 5 */
        u32 out_st = 0u;
        g_audio_orig_sig = orig_sig;
        g_env.adf_sys_set_path(in_3, &out_st);
        g_audio_muted = 1u;
    } else if (!mute && g_audio_muted) {
        u32 in_3[3] = { g_audio_orig_sig, 1u, 1u }; /* 5 -> 7 */
        u32 out_st = 0u;
        g_env.adf_sys_set_path(in_3, &out_st);
        g_audio_muted = 0u;
    }
}

/* ---------- 7 AP SSR Delegate Hooks (First-ev9 Tag Sync + Zero-Commit Cancel) ---------- */

static void hook_ev6(void *ssr, void *payload) {
    lock_acq();
    if (g_state == ST_ROLLING && !g_r_ev6_fwd && !g_r_held_ev6) {
        g_r_held_ev6 = payload;
        lock_rel();
        return;
    }
    if (g_state == ST_CANCEL_DRAINING && !g_r_ev6_fwd) {
        queue_free_locked(payload);
        lock_rel();
        return;
    }
    g_r_ev6_fwd = 1u;
    ssr_ev_fn orig = g_env.orig_ev6;
    lock_rel();
    if (orig) orig(ssr, payload);
}

static void hook_ev1(void *ssr, void *payload) {
    lock_acq();
    if ((g_state == ST_ROLLING || g_state == ST_CANCEL_DRAINING) && !g_r_ev6_fwd) {
        if (g_state == ST_ROLLING && !g_r_held_ev1) {
            g_r_held_ev1 = payload;
        } else {
            queue_free_locked(payload);
        }
        lock_rel();
        return;
    }
    ssr_ev_fn orig = g_env.orig_ev1;
    lock_rel();
    if (orig) orig(ssr, payload);
}

static void record_cur_round_tag_locked(u32 tag) {
    g_r_tag_ring[g_r_tag_cnt % AP_EV7_RING_CAP] = tag;
    ++g_r_tag_cnt;
}

static int tag_in_cur_round_locked(u32 tag) {
    u32 n = (g_r_tag_cnt < AP_EV7_RING_CAP) ? g_r_tag_cnt : AP_EV7_RING_CAP;
    for (u32 i = 0u; i < n; ++i) {
        if (g_r_tag_ring[i] == tag) return 1;
    }
    return 0;
}

static void hook_ev7(void *ssr, void *payload) {
    lock_acq();
    ++g_r_ev7_seen;
    u32 tag7 = payload ? load_u32((const u8 *)payload + EV7_TAG_OFF) : 0u;
    record_cur_round_tag_locked(tag7);
    if (g_state == ST_ROLLING ||
        ((g_state == ST_COMMITTING || g_state == ST_WAIT_CLOSE) && !g_r_ev9_synced) ||
        g_state == ST_CANCEL_DRAINING) {
        if (g_state == ST_CANCEL_DRAINING) {
            queue_free_locked(payload);
            lock_rel();
            return;
        }
        /* Rolling 256-slot ring of (tag, payload); free oldest when full so AP pool never exhausts */
        if (g_ev7_count >= AP_EV7_RING_CAP) {
            queue_free_locked(g_ev7_ring[g_ev7_head].payload);
            g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
            --g_ev7_count;
            ++g_r_ev7_pruned;
        }
        u32 tail = (g_ev7_head + g_ev7_count) % AP_EV7_RING_CAP;
        g_ev7_ring[tail].payload = payload;
        g_ev7_ring[tail].tag = tag7;
        g_ev7_ring[tail].ts_ns = clock_ns(CLOCK_MONOTONIC);
        ++g_ev7_count;
        lock_rel();
        return;
    }
    ssr_ev_fn orig = g_env.orig_ev7;
    lock_rel();
    if (orig) orig(ssr, payload);
}

/* P0-4 & P1-5 & V1.53: Non-destructive tag9 scan, previous-round write-overlap passthrough,
 * and 100% lock-free stock orig_ev* callbacks */
static void hook_ev9(void *ssr, void *payload) {
    void *p6 = 0, *p1 = 0, *matched_ev7 = 0, *p2 = 0, *p8 = 0;
    void *rem_ev7[AP_EV7_RING_CAP];
    u32 rem_cnt = 0u;
    ssr_ev_fn fn6 = 0, fn1 = 0, fn7 = 0, fn9 = 0, fn2 = 0, fn8 = 0;

    lock_acq();
    u32 tag9 = payload ? load_u32((const u8 *)payload + EV9_TAG_OFF) : 0u;
    int prev_writing = (ssr && (load_u32((const u8 *)ssr + SSR_OFF_SLOT1_WRITING) ||
                                load_u32((const u8 *)ssr + SSR_OFF_SLOT2_WRITING) ||
                                load_u32((const u8 *)ssr + SSR_OFF_CAP_REC_DELTA))) ? 1 : 0;

    /* V1.53 Post-commit write-overlap: while a previous committed round is still draining its
     * background ev9/ev10 writes to the card, its frames carry unique tags NOT in the current
     * round's g_r_tag_ring. Pass those straight through to stock orig_ev9 untouched! */
    if ((g_state == ST_ROLLING || g_state == ST_CANCEL_DRAINING ||
         ((g_state == ST_COMMITTING || g_state == ST_WAIT_CLOSE) && !g_r_ev9_synced)) &&
        prev_writing && !tag_in_cur_round_locked(tag9)) {
        fn9 = g_env.orig_ev9;
        lock_rel();
        if (fn9) fn9(ssr, payload);
        return;
    }

    ++g_r_ev9_seen;
    /* V1.66/V1.69: If monitor thread is mid-way through unlocked Early CP-Ctrl Sync forwarding
     * (orig_ev6/ev1/ev7/ev2/ev8), defer any concurrent ev9 (up to 256) so it NEVER overtakes ev6/ev7! */
    if (g_r_sync_flushing && g_r_defer_ev9_cnt < AP_EV7_RING_CAP) {
        g_r_defer_ev9[g_r_defer_ev9_cnt++] = payload;
        lock_rel();
        return;
    }
    /* Fail-safe: if an unexpected current-round ev9 arrives during ST_ROLLING (e.g. CP guard
     * bypassed a frame), safely promote to ST_WAIT_CLOSE and run exact first-ev9 tag-sync! */
    if (g_state == ST_ROLLING && !g_r_ev9_synced) {
        log_err(204u, (i64)g_round_epoch);
        g_state = ST_WAIT_CLOSE;
        g_r_stop_ns = clock_ns(CLOCK_MONOTONIC);
    }

    if ((g_state == ST_COMMITTING || g_state == ST_WAIT_CLOSE) && !g_r_ev9_synced) {

        /* 1. Read-only non-destructive scan of g_ev7_ring to locate tag9 */
        u32 match_off = 0xFFFFFFFFu;
        for (u32 off = 0u; off < g_ev7_count; ++off) {
            u32 idx = (g_ev7_head + off) % AP_EV7_RING_CAP;
            if (g_ev7_ring[idx].tag == tag9) {
                match_off = off;
                break;
            }
        }

        /* 2. Dequeue held ev6/ev1 to open stock SSR group */
        if (g_r_held_ev6) {
            p6 = g_r_held_ev6;
            g_r_held_ev6 = 0;
            g_r_ev6_fwd = 1u;
        }
        if (g_r_held_ev1) {
            p1 = g_r_held_ev1;
            g_r_held_ev1 = 0;
        }

        if (match_off != 0xFFFFFFFFu) {
            /* Hit: discard preceding evicted head ev7 entries, extract matched_ev7 + remaining FIFO */
            g_r_first_tag = tag9;
            for (u32 i = 0u; i < match_off; ++i) {
                queue_free_locked(g_ev7_ring[g_ev7_head].payload);
                g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
                --g_ev7_count;
                ++g_r_ev7_sync_drop;
            }
            matched_ev7 = g_ev7_ring[g_ev7_head].payload;
            g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
            --g_ev7_count;

            while (g_ev7_count > 0u && rem_cnt < AP_EV7_RING_CAP) {
                rem_ev7[rem_cnt++] = g_ev7_ring[g_ev7_head].payload;
                g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
                --g_ev7_count;
            }
            g_r_ev9_synced = 1u;

            struct { u32 epoch; u32 first_tag; u32 ev7_pruned; u32 ev7_sync_drop; u32 matched; u32 pad; } sr = {
                g_round_epoch, tag9, g_r_ev7_pruned, g_r_ev7_sync_drop, 1u, 0u
            };
            log_append(REC_COMMIT_SYNC, &sr, (u32)sizeof(sr));

            /* Dequeue deferred ev2/ev8 now that exact drop count E is finalized */
            if (g_r_held_ev2) {
                p2 = g_r_held_ev2;
                g_r_held_ev2 = 0;
                u64 dropped = (u64)(g_r_ev7_pruned + g_r_ev7_sync_drop);
                u64 adj = (g_r_ev2_orig >= dropped) ? (g_r_ev2_orig - dropped) : 0ull;
                g_r_ev2_adj = adj;
                store_u64(p2, adj);
                struct { u32 epoch; u32 pad; u64 orig; u64 dropped; u64 adj; } ev = {
                    g_round_epoch, 0u, g_r_ev2_orig, dropped, adj
                };
                log_append(REC_EV2, &ev, (u32)sizeof(ev));
            }
            if (g_r_held_ev8) {
                p8 = g_r_held_ev8;
                g_r_held_ev8 = 0;
            }
        } else {
            /* Miss: record error and NEVER wipe g_ev7_ring or corrupt ev2 drop count */
            log_err(205u, (i64)tag9);
            struct { u32 epoch; u32 first_tag; u32 ev7_pruned; u32 ev7_sync_drop; u32 matched; u32 pad; } sr = {
                g_round_epoch, tag9, g_r_ev7_pruned, g_r_ev7_sync_drop, 0u, g_ev7_count
            };
            log_append(REC_COMMIT_SYNC, &sr, (u32)sizeof(sr));
        }

        fn6 = g_env.orig_ev6;
        fn1 = g_env.orig_ev1;
        fn7 = g_env.orig_ev7;
        fn9 = g_env.orig_ev9;
        fn2 = g_env.orig_ev2;
        fn8 = g_env.orig_ev8;
        lock_rel();

        /* Invoke all stock SSR callbacks strictly unlocked */
        if (p6 && fn6) fn6(ssr, p6);
        if (p1 && fn1) fn1(ssr, p1);
        if (matched_ev7 && fn7) fn7(ssr, matched_ev7);
        if (fn9) fn9(ssr, payload);
        for (u32 i = 0u; i < rem_cnt; ++i) {
            if (fn7) fn7(ssr, rem_ev7[i]);
        }
        if (p2 && fn2) fn2(ssr, p2);
        if (p8 && fn8) fn8(ssr, p8);
        return;
    }

    if (g_state == ST_CANCEL_DRAINING) {
        /* Defensive: CP evicted all frames at 6->7; if a stray ev9 ever arrives, free token */
        queue_free_locked(payload);
        lock_rel();
        return;
    }

    fn9 = g_env.orig_ev9;
    lock_rel();
    if (fn9) fn9(ssr, payload);
}

/* V1.66 Early CP-Ctrl Sync: when ST_WAIT_CLOSE already received ev2 + ev8 and CP finished draining
 * the ring (ring_count==0 && draining==0) while the current round's first ev9 is still stuck 1.5-2.2 s
 * behind a previous burst's card-writeback FIFO, read CP's authoritative PrecapCtrl directly
 * (committed_first_tag + evicted_round + active_epoch), double-verify counts, and immediately release
 * ev6 -> ev1 -> kept ev7s -> adjusted ev2 -> ev8 to stock StillShootRecord unlocked! */
static int try_early_cp_commit_sync_unlocked(void) {
    u8 cb[128];
    u32 cp_draining = 1u;
    if (!read_cp_ro(PRECAP_CTRL_VA, cb, 128u)) return 0;
    if (!read_cp_u32(PRECAP_CTRL_VA + 0xB4u, &cp_draining)) return 0;
    if (load_le32(cb + 0x00u) != PRECAP_MAGIC) return 0;
    if (load_le32(cb + 0x34u) != 0u || cp_draining != 0u) return 0;

    u32 cp_active_ep = load_le32(cb + 0x28u);
    u32 cp_evicted   = load_le32(cb + 0x44u);
    u32 cp_committed = load_le32(cb + 0x48u);
    u32 cp_passthru  = load_le32(cb + 0x4Cu);
    u32 cp_first_tag = load_le32(cb + 0x54u);

    void *ssr = 0;
    void *p6 = 0, *p1 = 0, *p2 = 0, *p8 = 0;
    void *rem_ev7[AP_EV7_RING_CAP];
    u32 rem_cnt = 0u;
    ssr_ev_fn fn6 = 0, fn1 = 0, fn7 = 0, fn2 = 0, fn8 = 0, fn9 = 0;

    lock_acq();
    if (g_state != ST_WAIT_CLOSE || g_r_ev9_synced || !g_r_ev2_seen || !g_r_ev8_seen ||
        g_r_ev7_seen == 0u || g_ev7_count == 0u || !g_env.ssr) {
        lock_rel();
        return 0;
    }

    u32 match_off = 0xFFFFFFFFu;
    u32 sync_tag = 0u;
    if (cp_active_ep == g_round_epoch && cp_committed > 0u) {
        /* Subcase 1: Normal pre-capture commit (ring retained frames flushed to Gate 7).
         * Require BOTH exact 32-bit committed_first_tag match AND exact evicted_round count match! */
        for (u32 off = 0u; off < g_ev7_count; ++off) {
            u32 idx = (g_ev7_head + off) % AP_EV7_RING_CAP;
            if (g_ev7_ring[idx].tag == cp_first_tag) {
                if (g_r_ev7_pruned + off == cp_evicted) {
                    match_off = off;
                    sync_tag = cp_first_tag;
                }
                break;
            }
        }
    } else if (cp_active_ep != g_round_epoch) {
        /* Subcase 2: Pure passthrough commit (S2 pressed before frame 0 hit CP -> 0 CP evictions). */
        if (g_r_ev7_pruned == 0u && g_ev7_count == g_r_ev7_seen &&
            g_r_ev2_orig == (u64)g_r_ev7_seen) {
            match_off = 0u;
            sync_tag = g_ev7_ring[g_ev7_head].tag;
        }
    } else if (cp_committed == 0u && cp_passthru > 0u) {
        /* Subcase 3: Active epoch entered CP with 0 ring commits and >0 passthrough frames. */
        if (cp_evicted >= g_r_ev7_pruned) {
            u32 cand = cp_evicted - g_r_ev7_pruned;
            if (cand < g_ev7_count && (g_ev7_count - cand) == cp_passthru &&
                g_r_ev2_orig == (u64)g_r_ev7_seen) {
                match_off = cand;
                sync_tag = g_ev7_ring[(g_ev7_head + cand) % AP_EV7_RING_CAP].tag;
            }
        }
    }

    if (match_off == 0xFFFFFFFFu) {
        lock_rel();
        return 0; /* Safe fallback: wait for hook_ev9 as before */
    }

    /* Discard preceding CP-evicted ev7 tokens and extract all kept frames in FIFO order */
    g_r_first_tag = sync_tag;
    for (u32 i = 0u; i < match_off; ++i) {
        queue_free_locked(g_ev7_ring[g_ev7_head].payload);
        g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
        --g_ev7_count;
        ++g_r_ev7_sync_drop;
    }
    while (g_ev7_count > 0u && rem_cnt < AP_EV7_RING_CAP) {
        rem_ev7[rem_cnt++] = g_ev7_ring[g_ev7_head].payload;
        g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
        --g_ev7_count;
    }

    if (g_r_held_ev6) {
        p6 = g_r_held_ev6;
        g_r_held_ev6 = 0;
        g_r_ev6_fwd = 1u;
    }
    if (g_r_held_ev1) {
        p1 = g_r_held_ev1;
        g_r_held_ev1 = 0;
    }
    if (g_r_held_ev2) {
        p2 = g_r_held_ev2;
        g_r_held_ev2 = 0;
        u64 dropped = (u64)(g_r_ev7_pruned + g_r_ev7_sync_drop);
        u64 adj = (g_r_ev2_orig >= dropped) ? (g_r_ev2_orig - dropped) : 0ull;
        g_r_ev2_adj = adj;
        store_u64(p2, adj);
        struct { u32 epoch; u32 pad; u64 orig; u64 dropped; u64 adj; } ev = {
            g_round_epoch, 0u, g_r_ev2_orig, dropped, adj
        };
        log_append(REC_EV2, &ev, (u32)sizeof(ev));
    }
    if (g_r_held_ev8) {
        p8 = g_r_held_ev8;
        g_r_held_ev8 = 0;
    }

    g_r_ev9_synced = 1u;
    g_r_sync_flushing = 1u;
    struct { u32 epoch; u32 first_tag; u32 ev7_pruned; u32 ev7_sync_drop; u32 matched; u32 pad; } sr = {
        g_round_epoch, sync_tag, g_r_ev7_pruned, g_r_ev7_sync_drop, 2u, 0u
    };
    log_append(REC_COMMIT_SYNC, &sr, (u32)sizeof(sr));

    ssr = (void *)g_env.ssr;
    fn6 = g_env.orig_ev6;
    fn1 = g_env.orig_ev1;
    fn7 = g_env.orig_ev7;
    fn2 = g_env.orig_ev2;
    fn8 = g_env.orig_ev8;
    fn9 = g_env.orig_ev9;
    lock_rel();

    /* Invoke stock SSR callbacks strictly unlocked in exact Sony stock order */
    if (p6 && fn6) fn6(ssr, p6);
    if (p1 && fn1) fn1(ssr, p1);
    for (u32 i = 0u; i < rem_cnt; ++i) {
        if (fn7) fn7(ssr, rem_ev7[i]);
    }
    if (p2 && fn2) fn2(ssr, p2);
    if (p8 && fn8) fn8(ssr, p8);

    /* Drain any concurrent ev9 that arrived during the ~0.1 ms unlocked forward window */
    for (;;) {
        u32 def_n = 0u;
        lock_acq();
        def_n = g_r_defer_ev9_cnt;
        for (u32 i = 0u; i < def_n; ++i) g_r_defer_ev9_drain[i] = g_r_defer_ev9[i];
        g_r_defer_ev9_cnt = 0u;
        if (def_n == 0u) {
            g_r_sync_flushing = 0u;
            lock_rel();
            break;
        }
        lock_rel();
        for (u32 i = 0u; i < def_n; ++i) {
            if (fn9) fn9(ssr, g_r_defer_ev9_drain[i]);
        }
    }
    return 1;
}

static void hook_ev2(void *ssr, void *payload) {
    lock_acq();
    g_r_ev2_seen = 1u;
    g_r_ev2_orig = payload ? load_u64(payload) : 0ull;

    if ((g_state == ST_ROLLING || g_state == ST_CANCEL_DRAINING) && !g_r_ev6_fwd) {
        if (g_state == ST_ROLLING) {
            /* V1.68: NEVER silently clear g_r_pc_active here! CP slot[8].active stays 1 until
             * AP explicitly sends 0x4039 (send_ap_cp_capture(0)). Flag monitor thread to emit
             * CP_CMD_CANCEL + send_ap_cp_capture(0) on the very next 10 ms tick! */
            g_r_need_pc_stop = 1u;
            g_r_need_cp_cancel = 1u;
            g_state = ST_CANCEL_DRAINING;
            g_r_stop_ns = clock_ns(CLOCK_MONOTONIC);
            g_r_pending_s1 = 0u;
            g_r_pending_s1_low = 0u;
            g_r_pending_s1_ts = 0ull;
        }
        queue_free_locked(payload);
        struct { u32 epoch; u32 pad; u64 orig; u64 dropped; u64 adj; } ev = {
            g_round_epoch, 1u, g_r_ev2_orig, g_r_ev2_orig, 0ull
        };
        log_append(REC_EV2, &ev, (u32)sizeof(ev));
        lock_rel();
        return;
    }

    if ((g_state == ST_COMMITTING || g_state == ST_WAIT_CLOSE) && !g_r_ev9_synced) {
        /* Defer ev2 until first committed ev9 arrives so exact drop count E is finalized */
        g_r_held_ev2 = payload;
        lock_rel();
        return;
    }

    u64 dropped = (u64)(g_r_ev7_pruned + g_r_ev7_sync_drop);
    u64 adj = (g_r_ev2_orig >= dropped) ? (g_r_ev2_orig - dropped) : 0ull;
    g_r_ev2_adj = adj;
    if (payload) store_u64(payload, adj);
    struct { u32 epoch; u32 pad; u64 orig; u64 dropped; u64 adj; } ev = {
        g_round_epoch, 0u, g_r_ev2_orig, dropped, adj
    };
    log_append(REC_EV2, &ev, (u32)sizeof(ev));
    ssr_ev_fn orig = g_env.orig_ev2;
    lock_rel();
    if (orig) orig(ssr, payload);
}

static void hook_ev8(void *ssr, void *payload) {
    lock_acq();
    g_r_ev8_seen = 1u;
    g_r_ev8_ns = clock_ns(CLOCK_MONOTONIC);
    if ((g_state == ST_ROLLING || g_state == ST_CANCEL_DRAINING) && !g_r_ev6_fwd) {
        g_r_ev8_swallowed = 1u;
        queue_free_locked(payload);
        lock_rel();
        return;
    }
    if ((g_state == ST_COMMITTING || g_state == ST_WAIT_CLOSE) && !g_r_ev9_synced) {
        g_r_held_ev8 = payload;
        lock_rel();
        return;
    }
    ssr_ev_fn orig = g_env.orig_ev8;
    lock_rel();
    if (orig) orig(ssr, payload);
}

static void hook_ev10(void *ssr, void *payload) {
    lock_acq();
    ++g_r_ev10_seen;
    ssr_ev_fn orig = g_env.orig_ev10;
    lock_rel();
    if (orig) orig(ssr, payload);
}

static int bind_ssr_locked(int install_now) {
    /* Hardware-proven M4/precapture_abi.h L930: appfw_base + APPFW_SEQ_MGR_RVA IS the
     * static seq_mgr object itself (NOT a pointer to it!). Dereferencing it passed its
     * vtable address as `this` into find_seq(), causing SIGSEGV on S1. */
    void *seq_mgr = (void *)(g_env.appfw_base + APPFW_SEQ_MGR_RVA);
    if (!g_env.find_seq) return -3;
    u8 *ssr = (u8 *)g_env.find_seq(seq_mgr, SEQ_ID_STILL_RECORD);
    if (!ssr || load_u64(ssr + SSR_OFF_VTABLE) != g_env.appfw_base + APPFW_SSR_VTABLE_RVA) return -3;
    u64 meta = load_u64(ssr + 0x008u);
    if (!meta || load_u32((const void *)(meta + 8u)) != SEQ_ID_STILL_RECORD) return -3;
    u64 e1 = load_u64(ssr + SSR_OFF_EV1_FN), e2 = load_u64(ssr + SSR_OFF_EV2_FN),
        e6 = load_u64(ssr + SSR_OFF_EV6_FN), e7 = load_u64(ssr + SSR_OFF_EV7_FN),
        e8 = load_u64(ssr + SSR_OFF_EV8_FN), e9 = load_u64(ssr + SSR_OFF_EV9_FN),
        e10 = load_u64(ssr + SSR_OFF_EV10_FN);
    if (e1  != g_env.appfw_base + APPFW_EV1_THUNK_RVA ||
        e2  != g_env.appfw_base + APPFW_EV2_THUNK_RVA ||
        e6  != g_env.appfw_base + APPFW_EV6_THUNK_RVA ||
        e7  != g_env.appfw_base + APPFW_EV7_THUNK_RVA ||
        e8  != g_env.appfw_base + APPFW_EV8_THUNK_RVA ||
        e9  != g_env.appfw_base + APPFW_EV9_THUNK_RVA ||
        e10 != g_env.appfw_base + APPFW_EV10_THUNK_RVA) return -4;
    g_env.ssr = ssr;
    g_env.orig_ev1 = (ssr_ev_fn)e1; g_env.orig_ev2 = (ssr_ev_fn)e2;
    g_env.orig_ev6 = (ssr_ev_fn)e6; g_env.orig_ev7 = (ssr_ev_fn)e7;
    g_env.orig_ev8 = (ssr_ev_fn)e8; g_env.orig_ev9 = (ssr_ev_fn)e9;
    g_env.orig_ev10 = (ssr_ev_fn)e10;
    if (install_now) {
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV1_FN),  (u64)(void *)hook_ev1,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV2_FN),  (u64)(void *)hook_ev2,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV6_FN),  (u64)(void *)hook_ev6,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV7_FN),  (u64)(void *)hook_ev7,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV8_FN),  (u64)(void *)hook_ev8,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV9_FN),  (u64)(void *)hook_ev9,  __ATOMIC_RELEASE);
        __atomic_store_n((u64 *)(ssr + SSR_OFF_EV10_FN), (u64)(void *)hook_ev10, __ATOMIC_RELEASE);
        g_hooks_active = 7u;
    }
    return 0;
}

static void restore_ssr_hooks_locked(void) {
    if (!g_hooks_active || !g_env.ssr) return;
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV1_FN),  (u64)(void *)g_env.orig_ev1,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV2_FN),  (u64)(void *)g_env.orig_ev2,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV6_FN),  (u64)(void *)g_env.orig_ev6,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV7_FN),  (u64)(void *)g_env.orig_ev7,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV8_FN),  (u64)(void *)g_env.orig_ev8,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV9_FN),  (u64)(void *)g_env.orig_ev9,  __ATOMIC_RELEASE);
    __atomic_store_n((u64 *)(g_env.ssr + SSR_OFF_EV10_FN), (u64)(void *)g_env.orig_ev10, __ATOMIC_RELEASE);
    g_hooks_active = 0u;
}

static void reset_round_locked(void) {
    g_r_pc_active = 0u;
    g_r_need_pc_stop = 0u;
    g_r_need_cp_cancel = 0u;
    g_r_need_cp_commit = 0u;
    g_r_wd_ev7_armed = 0u;
    g_r_wd_ev7_snap = 0u;
    g_r_pending_s1 = g_r_pending_s1_low = 0u;
    g_r_pending_s1_ts = 0ull;
    g_r_held_ev6 = g_r_held_ev1 = g_r_held_ev2 = g_r_held_ev8 = 0;
    g_ev7_head = g_ev7_count = 0u;
    g_r_tag_cnt = 0u;
    g_r_ev6_fwd = g_r_ev9_synced = 0u;
    g_r_sync_flushing = g_r_defer_ev9_cnt = 0u;
    g_r_ev7_seen = g_r_ev7_pruned = g_r_ev7_sync_drop = 0u;
    g_r_ev9_seen = g_r_ev10_seen = 0u;
    g_r_ev2_seen = g_r_ev8_seen = g_r_ev8_swallowed = g_r_bb_out_sent = 0u;
    g_r_ev2_orig = g_r_ev2_adj = 0ull;
    g_r_first_tag = 0u;
    g_r_last_start_ns = 0ull;
    g_r_start_retries = 0u;
}

static u32 check_standby_guards(int *out_usb_active, u32 *out_power_exit) {
    u32 usb0 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 0u);
    u32 usb1 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 1u);
    if (out_usb_active) *out_usb_active = (usb0 != 0u || usb1 != 0u) ? 1 : 0;
    u32 p_off = rd_prop_u32(PROP_POWER_OFF_RVA);
    u32 p_sus = rd_prop_u32(PROP_SUSPENDING_RVA);
    if (out_power_exit) *out_power_exit = (p_off != 0u) ? TERM_POWER_OFF : ((p_sus != 0u) ? TERM_SUSPEND : 0u);

    u32 rej = 0u;
    if (!g_enabled) rej |= (1u << 0);
    if (p_off || p_sus || rd_prop_u32(PROP_POWER_SAVE_RVA)) rej |= (1u << 1);
    if (usb0 || usb1) rej |= (1u << 2);
    if (rd_prop_u32(PROP_SYSTEM_MODE_RVA) != 2u || rd_prop_u32(PROP_SYSTEM_MODE_OPT_RVA) != 0u) rej |= (1u << 3);
    if (rd_prop_u32(PROP_EE_STATUS_RVA) != 1u || rd_prop_u32(PROP_ENABLED_STILL_RVA) != 1u ||
        rd_prop_u32(PROP_EE_START_EN_RVA) != 1u) rej |= (1u << 4);
    if (rd_prop_u32(PROP_WAIT_MODE_TRANS_RVA) || rd_prop_u32(PROP_RESV_MODE_TRANS_RVA) ||
        rd_prop_u32(PROP_MODE_TRANS_STAT_RVA) || rd_prop_u32(PROP_EXP_MODE_TRANS_RVA)) rej |= (1u << 5);
    if (rd_prop_u32(PROP_PLAYBACK_STAT_RVA) || rd_prop_u32(PROP_PLAYBACK_TRANS_RVA) ||
        rd_prop_u32(PROP_AUTO_REV_STAT_RVA) || rd_prop_u32(PROP_WAIT_AUTO_REV_RVA)) rej |= (1u << 6);
    if (rd_prop_u32(PROP_FOCUS_MAG_RVA) || rd_prop_u32(PROP_SCREEN_ENLARGE_RVA)) rej |= (1u << 7);
    u32 top = rd_prop_u32(PROP_TOP_SCREEN_ID_RVA);
    int top_ok = (top == 0u || top == 1u || top == 2u || top == 8u || top == 9u || top == 0xau);
    if (rd_prop_u32(PROP_SCREEN_TYPE_RVA) != 1u || !top_ok) rej |= (1u << 8);
    /* V1.56: Live V1.55 telemetry + M4 live receipt 20261213-191042 proved that during
     * post-burst still card writeback, appFw.so sets PROP_MOVIE_REC_STATE_RVA (0x0ded,
     * movie_recording_state) to 2 (MOVIE_RECORDING_STATE_INVALID: movie recording unavailable
     * while still card writeback is active; 0=STANDBY, 1=RECORDING, 2=INVALID).
     * Likewise PROP_MOVIE_REC_STAT_RVA (0x001c) uses 0=IDLE and 4=STOPPED (stock 0x028f1060:
     * tst w23, #0xfffffffb; active movie recording is 1/2/3).
     * Reject ONLY active movie recording or active bulb exposure (BULB is also impossible
     * under Continuous Drive + Electronic Shutter). */
    u32 mstat  = rd_prop_u32(PROP_MOVIE_REC_STAT_RVA);
    u32 mstate = rd_prop_u32(PROP_MOVIE_REC_STATE_RVA);
    u32 bulb   = rd_prop_u32(PROP_BULB_STATE_RVA);
    if ((mstat != 0u && mstat != 4u) || (mstate != 0u && mstate != 2u) || bulb != 0u) {
        rej |= (1u << 9);
    }
    u32 drv = rd_prop_u32(PROP_MENU_DRIVE_RVA);
    if (!(drv >= 1u && drv <= 3u)) rej |= (1u << 10);
    u32 st = rd_prop_u32(PROP_SHUTTER_TYPE_RVA), sad = rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA);
    if (!((sad == 2u) || (sad == 0u && st == 1u) || (st == 1u && sad != 1u))) rej |= (1u << 11);
    /* V1.53: Allow all 5 still formats: 0=RAW, 1=RAW+JPEG, 2=RAW+HEIF, 3=JPEG, 4=HEIF (reject >=5).
     * CP Stage 6->7 eviction happens BEFORE demosaic/JPEG/HEIF encoding, and stock SSR ev9 +0x748 tag
     * & 1:1 ev7/ev9/ev2 job accounting work uniformly across all 5 formats. */
    u32 fmt = rd_prop_u32(PROP_STILL_FMT_RVA);
    if (fmt > 4u) rej |= (1u << 12);
    if (rd_prop_u32(PROP_AUTO_REV_SET_RVA) != 3u) rej |= (1u << 13);
    if (rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA) != 0u ||
        rd_prop_u8(PROP_WAIT_FIRST_STILL_RVA) != 0u ||
        load_u8((const void *)(g_env.appfw_base + APPFW_CAP_ACTIVE_FLAG_RVA)) != 0u) rej |= (1u << 14);
    if (g_cp_fault_latched) rej |= (1u << 15);
    return rej;
}

static u64 pack_s1_block_diag(u32 sub, u32 rej) {
    u32 b4 = ((rd_prop_u32(PROP_EE_STATUS_RVA) != 1u) ? 1u : 0u) |
             ((rd_prop_u32(PROP_ENABLED_STILL_RVA) != 1u) ? 2u : 0u) |
             ((rd_prop_u32(PROP_EE_START_EN_RVA) != 1u) ? 4u : 0u) |
             ((load_u8((const void *)(g_env.appfw_base + APPFW_CAP_ACTIVE_FLAG_RVA)) != 0u) ? 8u : 0u);
    u32 b14 = ((rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA) != 0u) ? 1u : 0u) |
              ((rd_prop_u8(PROP_WAIT_FIRST_STILL_RVA) != 0u) ? 2u : 0u) |
              ((rd_prop_u32(PROP_AUTO_REV_STAT_RVA) != 0u) ? 4u : 0u) |
              ((rd_prop_u32(PROP_WAIT_AUTO_REV_RVA) != 0u) ? 8u : 0u);
    u32 wr = 0u, crd = 0u, wf = 0u;
    if (g_env.ssr) {
        wr = load_u32(g_env.ssr + SSR_OFF_SLOT1_WRITING) + load_u32(g_env.ssr + SSR_OFF_SLOT2_WRITING);
        crd = load_u32(g_env.ssr + SSR_OFF_CAP_REC_DELTA);
        if (wr > 0xFFFFu) wr = 0xFFFFu;
        if (crd > 0xFFu) crd = 0xFFu;
        if (g_env.ssr[SSR_OFF_WAIT_FIRST]) wf = 0x80u;
    }
    u32 top = rd_prop_u32(PROP_TOP_SCREEN_ID_RVA) & 0x3Fu;
    u32 stp = (rd_prop_u32(PROP_SCREEN_TYPE_RVA) != 1u) ? 0x40u : 0u;
    return ((u64)(rej & 0xFFFFu)) |
           ((u64)(g_state & 0xFu) << 16) |
           ((u64)(sub & 0xFu) << 20) |
           ((u64)(b4 & 0xFu) << 24) |
           ((u64)(b14 & 0xFu) << 28) |
           ((u64)(wr & 0xFFFFu) << 32) |
           ((u64)(crd & 0xFFu) << 48) |
           ((u64)((top | stp | wf) & 0xFFu) << 56);
}

static void maybe_log_s1_block_unlocked(u32 sub, u32 rej) {
    if (g_s1_rej_logged || g_s1_rej_total >= 24u) return;
    g_s1_rej_logged = 1u;
    ++g_s1_rej_total;
    u64 diag = pack_s1_block_diag(sub, rej);
    lock_acq();
    log_err(209u, (i64)diag);
    flush_log();
    lock_rel();
}

static void ensure_pc_stopped_unlocked(void) {
    int need = 0;
    lock_acq();
    if (g_r_pc_active || g_r_need_pc_stop || g_pc_sent) {
        g_r_pc_active = 0u;
        g_r_need_pc_stop = 0u;
        need = 1;
    }
    lock_rel();
    if (need) send_ap_cp_capture(0);
}

static void finish_round_and_bypass_cp(u32 is_commit, int skip_snapshot, u64 t_now) {
    /* V1.68: Unconditionally guarantee CP slot[8].active is cleared BEFORE switching CP to BYPASS! */
    ensure_pc_stopped_unlocked();

    u8 ctrl_snap[256];
    memset(ctrl_snap, 0, sizeof(ctrl_snap));
    (void)read_cp_ro(PRECAP_CTRL_VA, ctrl_snap, 256u);
    u32 cp_state     = load_le32(ctrl_snap + 0x24u);
    u32 cp_evicted   = load_le32(ctrl_snap + 0x44u);
    u32 cp_committed = load_le32(ctrl_snap + 0x48u);
    u32 cp_ring_rem  = load_le32(ctrl_snap + 0x34u);
    u32 cp_errs      = load_le32(ctrl_snap + 0x88u);
    u32 cp_last_err  = load_le32(ctrl_snap + 0x8Cu);

    (void)cp_send_cmd(CP_CMD_BYPASS, PRECAP_MAX_K, g_round_epoch,
                      PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                            g_target_win_ms));

    lock_acq();
    if (cp_state == CP_ST_FAULT_FROZEN && !g_cp_fault_latched) {
        g_cp_fault_latched = 1u;
        g_enabled = 0u;
        log_err(211u, (i64)(((u64)cp_errs << 32) | (u64)cp_last_err));
    }
    restore_ssr_hooks_locked();
    /* Free any residual held payloads on abnormal/timeout round end */
    queue_free_locked(g_r_held_ev6); g_r_held_ev6 = 0;
    queue_free_locked(g_r_held_ev1); g_r_held_ev1 = 0;
    queue_free_locked(g_r_held_ev2); g_r_held_ev2 = 0;
    queue_free_locked(g_r_held_ev8); g_r_held_ev8 = 0;
    while (g_ev7_count > 0u) {
        queue_free_locked(g_ev7_ring[g_ev7_head].payload);
        g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
        --g_ev7_count;
    }
    g_total_ev7_seen += g_r_ev7_seen;
    struct {
        u32 epoch; u32 is_commit; u32 ev7_seen; u32 ev7_dropped;
        u32 ev9_seen; u32 ev10_seen; u32 cp_evicted; u32 cp_committed;
        u32 cp_ring_rem; u32 cp_errs;
    } re = {
        g_round_epoch, is_commit, g_r_ev7_seen, g_r_ev7_pruned + g_r_ev7_sync_drop,
        g_r_ev9_seen, g_r_ev10_seen, cp_evicted, cp_committed, cp_ring_rem, cp_errs
    };
    log_append(REC_ROUND_END, &re, (u32)sizeof(re));
    ++g_rounds_done;
    if (is_commit) ++g_total_commits; else ++g_total_cancels;
    reset_round_locked();
    g_s1_hold_active = 0u;
    g_s1_rearm_fast = 0u;
    g_s1_clean_ticks = 0u;
    g_s1_rej_logged = 0u;
    g_wait_neutral_ns = t_now;
    g_last_round_end_ns = t_now;
    g_state = ST_WAIT_NEUTRAL;
    flush_log();
    lock_rel();
    drain_free_q_unlocked();
    maybe_refill_capid_unlocked(1);
    /* P0-1 & V1.61: Write full 21 KB CP status snapshot on normal round-end or ANY CP error,
     * but skip the heavy 21 KB DMA+file write during hot back-to-back seamless re-arm (skip_snapshot=1
     * && cp_errs==0) to cut ~15-30 ms turnaround latency; always release DMM/mmap immediately! */
    if (!skip_snapshot || cp_errs != 0u) {
        write_cp_status_snapshot_unlocked();
    }
    cp_dma_teardown();
}

static void finalize_and_uninstall(u32 reason) {
    ensure_pc_stopped_unlocked();
    teardown_hud_before_exit_unlocked();
    set_audio_mute_unlocked(0, 0u);
    lock_acq();
    restore_ssr_hooks_locked();
    hud_drain_evts_locked();
    lock_rel();
    drain_free_q_unlocked();

    if (g_ap_mb_unlocked) {
        (void)ap_movie_bird_set_key7(1u);
        g_ap_mb_unlocked = 0u;
    }

    if (g_cp_installed) {
        if (!g_mapped) (void)cp_dma_setup();
        if (!g_snd) (void)uipc_setup(clock_ns(CLOCK_MONOTONIC));
        if (g_mapped && g_snd) {
            (void)cp_send_cmd(CP_CMD_BYPASS, PRECAP_MAX_K, g_round_epoch,
                              PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                    g_target_win_ms));
            /* P0-1: Dump final pre-uninstall 21,376 B CP status snapshot BEFORE zeroing CP RAM! */
            write_cp_status_snapshot_unlocked();
            u32 any_h = 0, c_nz = 99u, d_nz = 99u;
            int urc = cp_engine_uninstall(&any_h, &c_nz, &d_nz);
            struct { i32 rc; u32 any_hook; u32 code_nz; u32 data_nz; } ur = { urc, any_h, c_nz, d_nz };
            log_append(REC_CP_UNINSTALLED, &ur, (u32)sizeof(ur));
            if (urc == 0) {
                g_cp_installed = 0u;
                g_cp_mb_unlocked = 0u;
            }
        }
    }

    lock_acq();
    g_state = ST_DONE;
    g_final_reason = reason;
    struct { u32 reason; u32 rounds; u32 commits; u32 cancels; u32 cp_still_inst; u32 pad; } dn = {
        reason, g_rounds_done, g_total_commits, g_total_cancels, g_cp_installed, 0u
    };
    log_append(REC_DONE, &dn, (u32)sizeof(dn));
    flush_log();
    lock_rel();
    cp_dma_teardown();
}

/* Phase B v1.5.1 Suspend-to-RAM pause (100% ZERO CP/PCIe/DMA/UIPC/DMM traffic during power-off!):
 * Because ST_IDLE already released DMM/mmap and left CP in CP_CMD_BYPASS (pure 3-insn tail-call),
 * power-switch OFF NEVER touches PCIe/CP while upm.ko is shutting down CP. Identical to live-proven
 * M4 v5m: only tears down AP HUD .got.plt and sleeps in ST_SUSPENDED until wake! */
static void enter_suspend_pause_unlocked(u32 pexit) {
    ensure_pc_stopped_unlocked();
    set_audio_mute_unlocked(0, 0u);
    lock_acq();
    restore_ssr_hooks_locked();
    g_s1_hold_active = 0u;
    g_s1_rearm_fast = 0u;
    g_s1_clean_ticks = 0u;
    g_last_round_end_ns = 0ull;
    g_c3_down = 0u;
    g_c3_long_fired = 0u;
    g_wake_clean_ticks = 0u;
    g_wake_retry_cnt = 0u;
    g_state = ST_SUSPENDED;
    hud_emit_mon_evt_locked(HUD_ACT_SUSPEND_PAUSE,
                            hud_mode_from_cfg(g_enabled, g_target_win_ms), pexit);
    flush_log();
    lock_rel();

    teardown_hud_before_exit_unlocked();
    drain_free_q_unlocked();
}

static int is_stock_capture_idle(void) {
    if (g_env.appfw_base != 0u) {
        if (load_u8((const void *)(g_env.appfw_base + APPFW_CAP_ACTIVE_FLAG_RVA)) != 0u) return 0;
        if (rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA) != 0u) return 0;
        if (rd_prop_u8(PROP_WAIT_FIRST_STILL_RVA) != 0u) return 0;
    }
    if (g_env.ssr != (u8 *)0 && g_env.ssr[SSR_OFF_WAIT_FIRST] != 0u) return 0;
    return 1;
}

static int read_key_idx(i32 idx);

/* V1.68: Idempotent Runaway PC(8) Watchdog.
 * Disassembly of ILCE-1 4.00 cpapp-b.bin (0x003cfdd8 / 0x009d3238) proved that CP slot[8].active
 * (PC(8)) is completely independent of physical shutter S2 (slot[1]) and 0x4039 (send_ap_cp_capture(0))
 * is 100% idempotent with zero side effects on slot[1]. If BOTH shutter stages are released (!s1&&!s2)
 * while the camera is still actively shooting after the plugin used PC(8), automatically pulse
 * send_ap_cp_capture(0) so runaway continuous shooting can NEVER deadlock! */
static void runaway_pc_watchdog_unlocked(int s1, int s2, u64 t_now) {
    if (!g_pc_ever_sent) return;
    if (g_state != ST_IDLE && g_state != ST_WAIT_NEUTRAL &&
        g_state != ST_WAIT_CLOSE && g_state != ST_CANCEL_DRAINING) {
        g_wd_release_ns = 0ull;
        g_wd_stop_cnt = 0u;
        return;
    }
    int idle_now = is_stock_capture_idle();
    if (s1 || s2 || idle_now) {
        g_wd_release_ns = 0ull;
        g_wd_stop_cnt = 0u;
        return;
    }

    int trigger = 0;
    if (g_state == ST_IDLE || g_state == ST_WAIT_NEUTRAL) {
        if (g_wd_release_ns == 0ull) g_wd_release_ns = t_now;
        if (t_now >= g_wd_release_ns &&
            (t_now - g_wd_release_ns) >= (u64)AP_RUNAWAY_IDLE_WD_MS * 1000000ull) {
            trigger = 1;
        }
    } else {
        /* ST_WAIT_CLOSE or ST_CANCEL_DRAINING with !s1 && !s2 && !idle_now */
        if (g_wd_release_ns == 0ull) g_wd_release_ns = t_now;
        if (t_now >= g_r_stop_ns &&
            (t_now - g_r_stop_ns) >= (u64)AP_RUNAWAY_EV7_ARM_MS * 1000000ull) {
            if (!g_r_wd_ev7_armed) {
                g_r_wd_ev7_armed = 1u;
                g_r_wd_ev7_snap = g_r_ev7_seen;
            } else if (g_r_ev7_seen >= g_r_wd_ev7_snap + 2u) {
                /* >=2 brand-new frames streamed in >200 ms after stop -> unmistakable runaway PC(8)! */
                trigger = 2;
            }
        }
        if (!trigger && t_now >= g_wd_release_ns &&
            (t_now - g_wd_release_ns) >= (u64)AP_RUNAWAY_DRAIN_WD_MS * 1000000ull) {
            trigger = 3;
        }
    }

    if (trigger && g_wd_stop_cnt < AP_RUNAWAY_WD_MAX &&
        (g_wd_last_stop_ns == 0ull ||
         (t_now >= g_wd_last_stop_ns &&
          (t_now - g_wd_last_stop_ns) >= (u64)AP_RUNAWAY_WD_PERIOD_MS * 1000000ull))) {
        g_wd_last_stop_ns = t_now;
        ++g_wd_stop_cnt;
        send_ap_cp_capture(0);
        lock_acq();
        g_r_pc_active = 0u;
        g_r_need_pc_stop = 0u;
        log_err(210u, (i64)(((u32)(g_state & 0xFu) << 16) | ((u32)(trigger & 0xFu) << 8) | (g_wd_stop_cnt & 0xFFu)));
        flush_log();
        lock_rel();
    }
}

static int step_monitor_once(int s1, int s2, int c_key, u64 t_now) {
    drain_free_q_unlocked();
    if (g_state == ST_DONE) return 1;

    lock_acq();
    hud_drain_evts_locked();
    lock_rel();

    /* V1.68: Runaway PC(8) watchdog runs every tick on all non-recording states */
    runaway_pc_watchdog_unlocked(s1, s2, t_now);

    /* Phase B v1.5.1 Suspend-to-RAM survival state (ZERO AP hooks, ZERO HUD hook, ZERO DMM/mmap!).
     * On power-switch ON wake: waits for live-view standby to settle, probes CP (handles BOTH
     * CP-stayed-in-DRAM instant resume AND CP-cold-reloaded-from-NOR auto-reinstall!), releases
     * DMM/mmap again, re-arms HUD, and preserves user's chosen seconds stop & enabled flag! */
    if (g_state == ST_SUSPENDED) {
        int usb_now = 0;
        u32 pexit = 0u;
        (void)check_standby_guards(&usb_now, &pexit);
        if (usb_now && g_usb_seen_unplugged && !g_card_mode) {
            finalize_and_uninstall(TERM_USB_REPLUG);
            return 1;
        }
        u32 psave = rd_prop_u32(PROP_POWER_SAVE_RVA);
        u32 smode = rd_prop_u32(PROP_SYSTEM_MODE_RVA);
        u32 eesta = rd_prop_u32(PROP_EE_STATUS_RVA);
        /* V1.59: Wake in BOTH Still (2=REC_STILL) and Movie/S&Q (3=REC_MOVIE) live-view!
         * Previously smode==2u only caused cameras waking from power-off/suspend directly in
         * Movie mode to stay stuck in ST_SUSPENDED after CP NOR cold-reload, losing CP P1/P2. */
        if (pexit == 0u && psave == 0u && (smode == 2u || smode == 3u) && eesta == 1u && !usb_now) {
            ++g_wake_clean_ticks;
            u32 need_ticks = g_test_mode ? 2u : AP_WAKE_SETTLE_TICKS;
            if (g_wake_clean_ticks >= need_ticks) {
                g_wake_clean_ticks = 0u;
                int ok = 0;
                if (cp_dma_setup() && uipc_setup(t_now)) {
                    u32 l2_0 = 0, h1 = 0, h2 = 0, mag = 0;
                    int rd_ok = (read_cp_u32(PRECAP_L2_PTE0_VA, &l2_0) &&
                                 read_cp_u32(HOOK_STAGE_VA, &h1) &&
                                 read_cp_u32(HOOK_LDE_VA, &h2) &&
                                 read_cp_u32(PRECAP_CTRL_VA, &mag)) ? 1 : 0;
                    if (rd_ok && l2_0 == PRECAP_L2_PTE0_EXEC &&
                        h1 == PRECAP_HOOK_STAGE_PATCH_U32 &&
                        h2 == PRECAP_HOOK_LDE_PATCH_U32 &&
                        mag == PRECAP_MAGIC) {
                        /* Case A: CP preserved in DRAM across mem suspend -> verify UIPC live! */
                        g_cp_installed = 1u;
                        if (cp_movie_bird_apply() >= 0) g_cp_mb_unlocked = 1u;
                        if (cp_send_cmd(CP_CMD_BYPASS, PRECAP_MAX_K, g_round_epoch,
                                        PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                              g_target_win_ms)) == 0) {
                            write_cp_status_snapshot_unlocked();
                            ok = 1;
                        } else {
                            log_err(208u, 0);
                        }
                    } else {
                        /* Case B: CP cold-reloaded from NOR during suspend -> cleanly reinstall! */
                        g_cp_installed = 0u;
                        g_cp_fault_latched = 0u;
                        int irc = cp_engine_install(g_target_win_ms);
                        if (irc == 0) {
                            write_cp_status_snapshot_unlocked();
                            ok = 1;
                        } else {
                            log_err(206u, (i64)irc);
                        }
                    }
                    cp_dma_teardown();
                } else {
                    log_err(207u, 0);
                    cp_dma_teardown();
                }
                if (ok) {
                    if (smode == 3u && g_ap_mb_unlocked && g_cp_mb_unlocked) {
                        (void)ap_movie_bird_sync_cp_unlocked();
                    }
                    lock_acq();
                    if (!__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) {
                        g_hud_want_show     = 0u;
                        g_hud_hook_checked  = 0u;
                        g_hud_teardown_sent = 0u;
                        g_hud_teardown_done = 0u;
                        __atomic_store_n(&g_hud_req, hud_pack_req(g_hud_req_seq, g_hud_mode_idx, 0u, 0u), __ATOMIC_RELEASE);
                    }
                    g_s1_hold_active = 0u;
                    g_s1_rearm_fast = 0u;
                    g_s1_clean_ticks = 0u;
                    g_c3_down = 0u;
                    g_c3_long_fired = 0u;
                    g_wake_retry_cnt = 0u;
                    g_state = ST_WAIT_NEUTRAL;
                    hud_emit_mon_evt_locked(HUD_ACT_SUSPEND_RESUME,
                                            hud_mode_from_cfg(g_enabled, g_target_win_ms),
                                            ((smode & 0xfu) << 4) | (g_cp_mb_unlocked & 1u));
                    flush_log();
                    lock_rel();
                } else {
                    ++g_wake_retry_cnt;
                    if (g_wake_retry_cnt >= 3u) {
                        finalize_and_uninstall(TERM_ERROR);
                        return 1;
                    }
                }
            }
        } else {
            g_wake_clean_ticks = 0u;
        }
        return 0;
    }

    if (g_state == ST_WAIT_NEUTRAL || g_state == ST_IDLE) {
        int usb_now = 0;
        u32 pexit = 0u;
        u32 rej = check_standby_guards(&usb_now, &pexit);
        u32 usb_jack = rd_prop_u32(PROP_USB_JACK_RVA);
        u32 sm_cur = rd_prop_u32(PROP_SYSTEM_MODE_RVA);
        if (!usb_now && usb_jack != 0u && (sm_cur == 2u || sm_cur == 3u) &&
            rd_prop_u32(PROP_EE_STATUS_RVA) == 1u) {
            if (!g_usb_seen_unplugged) {
                g_usb_seen_unplugged = 1u;
                g_usb_unplug_ns = t_now;
            }
        }
        /* Lazily install M4 v5m HUD .got.plt hook once on live-view standby (or in test mode).
         * Also handles post-suspend deferred teardown completion safely! */
        if (g_env.hud_capable && (g_usb_seen_unplugged || g_test_mode)) {
            if (g_hud_teardown_sent && !__atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE)) {
                g_hud_teardown_sent = 0u;
                g_hud_teardown_done = 0u;
                g_hud_hook_checked  = 0u;
                __atomic_store_n(&g_hud_req, hud_pack_req(g_hud_req_seq, g_hud_mode_idx, 0u, 0u), __ATOMIC_RELEASE);
            }
            if (!g_hud_hook_checked) {
                lock_acq();
                try_install_hud_hook_locked();
                lock_rel();
            }
        }
        if (pexit != 0u) {
            if (g_survive_suspend) {
                enter_suspend_pause_unlocked(pexit);
                return 0;
            }
            finalize_and_uninstall(pexit);
            return 1;
        }
        if (usb_now && g_usb_seen_unplugged) {
            if (g_card_mode) {
                /* V1.52 card-load mode: keep USB normal for photo transfer; NEVER uninstall!
                 * Enter zero-CP-traffic ST_SUSPENDED pause and auto-resume/reinstall on USB unplug. */
                enter_suspend_pause_unlocked(TERM_USB_REPLUG);
                return 0;
            }
            if (g_rounds_done > 0u || (t_now >= g_usb_unplug_ns && t_now - g_usb_unplug_ns >= 3000000000ull)) {
                finalize_and_uninstall(TERM_USB_REPLUG);
                return 1;
            }
        }

        if (g_state == ST_WAIT_NEUTRAL) {
            if (!s1 && !s2) {
                g_state = ST_IDLE;
                g_s1_hold_active = 0u;
                g_s1_rearm_fast = 0u;
                g_s1_clean_ticks = 0u;
                g_s1_rej_logged = 0u;
            } else if (s1 && !s2 && t_now >= g_wait_neutral_ns &&
                       (t_now - g_wait_neutral_ns) >= 250000000ull) {
                maybe_log_s1_block_unlocked(1u, rej);
            }
            return 0;
        }

        /* S1 or S2 always has absolute priority: immediately hide HUD & cancel any C-key hold! */
        if (s1 || s2) {
            g_c3_down = 0u;
            g_c3_long_fired = 0u;
            hud_request_hide_locked();
        }
        /* Auto-hide HUD on 2.0 s expiry, non-standby screen, or any display-route change */
        if (g_hud_want_show) {
            u32 top = rd_prop_u32(PROP_TOP_SCREEN_ID_RVA);
            int top_ok = (top == 0u || top == 1u || top == 2u || top == 8u || top == 9u || top == 0xau);
            int standby_ok = (rd_prop_u32(PROP_SYSTEM_MODE_RVA) == 2u &&
                              rd_prop_u32(PROP_SYSTEM_MODE_OPT_RVA) == 0u &&
                              rd_prop_u32(PROP_EE_STATUS_RVA) == 1u &&
                              rd_prop_u32(PROP_PLAYBACK_STAT_RVA) == 0u &&
                              rd_prop_u32(PROP_PLAYBACK_TRANS_RVA) == 0u &&
                              rd_prop_u32(PROP_SCREEN_TYPE_RVA) == 1u && top_ok &&
                              rd_prop_u32(PROP_SCREEN_ENLARGE_RVA) == 0u &&
                              rd_prop_u32(PROP_FOCUS_MAG_RVA) == 0u &&
                              !usb_now && rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA) == 0u) ? 1 : 0;
            int route_same = (rd_prop_u32(PROP_DISPLAY_OUTPUT_RVA) == g_hud_route_out &&
                              rd_prop_u32(PROP_HDMI_CONNECT_RVA)   == g_hud_route_hdmi &&
                              rd_prop_u32(PROP_EVF_SWITCH_RVA)     == g_hud_route_evf &&
                              rd_prop_u32(PROP_PANEL_TILT_RVA)     == g_hud_route_tilt) ? 1 : 0;
            if (t_now >= g_hud_hide_at_ns || !standby_ok || !route_same) {
                hud_request_hide_locked();
            }
        }

        /* Silent C1..C4 NOT_SET shortcut with M4 AAA Sprite HUD banner (ZERO C-key beeps!) */
        if (!s1 && !s2) {
            if (c_key && !g_c3_down) {
                g_c3_down = 1u;
                g_c3_press_ns = t_now;
                g_c3_long_fired = 0u;
            } else if (c_key && g_c3_down && !g_c3_long_fired &&
                       t_now >= g_c3_press_ns && (t_now - g_c3_press_ns) >= (u64)AP_C3_LONG_MS * 1000000ull) {
                g_c3_long_fired = 1u;
                g_enabled = g_enabled ? 0u : 1u;
                lock_acq();
                hud_request_show_locked(g_enabled, g_target_win_ms, t_now);
                struct { u32 act; u32 enabled; u32 win_ms; u32 pad; } ka = { 2u, g_enabled, g_target_win_ms, 0u };
                log_append(REC_KEY_ACTION, &ka, (u32)sizeof(ka));
                flush_log();
                lock_rel();
            } else if (!c_key && g_c3_down) {
                u32 was_long = g_c3_long_fired;
                g_c3_down = g_c3_long_fired = 0u;
                if (!was_long) {
                    if (g_enabled) {
                        /* 5-stop seconds cycle: 0.1s -> 0.3s -> 0.5s -> 0.7s -> 1.0s -> 0.1s */
                        g_target_win_ms = next_win_ms(g_target_win_ms);
                        lock_acq();
                        hud_request_show_locked(g_enabled, g_target_win_ms, t_now);
                        struct { u32 act; u32 enabled; u32 win_ms; u32 pad; } ka = { 1u, g_enabled, g_target_win_ms, 0u };
                        log_append(REC_KEY_ACTION, &ka, (u32)sizeof(ka));
                        flush_log();
                        lock_rel();
                    } else {
                        /* Short press while OFF: show "PRECAP OFF" HUD toast silently */
                        lock_acq();
                        hud_request_show_locked(0u, g_target_win_ms, t_now);
                        struct { u32 act; u32 enabled; u32 win_ms; u32 pad; } ka = { 3u, 0u, g_target_win_ms, 0u };
                        log_append(REC_KEY_ACTION, &ka, (u32)sizeof(ka));
                        flush_log();
                        lock_rel();
                    }
                }
            }
        }

        if (s1 && !s2) {
            if (!g_s1_hold_active) {
                g_s1_hold_active = 1u;
                g_s1_rearm_fast = 0u;
                g_s1_press_ns = t_now;
                g_s1_clean_ticks = 0u;
                g_s1_rej_logged = 0u;
            }
            if (rej != 0u) {
                g_s1_clean_ticks = 0u;
                if (t_now >= g_s1_press_ns && (t_now - g_s1_press_ns) >= 200000000ull) {
                    maybe_log_s1_block_unlocked(2u, rej);
                }
                return 0;
            }
            ++g_s1_clean_ticks;
            u64 need_ns = (u64)(g_s1_rearm_fast ? AP_S1_REARM_DEBOUNCE_MS : AP_S1_DEBOUNCE_MS) * 1000000ull;
            u32 need_ticks = (need_ns == 0ull) ? 1u : (g_s1_rearm_fast ? 2u : 3u);
            if (t_now < g_s1_press_ns || (t_now - g_s1_press_ns) < need_ns ||
                g_s1_clean_ticks < need_ticks) {
                return 0;
            }
            /* V1.64: Enforce >=100 ms cooldown after ANY round ends (commit OR cancel) before sending
             * next PC(8) start, preventing stock CaptureSequence from colliding with in-flight teardown! */
            if (g_last_round_end_ns != 0ull && t_now >= g_last_round_end_ns &&
                (t_now - g_last_round_end_ns) < (u64)AP_POST_ROUND_COOLDOWN_MS * 1000000ull) {
                return 0;
            }

            lock_acq();
            if (bind_ssr_locked(0) != 0) {
                lock_rel();
                maybe_log_s1_block_unlocked(3u, rej);
                return 0;
            }
            /* V1.53: Allow starting next pre-capture round while previous committed round is still
             * flushing to the card (slot1/2_writing > 0 or cap_rec_delta > 0); only gate on wait_first. */
            if (g_env.ssr[SSR_OFF_WAIT_FIRST]) {
                lock_rel();
                maybe_log_s1_block_unlocked(4u, rej);
                return 0;
            }
            if (bind_ssr_locked(1) != 0) {
                lock_rel();
                finalize_and_uninstall(TERM_ERROR);
                return 1;
            }
            reset_round_locked();
            ++g_round_epoch;
            g_r_win_ms = g_target_win_ms;
            g_r_start_ns = t_now;
            g_r_last_start_ns = t_now;
            g_r_start_retries = 0u;
            g_r_pc_active = 1u;
            g_state = ST_ROLLING;
            struct { u32 epoch; u32 target_win_ms; } rs = { g_round_epoch, g_r_win_ms };
            log_append(REC_ROUND_START, &rs, (u32)sizeof(rs));
            lock_rel();

            /* Mute half-press shutter audio if audible */
            u32 sil = rd_prop_u32(PROP_SILENT_MODE_RVA);
            u32 sig = rd_prop_u32(PROP_AUDIO_SIG_RVA);
            if (g_mute_audio && sil == 1u && (sig == 0u || sig == 2u)) {
                set_audio_mute_unlocked(1, sig);
            }

            /* Switch CP to time-window HOLD mode BEFORE starting PC(8) burst! */
            u32 cp_st_pre = 0u;
            int dma_ok = cp_dma_setup();
            int cp_frozen = (dma_ok && read_cp_u32(PRECAP_CTRL_VA + 0x24u, &cp_st_pre) &&
                             cp_st_pre == CP_ST_FAULT_FROZEN) ? 1 : 0;
            if (!dma_ok || cp_frozen ||
                cp_send_cmd(CP_CMD_HOLD, PRECAP_MAX_K, g_round_epoch,
                            PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                  g_r_win_ms)) != 0) {
                cp_dma_teardown();
                set_audio_mute_unlocked(0, 0u);
                lock_acq();
                if (cp_frozen) {
                    g_cp_fault_latched = 1u;
                    g_enabled = 0u;
                    log_err(211u, (i64)g_round_epoch);
                } else {
                    log_err(201u, (i64)g_round_epoch);
                }
                restore_ssr_hooks_locked();
                g_r_pc_active = 0u;
                g_state = ST_WAIT_NEUTRAL;
                flush_log();
                lock_rel();
                return 0;
            }
            /* V1.68: Re-verify state & live shutter keys right before firing PC(8) start!
             * Prevents leaking slot[8].active=1 if hook_ev2/hook_ev9 moved g_state out of ST_ROLLING
             * OR user released S1 / slammed S2 during the 1-5 ms CP_CMD_HOLD setup window! */
            int live_s1 = g_test_mode ? s1 : read_key_idx(g_env.idx_s1);
            int live_s2 = g_test_mode ? s2 : read_key_idx(g_env.idx_s2);
            int can_fire = 0;
            int abort_cancel = 0;
            lock_acq();
            if (g_state == ST_ROLLING && g_r_pc_active && live_s1 && !live_s2) {
                can_fire = 1;
            } else if (g_state == ST_ROLLING) {
                g_r_pc_active = 0u;
                g_state = ST_CANCEL_DRAINING;
                g_r_stop_ns = t_now;
                g_r_pending_s1 = 0u;
                g_r_pending_s1_low = (!live_s1 && !live_s2) ? 1u : 0u;
                g_r_pending_s1_ts = 0ull;
                abort_cancel = 1;
            }
            lock_rel();
            if (can_fire) {
                send_ap_cp_capture(1);
            } else if (abort_cancel) {
                (void)cp_send_cmd(CP_CMD_CANCEL, PRECAP_MAX_K, g_round_epoch,
                                  PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                        g_r_win_ms));
            }
            return 0;
        } else {
            g_s1_hold_active = 0u;
            g_s1_rearm_fast = 0u;
            g_s1_clean_ticks = 0u;
            g_s1_rej_logged = 0u;
        }
        return 0;
    }

    if (g_state == ST_ROLLING) {
        maybe_refill_capid_unlocked(0);
        /* V1.69: Immediately abort & stop PC(8) if power-off/suspend or USB replug arrives
         * while user is still holding S1 half-pressed — never linger in ST_ROLLING! */
        {
            u32 p_off_r = rd_prop_u32(PROP_POWER_OFF_RVA);
            u32 p_sus_r = rd_prop_u32(PROP_SUSPENDING_RVA);
            u32 usb_r = (rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 0u) != 0u ||
                         rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 1u) != 0u) ? 1u : 0u;
            if (p_off_r || p_sus_r || (usb_r && g_usb_seen_unplugged)) {
                lock_acq();
                int need_stop = (g_r_pc_active || g_pc_sent) ? 1 : 0;
                g_r_pc_active = 0u;
                g_state = ST_CANCEL_DRAINING;
                g_r_stop_ns = t_now;
                g_r_pending_s1 = 0u;
                g_r_pending_s1_low = 0u;
                g_r_pending_s1_ts = 0ull;
                lock_rel();
                (void)cp_send_cmd(CP_CMD_CANCEL, PRECAP_MAX_K, g_round_epoch,
                                  PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                        g_r_win_ms));
                if (need_stop) send_ap_cp_capture(0);
                return 0;
            }
        }
        if (s2) {
            /* Full-press S2: switch CP to COMMIT (flushes retained frames to Gate 7 + passthrough) */
            lock_acq();
            g_state = ST_COMMITTING;
            lock_rel();
            u32 cflags = PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                               g_r_win_ms);
            int crc = cp_send_cmd(CP_CMD_COMMIT, PRECAP_MAX_K, g_round_epoch, cflags);
            if (crc != 0) crc = cp_send_cmd(CP_CMD_COMMIT, PRECAP_MAX_K, g_round_epoch, cflags);
            if (crc != 0) {
                lock_acq();
                g_r_need_cp_commit = 5u;
                log_err(212u, (i64)g_round_epoch);
                lock_rel();
            }
            set_audio_mute_unlocked(0, 0u);
            return 0;
        }
        if (!s1) {
            /* S1 release without S2: switch CP to CANCEL + stop PC(8), prime PENDING_S1 low state */
            lock_acq();
            int need_stop = (int)g_r_pc_active;
            g_r_pc_active = 0u;
            g_state = ST_CANCEL_DRAINING;
            g_r_stop_ns = t_now;
            g_r_pending_s1 = 0u;
            g_r_pending_s1_low = (!s1 && !s2) ? 1u : 0u;
            g_r_pending_s1_ts = 0ull;
            lock_rel();
            (void)cp_send_cmd(CP_CMD_CANCEL, PRECAP_MAX_K, g_round_epoch,
                              PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                    g_r_win_ms));
            if (need_stop) send_ap_cp_capture(0);
            return 0;
        }
        /* V1.65: Fast stock-idle full-buffer auto-recovery! Only when stock capture is confirmed 100% idle
         * (cap_active==0 && still_shoot==0 && wait_first==0 -> stock genuinely rejected PC(8) on full buffer,
         * NOT actively exposing frame 0!), retry send_ap_cp_capture(1) every 120 ms for up to 7.2 s so
         * pre-capture picks up almost instantly the moment card writeback frees slots! */
        if (g_r_pc_active && g_r_ev7_seen == 0u && !g_r_ev6_fwd &&
            g_r_held_ev6 == 0 && g_r_held_ev1 == 0 &&
            !g_r_ev2_seen && !g_r_ev8_seen &&
            g_r_start_retries < AP_SILENT_RETRY_MAX &&
            is_stock_capture_idle() &&
            t_now >= g_r_last_start_ns &&
            (t_now - g_r_last_start_ns) >= (u64)AP_SILENT_IDLE_RETRY_MS * 1000000ull) {
            u32 cp_ring_cnt = 1u;
            (void)read_cp_u32(PRECAP_CTRL_VA + 0x34u, &cp_ring_cnt);
            int usb_tmp = 0;
            u32 pexit_tmp = 0u;
            u32 rej_tmp = check_standby_guards(&usb_tmp, &pexit_tmp);
            if (cp_ring_cnt == 0u && rej_tmp == 0u && !usb_tmp && pexit_tmp == 0u &&
                is_stock_capture_idle()) {
                int live_s1 = g_test_mode ? s1 : read_key_idx(g_env.idx_s1);
                int live_s2 = g_test_mode ? s2 : read_key_idx(g_env.idx_s2);
                int ok_retry = 0;
                lock_acq();
                if (g_state == ST_ROLLING && g_r_pc_active && g_r_ev7_seen == 0u &&
                    !g_r_ev2_seen && !g_r_ev8_seen && live_s1 && !live_s2) {
                    g_r_last_start_ns = t_now;
                    ++g_r_start_retries;
                    ok_retry = 1;
                }
                lock_rel();
                if (ok_retry) send_ap_cp_capture(1);
            }
        }
        return 0;
    }

    if (g_state == ST_COMMITTING) {
        if (g_r_need_cp_commit > 0u) {
            u32 cflags = PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                               g_r_win_ms);
            if (cp_send_cmd(CP_CMD_COMMIT, PRECAP_MAX_K, g_round_epoch, cflags) == 0) {
                g_r_need_cp_commit = 0u;
            } else {
                --g_r_need_cp_commit;
            }
        }
        if (!s2) {
            lock_acq();
            int need_stop = (int)g_r_pc_active;
            g_r_pc_active = 0u;
            g_state = ST_WAIT_CLOSE;
            g_r_stop_ns = t_now;
            g_r_pending_s1_low = (!s1 && !s2) ? 1u : 0u;
            /* V1.61: If user half-released S2 back to S1 (keeping S1 pressed), immediately prime
             * PENDING_S1 so next pre-capture round arms automatically as soon as close completes! */
            if (s1 && !s2 && g_enabled) {
                g_r_pending_s1 = 1u;
                g_r_pending_s1_ts = t_now;
            } else {
                g_r_pending_s1 = 0u;
                g_r_pending_s1_ts = 0ull;
            }
            lock_rel();
            if (need_stop) send_ap_cp_capture(0);
            return 0;
        }
        /* V1.65: Fast 120 ms stock-idle auto-retry in ST_COMMITTING when initial PC(8) was dropped by
         * full buffer (gated on is_stock_capture_idle() so it never races an actively exposing frame 0). */
        if (g_r_pc_active && g_r_ev7_seen == 0u && !g_r_ev6_fwd &&
            g_r_held_ev6 == 0 && g_r_held_ev1 == 0 &&
            !g_r_ev2_seen && !g_r_ev8_seen &&
            g_r_start_retries < AP_SILENT_RETRY_MAX &&
            is_stock_capture_idle() &&
            t_now >= g_r_last_start_ns &&
            (t_now - g_r_last_start_ns) >= (u64)AP_COMMIT_RETRY_MS * 1000000ull) {
            u32 cp_ring_cnt = 1u;
            (void)read_cp_u32(PRECAP_CTRL_VA + 0x34u, &cp_ring_cnt);
            int usb_tmp = 0;
            u32 pexit_tmp = 0u;
            u32 rej_tmp = check_standby_guards(&usb_tmp, &pexit_tmp);
            if (cp_ring_cnt == 0u && rej_tmp == 0u && !usb_tmp && pexit_tmp == 0u &&
                is_stock_capture_idle()) {
                int live_s2 = g_test_mode ? s2 : read_key_idx(g_env.idx_s2);
                int ok_retry = 0;
                lock_acq();
                if (g_state == ST_COMMITTING && g_r_pc_active && g_r_ev7_seen == 0u &&
                    !g_r_ev2_seen && !g_r_ev8_seen && live_s2) {
                    g_r_last_start_ns = t_now;
                    ++g_r_start_retries;
                    ok_retry = 1;
                }
                lock_rel();
                if (ok_retry) send_ap_cp_capture(1);
            }
        }
        return 0;
    }

    if (g_state == ST_WAIT_CLOSE) {
        if (g_r_need_cp_commit > 0u) {
            u32 cflags = PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                               g_r_win_ms);
            if (cp_send_cmd(CP_CMD_COMMIT, PRECAP_MAX_K, g_round_epoch, cflags) == 0) {
                g_r_need_cp_commit = 0u;
            } else {
                --g_r_need_cp_commit;
            }
        }
        /* V1.68: Whenever S2 is released (!s2), immediately stop PC(8) — even if S1 is still held
         * (closes hook_ev9 fail-safe ST_ROLLING -> ST_WAIT_CLOSE slot[8].active leak)! */
        if ((g_r_pc_active || g_pc_sent) && !s2) {
            ensure_pc_stopped_unlocked();
        }
        /* V1.61: Latch BOTH half-release (S2->S1 kept held) AND full release -> rapid re-press! */
        if (!s1 && !s2) {
            g_r_pending_s1_low = 1u;
            g_r_pending_s1 = 0u;
            g_r_pending_s1_ts = 0ull;
        } else if (s2 || !g_enabled) {
            g_r_pending_s1 = 0u;
            g_r_pending_s1_low = 0u;
            g_r_pending_s1_ts = 0ull;
        } else if (s1 && !s2) {
            if (!g_r_pending_s1) {
                g_r_pending_s1 = 1u;
                g_r_pending_s1_ts = t_now;
            }
        }
        /* V1.53: Finish committed round as soon as capture stops (ev9_synced + ev2 + ev8 + wf==0)
         * and CP ring is drained (ring_count==0 && draining==0), WITHOUT waiting for card writeback
         * (slot1/2_writing, cap_rec_delta, ev10) to hit 0 — enabling instant back-to-back pre-capture! */
        u32 wf  = (u32)g_env.ssr[SSR_OFF_WAIT_FIRST];
        u32 cp_ring_cnt = 1u, cp_draining = 1u;
        int empty_commit = (g_r_ev7_seen == 0u && !g_r_ev6_fwd && g_r_held_ev6 == 0 &&
                            !g_r_ev2_seen && !g_r_ev8_seen && !g_r_ev9_synced && wf == 0u);
        if ((g_r_ev2_seen && g_r_ev8_seen && wf == 0u) || empty_commit) {
            (void)read_cp_u32(PRECAP_CTRL_VA + 0x34u, &cp_ring_cnt);
            (void)read_cp_u32(PRECAP_CTRL_VA + 0xB4u, &cp_draining);
        }
        if (!g_r_ev9_synced && g_r_ev2_seen && g_r_ev8_seen && wf == 0u &&
            g_r_ev7_seen > 0u && cp_ring_cnt == 0u && cp_draining == 0u) {
            (void)try_early_cp_commit_sync_unlocked();
        }
        int done = (g_r_ev9_synced && g_r_ev2_seen && g_r_ev8_seen &&
                    wf == 0u && cp_ring_cnt == 0u && cp_draining == 0u);
        int close_silent = (empty_commit && is_stock_capture_idle() &&
                            cp_ring_cnt == 0u && cp_draining == 0u &&
                            t_now >= g_r_stop_ns &&
                            (t_now - g_r_stop_ns) >= (u64)AP_CP_SILENT_CLOSE_MS * 1000000ull);
        int hard_tmo = (t_now >= g_r_stop_ns && (t_now - g_r_stop_ns) > (u64)AP_WAIT_CLOSE_MS * 1000000ull);
        int tmo = (!done && (close_silent || hard_tmo));
        if (done || tmo) {
            int clean_end = (done || (close_silent && !hard_tmo)) ? 1 : 0;
            int seamless_rearm = (clean_end && g_r_pending_s1 && s1 && !s2 && g_enabled) ? 1 : 0;
            /* V1.61/V1.62 blind-window fix: On clean commit close (or clean empty-buffer close)
             * with S2 released (!s2), ALWAYS hand off straight to ST_IDLE (never ST_WAIT_NEUTRAL)! */
            int direct_idle = (clean_end && !s2) ? 1 : 0;
            u64 pend_ts = g_r_pending_s1_ts;
            if (!done) log_err(202u, (i64)(close_silent ? (0x10000u | (g_r_start_retries & 0xffffu)) : g_r_ev10_seen));
            finish_round_and_bypass_cp(1u, seamless_rearm, t_now);
            if (seamless_rearm) {
                g_state = ST_IDLE;
                g_s1_hold_active = 1u;
                g_s1_rearm_fast = 1u;
                g_s1_press_ns = pend_ts ? pend_ts : t_now;
                g_s1_clean_ticks = 0u;
            } else if (direct_idle) {
                g_state = ST_IDLE;
            }
        }
        return 0;
    }

    if (g_state == ST_CANCEL_DRAINING) {
        /* V1.68: Drain any pending CP_CMD_CANCEL / PC(8) stop (e.g. flagged by hook_ev2 on SSR thread)! */
        int need_cp_cancel = 0;
        lock_acq();
        if (g_r_need_cp_cancel) {
            g_r_need_cp_cancel = 0u;
            need_cp_cancel = 1;
        }
        lock_rel();
        if (need_cp_cancel) {
            (void)cp_send_cmd(CP_CMD_CANCEL, PRECAP_MAX_K, g_round_epoch,
                              PRECAP_CMD_FLAGS_PACK(CP_FLAG_DIAG_ENABLE | CP_FLAG_STRICT_GUARDS | CP_FLAG_TIME_WINDOW,
                                                    g_r_win_ms));
        }
        if (g_r_need_pc_stop || g_r_pc_active || g_pc_sent) {
            ensure_pc_stopped_unlocked();
        }

        /* M4 v5i/v5m PENDING_S1: latch rapid S1 re-press during cancel drain so
         * the user NEVER has to release & re-press S1 again when rapidly tapping S1! */
        if (!s1 && !s2) {
            g_r_pending_s1_low = 1u;
            g_r_pending_s1 = 0u;
            g_r_pending_s1_ts = 0ull;
        } else if (s2 || !g_enabled) {
            g_r_pending_s1 = 0u;
            g_r_pending_s1_low = 0u;
            g_r_pending_s1_ts = 0ull;
        } else if (g_r_pending_s1_low && s1 && !s2) {
            if (!g_r_pending_s1) {
                g_r_pending_s1 = 1u;
                g_r_pending_s1_ts = t_now;
            }
        }

        if (g_audio_muted && g_r_ev8_seen) {
            set_audio_mute_unlocked(0, 0u);
        }
        if (g_r_ev8_swallowed && !g_r_bb_out_sent) {
            g_r_bb_out_sent = 1u;
            u32 bseq = 0u;
            u32 brc = send_ap_cp_bb_out(&bseq);
            lock_acq();
            struct { u32 epoch; u32 seq; u32 rc; u32 pad; } bb = { g_round_epoch, bseq, brc, 0u };
            log_append(REC_BB_OUT, &bb, (u32)sizeof(bb));
            lock_rel();
        }

        /* Verify CP ring has drained to 0 AND CPU 0 draining flag (+0xB4) == 0 via read-only DMA */
        u32 cp_ring_cnt = 1u;
        u32 cp_draining = 1u;
        (void)read_cp_u32(PRECAP_CTRL_VA + 0x34u, &cp_ring_cnt);
        (void)read_cp_u32(PRECAP_CTRL_VA + 0xB4u, &cp_draining);

        int quiet_ok = (g_r_ev8_seen && t_now >= g_r_ev8_ns &&
                        (t_now - g_r_ev8_ns) >= (u64)AP_CANCEL_QUIET_MS * 1000000ull);
        int all_done = (g_r_ev2_seen && g_r_ev8_seen && cp_ring_cnt == 0u && cp_draining == 0u &&
                        (!g_r_ev8_swallowed || g_r_bb_out_sent) && quiet_ok);
        int empty_cancel = (g_r_ev7_seen == 0u && g_r_held_ev6 == 0 && g_r_held_ev1 == 0 &&
                            !g_r_ev2_seen && !g_r_ev8_seen &&
                            cp_ring_cnt == 0u && cp_draining == 0u);
        /* V1.67: If user full-presses S2 while waiting out an empty cancel round (0 frames ever
         * entered AP or CP), IMMEDIATELY abort the 550 ms wait and restore CP_CMD_BYPASS + stock
         * SSR hooks so a native physical S2 burst (gid < 0x80000000) is NEVER hijacked by CANCEL! */
        int s2_empty_yield = (s2 && empty_cancel) ? 1 : 0;
        /* V1.69: On power-off / suspend / USB replug during an empty cancel, exit immediately instead of 550 ms wait */
        int pwr_usb_exit = (rd_prop_u32(PROP_POWER_OFF_RVA) != 0u ||
                            rd_prop_u32(PROP_SUSPENDING_RVA) != 0u ||
                            ((rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 0u) != 0u ||
                              rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 1u) != 0u) &&
                             g_usb_seen_unplugged)) ? 1 : 0;
        int cp_silent = (empty_cancel && is_stock_capture_idle() &&
                         (pwr_usb_exit ||
                          (t_now >= g_r_stop_ns &&
                           (t_now - g_r_stop_ns) >= (u64)AP_CP_SILENT_CANCEL_MS * 1000000ull)));
        int hard_tmo = (t_now >= g_r_stop_ns && (t_now - g_r_stop_ns) > (u64)AP_CANCEL_TMO_MS * 1000000ull);
        int tmo = (!all_done && (s2_empty_yield || cp_silent || hard_tmo));
        if (all_done || tmo) {
            /* V1.64: Only treat clean cp_silent (0 frames ever entered AP or CP AND stock capture is
             * 100% idle for >=550 ms) as clean_end — never switching CP to BYPASS while frame 0 is still exposing! */
            int clean_end = (all_done || (cp_silent && !hard_tmo)) ? 1 : 0;
            int seamless_rearm = (clean_end && g_r_pending_s1 && s1 && !s2 && g_enabled) ? 1 : 0;
            int direct_idle = (clean_end && !s2 && (g_r_pending_s1_low || !s1)) ? 1 : 0;
            u64 pend_ts = g_r_pending_s1_ts;
            if (!all_done) {
                u32 c203_det = s2_empty_yield ? (0x20000u | (g_r_start_retries & 0xffffu))
                             : (cp_silent ? (0x10000u | (g_r_start_retries & 0xffffu)) : cp_ring_cnt);
                log_err(203u, (i64)c203_det);
            }
            set_audio_mute_unlocked(0, 0u);
            lock_acq();
            queue_free_locked(g_r_held_ev6); g_r_held_ev6 = 0;
            queue_free_locked(g_r_held_ev1); g_r_held_ev1 = 0;
            while (g_ev7_count > 0u) {
                queue_free_locked(g_ev7_ring[g_ev7_head].payload);
                g_ev7_head = (g_ev7_head + 1u) % AP_EV7_RING_CAP;
                --g_ev7_count;
            }
            lock_rel();
            drain_free_q_unlocked();
            finish_round_and_bypass_cp(0u, seamless_rearm, t_now);
            if (seamless_rearm) {
                /* Group 1 is 100% drained & CP back to BYPASS with 0 hooks; user already
                 * re-pressed S1 during drain -> hand off straight to ST_IDLE preserving press timestamp! */
                g_state = ST_IDLE;
                g_s1_hold_active = 1u;
                g_s1_rearm_fast = 1u;
                g_s1_press_ns = pend_ts ? pend_ts : t_now;
                g_s1_clean_ticks = 0u;
            } else if (direct_idle) {
                g_state = ST_IDLE;
            }
        }
        return 0;
    }

    return 0;
}

static int read_key_idx(i32 idx) {
    if (!g_env.key_cache || idx < 0 || (u32)idx >= g_env.key_count) return 0;
    u32 st = load_u32((const void *)(g_env.key_cache + (u64)idx * 0x2cu + 8u));
    return (st == 1u) ? 1 : 0;
}

static int read_first_unassigned_c_key(void) {
    static const u64 rvas[4] = {
        PROP_C1_ASSIGN_RVA, PROP_C2_ASSIGN_RVA, PROP_C3_ASSIGN_RVA, PROP_C4_ASSIGN_RVA
    };
    for (u32 i = 0; i < 4u; ++i) {
        if (g_env.idx_c[i] >= 0 && rd_prop_u32(rvas[i]) == AP_C3_NOT_SET_VAL) {
            return read_key_idx(g_env.idx_c[i]);
        }
    }
    return 0;
}

static int ap_core_init(u64 appfw_base, u64 libobj_base, u32 init_win_ms, int test_mode);

static void *monitor_thread_fn(void *arg) {
    (void)arg;
    if (g_card_mode) {
        /* V1.52 async card-load init: dlopen() already returned in <1 ms!
         * Wait for live-view standby (no USB) before touching CP DMA/UIPC. */
        g_env.appfw_base = g_boot_appfw;
        u32 ready_ticks = 0u;
        for (;;) {
            u32 sm = rd_prop_u32(PROP_SYSTEM_MODE_RVA);
            u32 ee = rd_prop_u32(PROP_EE_STATUS_RVA);
            u32 u0 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 0u);
            u32 u1 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 1u);
            u32 po = rd_prop_u32(PROP_POWER_OFF_RVA);
            if (po == 0u && (sm == 2u || sm == 3u) && ee == 1u && u0 == 0u && u1 == 0u) {
                if (++ready_ticks >= 15u) break; /* 300 ms stable Still or Movie live-view standby */
            } else {
                ready_ticks = 0u;
            }
            sleep_us(20000u);
        }
        if (ap_core_init(g_boot_appfw, g_boot_libobj, PRECAP_DEFAULT_WIN_MS, 0) != 0) {
            flush_log();
            return (void *)0;
        }
    }
    for (;;) {
        int s1 = read_key_idx(g_env.idx_s1);
        int s2 = read_key_idx(g_env.idx_s2);
        int ck = read_first_unassigned_c_key();
        if (step_monitor_once(s1, s2, ck, clock_ns(CLOCK_MONOTONIC))) break;
        sleep_us(AP_POLL_MS * 1000u);
    }
    return (void *)0;
}

static int resolve_infra_keys(void) {
    g_env.idx_s1 = g_env.idx_s2 = -1;
    for (int i = 0; i < 4; ++i) g_env.idx_c[i] = -1;
    if (!g_env.libobj_base) return -1;
    u64 inst = load_u64((const void *)(g_env.libobj_base + LIBOBJ_INFRA_SINGLETON_RVA));
    if (!inst) return -2;
    /* Hardware-proven ILCE-1 4.00 InfraInput singleton layout (M4/precapture_abi.h L948-963):
     *   +0x20: key table ptr (stride 0x30, key code u32 at +0x08)
     *   +0x2c: key count u32
     *   +0x38: key_state_cache ptr (stride 0x2c, pressed state u32==1 at +0x08)
     */
    const u8 *tbl = (const u8 *)load_u64((const void *)(inst + 0x20u));
    u32 cnt = load_u32((const void *)(inst + 0x2cu));
    const volatile u8 *cache = (const volatile u8 *)load_u64((const void *)(inst + 0x38u));
    if (!tbl || !cache || cnt == 0u || cnt > 2048u) return -3;
    g_env.key_cache = cache;
    g_env.key_count = cnt;
    for (u32 i = 0; i < cnt; ++i) {
        u32 code = load_u32(tbl + (u64)i * 0x30u + 8u);
        if (code == KEY_CODE_S1 && g_env.idx_s1 < 0) g_env.idx_s1 = (i32)i;
        else if (code == KEY_CODE_S2 && g_env.idx_s2 < 0) g_env.idx_s2 = (i32)i;
        else if (code == KEY_CODE_C1 && g_env.idx_c[0] < 0) g_env.idx_c[0] = (i32)i;
        else if (code == KEY_CODE_C2 && g_env.idx_c[1] < 0) g_env.idx_c[1] = (i32)i;
        else if (code == KEY_CODE_C3 && g_env.idx_c[2] < 0) g_env.idx_c[2] = (i32)i;
        else if (code == KEY_CODE_C4 && g_env.idx_c[3] < 0) g_env.idx_c[3] = (i32)i;
    }
    return (g_env.idx_s1 >= 0 && g_env.idx_s2 >= 0) ? 0 : -4;
}

static void try_bind_mpr_capid_optional(void) {
    void *sym = dlsym(RTLD_DEFAULT, "_ZN3mpr8capidtbl11AddCapIdTblEPN9DefStruct9LocalTimeE");
    if (!sym) return;
    struct dl_info di;
    memset(&di, 0, sizeof(di));
    if (!dladdr(sym, &di) || !di.base) return;
    u64 base = (u64)di.base;
    if ((u64)sym - base != MPR_ADD_CAP_ID_TBL_RVA) return;
    if (load_u32((const void *)(base + MPR_ADD_CAP_ID_TBL_RVA + 0x00u)) != 0xa9b87bfdu ||
        load_u32((const void *)(base + MPR_ADD_CAP_ID_TBL_RVA + 0x04u)) != 0x52800101u ||
        load_u32((const void *)(base + MPR_ADD_CAP_ID_TBL_RVA + 0x08u)) != 0x910003fdu ||
        load_u32((const void *)(base + MPR_ADD_CAP_ID_TBL_RVA + 0x0cu)) != 0xf9002bfbu) return;
    g_env.mpr_add_cap_id_tbl = (mpr_add_cap_id_tbl_fn)sym;
}

static int ap_core_init(u64 appfw_base, u64 libobj_base, u32 init_win_ms, int test_mode) {
    memset(&g_env, 0, sizeof(g_env));
    g_log_len = 0u;
    g_test_mode = test_mode;
    g_enabled = 1u;
    g_target_win_ms = normalize_win_ms(init_win_ms);
    g_survive_suspend = 1u;
    g_cp_installed = 0u;
    g_cp_mb_unlocked = 0u;
    g_ap_mb_unlocked = 0u;
    g_hooks_active = 0u;
    g_audio_muted = 0u;
    g_audio_orig_sig = 0u;
    g_state = ST_UNARMED;
    g_final_reason = 0u;
    g_usb_seen_unplugged = 0u;
    g_wake_clean_ticks = 0u;
    g_wake_retry_cnt = 0u;
    g_c3_down = 0u; g_c3_long_fired = 0u; g_c3_press_ns = 0ull;
    g_hud_req = 0ull;
    g_hud_got_hooked = 0u; g_hud_hook_checked = 0u;
    g_hud_teardown_sent = 0u; g_hud_teardown_done = 0u;
    g_hud_ui_ticks = 0u; g_hud_constructed = 0u; g_hud_attached = 0u;
    g_hud_visible = 0u; g_hud_drawn_seq = 0u; g_hud_drawn_canvas = 0u;
    g_hud_swaps_rem = 0u; g_hud_root = 0;
    g_hud_evt_wr = 0u; g_hud_evt_rd = 0u;
    g_hud_want_show = 0u; g_hud_mode_idx = hud_mode_from_cfg(1u, g_target_win_ms);
    g_hud_req_seq = 0u; g_hud_hide_at_ns = 0ull;
    g_round_epoch = g_rounds_done = g_total_commits = g_total_cancels = 0u;
    g_total_ev7_seen = g_capid_last_refill = 0u;
    g_s1_rej_logged = g_s1_rej_total = 0u;
    g_wait_neutral_ns = 0ull;
    g_last_round_end_ns = 0ull;
    g_pc_sent = 0u;
    g_pc_ever_sent = 0u;
    g_wd_release_ns = 0ull;
    g_wd_last_stop_ns = 0ull;
    g_wd_stop_cnt = 0u;
    g_cp_fault_latched = 0u;
    g_free_q_cnt = 0u;
    reset_round_locked();

    struct { u32 magic; u32 ver; u32 init_win_ms; u32 test_mode; } bh = {
        LOG_MAGIC, LOG_VERSION, g_target_win_ms, (u32)test_mode
    };
    log_append(REC_BEGIN, &bh, (u32)sizeof(bh));

    if (!appfw_base || !libobj_base) { log_err(101u, 0); return -1; }
    g_env.appfw_base  = appfw_base;
    g_env.libobj_base = libobj_base;

    /* Verify key ILCE-1 4.00 appFw.so instruction fingerprints */
    if (load_u32((const void *)(appfw_base + APPFW_SET_CAP_START_RVA)) != 0xa9be7bfdu ||
        load_u32((const void *)(appfw_base + APPFW_SET_CAP_END_RVA))   != 0xa9be7bfdu ||
        load_u32((const void *)(appfw_base + APPFW_FREE_PAYLOAD_RVA))  != 0xaa0003e1u ||
        load_u32((const void *)(appfw_base + APPFW_BB_OUT_RVA))        != 0xa9be7bfdu) {
        log_err(102u, 0);
        return -2;
    }

    g_env.set_cap_start      = (set_capture_fn)(appfw_base + APPFW_SET_CAP_START_RVA);
    g_env.set_cap_end        = (set_capture_fn)(appfw_base + APPFW_SET_CAP_END_RVA);
    g_env.send_bb_out        = (bb_out_fn)(appfw_base + APPFW_BB_OUT_RVA);
    g_env.next_seq_id        = (next_seq_id_fn)(appfw_base + APPFW_NEXT_SEQ_ID_RVA);
    g_env.get_acquire_id_ptr = (prop_ptr_fn)(appfw_base + APPFW_GET_ACQUIRE_ID_RVA);
    g_env.free_payload       = (free_payload_fn)(appfw_base + APPFW_FREE_PAYLOAD_RVA);
    g_env.find_seq           = (find_seq_fn)(appfw_base + APPFW_FIND_SEQ_RVA);
    g_env.adf_sys_set_path   = (adf_set_path_fn)(appfw_base + APPFW_ADF_SET_PATH_RVA);
    (void)resolve_optional_hud();
    if (!test_mode) try_bind_mpr_capid_optional();

    if (resolve_infra_keys() != 0) { log_err(103u, 0); return -3; }

    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    if (!cp_dma_setup() || !uipc_setup(t0)) { log_err(104u, 0); cp_dma_teardown(); return -4; }

    int irc = cp_engine_install(g_target_win_ms);
    if (irc != 0) {
        log_err(105u, (i64)irc);
        cp_dma_teardown();
        return irc;
    }

    int ap_mb_rc = ap_movie_bird_set_key7(0u);
    if (ap_mb_rc >= 0) g_ap_mb_unlocked = 1u;
    u32 mb_sync_mask = 0u;
    if (g_ap_mb_unlocked && g_cp_mb_unlocked) {
        mb_sync_mask = ap_movie_bird_sync_cp_unlocked();
    }
    {
        u32 det = (((u32)(ap_mb_rc & 0xff)) << 8) | ((mb_sync_mask & 0xfu) << 4) | (g_cp_mb_unlocked ? 1u : 0u);
        lock_acq();
        hud_emit_mon_evt_locked((g_ap_mb_unlocked && g_cp_mb_unlocked) ? HUD_ACT_MOVIE_BIRD_OK : HUD_ACT_MOVIE_BIRD_SKIP,
                                hud_mode_from_cfg(g_enabled, g_target_win_ms), det);
        lock_rel();
    }

    g_state = ST_WAIT_NEUTRAL;
    flush_log();
    write_cp_status_snapshot_unlocked();
    /* Release DMM/mmap immediately so ST_IDLE & power-switch OFF hold 0 CP resources! */
    cp_dma_teardown();
    return 0;
}

static int check_im_elf_and_tmpfs(void) {
    char cmd[32];
    memset(cmd, 0, sizeof(cmd));
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)"/proc/self/cmdline", O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0;
    i64 n = sc6(SYS_read, fd, (i64)cmd, 31, 0, 0, 0);
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (n <= 0) return 0;
    static const char want[] = "/usr/bin/im.elf";
    for (u32 i = 0; i < sizeof(want); ++i) {
        if (cmd[i] != want[i]) return 0;
    }
    i64 dfd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd", O_RDONLY | A64_O_DIR, 0, 0, 0);
    if (dfd < 0) return 0;
    u64 st[16];
    memset(st, 0, sizeof(st));
    i64 sfs = sc6(SYS_fstatfs, dfd, (i64)st, 0, 0, 0, 0);
    sc6(SYS_close, dfd, 0, 0, 0, 0, 0);
    return (sfs == 0 && st[0] == 0x01021994ull) ? 1 : 0;
}

__attribute__((constructor))
static void a1_cp_precap_resident_entry(void) {
    if (!check_im_elf_and_tmpfs()) return;
    void *s_app = dlsym(RTLD_DEFAULT, "Application_System_Init");
    void *s_obj = dlsym(RTLD_DEFAULT, "_ZN10InfraInput11GetInstanceEv");
    struct dl_info d1, d2;
    memset(&d1, 0, sizeof(d1));
    memset(&d2, 0, sizeof(d2));
    if (!s_app || !s_obj || !dladdr(s_app, &d1) || !dladdr(s_obj, &d2) || !d1.base || !d2.base) return;
    if ((u64)s_app - (u64)d1.base != APPFW_ANCHOR_RVA) return;

    /* Detect card-loaded mode via volatile RAM marker created by /usr/tool/libefence.so */
    i64 cfd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-cardload.flag", O_RDONLY, 0, 0, 0);
    if (cfd >= 0) {
        sc6(SYS_close, cfd, 0, 0, 0, 0, 0);
        g_card_mode = 1u;
    } else {
        g_card_mode = 0u;
    }

    pthread_create_fn pc = (pthread_create_fn)dlsym(RTLD_DEFAULT, "pthread_create");
    pthread_detach_fn pd = (pthread_detach_fn)dlsym(RTLD_DEFAULT, "pthread_detach");
    if (!pc) return;

    if (g_card_mode) {
        /* Async card-load init: return from dlopen() in <1 ms (never hold _dl_load_lock during DMA!) */
        g_boot_appfw  = (u64)d1.base;
        g_boot_libobj = (u64)d2.base;
        u64 tid = 0;
        if (pc(&tid, (const void *)0, monitor_thread_fn, (void *)0) == 0 && pd) {
            pd(tid);
        }
        return;
    }

    /* USB / APK synchronous init (100% identical to V1.51) */
    if (ap_core_init((u64)d1.base, (u64)d2.base, PRECAP_DEFAULT_WIN_MS, 0) != 0) {
        flush_log();
        return;
    }
    u64 tid = 0;
    if (pc(&tid, (const void *)0, monitor_thread_fn, (void *)0) != 0) {
        finalize_and_uninstall(TERM_ERROR);
        return;
    }
    if (pd) pd(tid);
}

/* Exported deterministic ARM64<->ARM32 Unicorn co-simulation entrypoints */
__attribute__((visibility("default")))
void precap_test_set_card_mode(u32 v) { g_card_mode = v ? 1u : 0u; }
__attribute__((visibility("default")))
int precap_test_install(u64 appfw_base, u64 libobj_base, u32 init_win_ms) {
    return ap_core_init(appfw_base, libobj_base, init_win_ms, 1);
}
__attribute__((visibility("default")))
int precap_test_step(int s1, int s2, int c_key, u64 t_now) {
    return step_monitor_once(s1, s2, c_key, t_now);
}
__attribute__((visibility("default")))
void precap_test_shutdown(void) {
    finalize_and_uninstall(TERM_MANUAL_EXIT);
}
__attribute__((visibility("default")))
u32 precap_test_get_state(void) { return g_state; }
__attribute__((visibility("default")))
u32 precap_test_get_target_k(void) { return g_target_win_ms; }
__attribute__((visibility("default")))
u32 precap_test_get_target_win_ms(void) { return g_target_win_ms; }
__attribute__((visibility("default")))
u32 precap_test_get_rounds(void) { return g_rounds_done; }
__attribute__((visibility("default")))
u32 precap_test_get_hooks(void) { return g_hooks_active; }
__attribute__((visibility("default")))
const u8 *precap_test_get_log(void) { return g_log; }
__attribute__((visibility("default")))
u32 precap_test_get_log_len(void) { return g_log_len; }
__attribute__((visibility("default")))
u32 precap_test_get_spin(void) { return g_spin; }
__attribute__((visibility("default")))
const volatile u32 *precap_test_spin_ptr(void) { return &g_spin; }
__attribute__((visibility("default")))
u32 precap_test_get_ev7_count(void) { return g_ev7_count; }
__attribute__((visibility("default")))
u32 precap_test_get_cp_installed(void) { return g_cp_installed; }
__attribute__((visibility("default")))
u32 precap_test_get_hud_got_hooked(void) { return __atomic_load_n(&g_hud_got_hooked, __ATOMIC_ACQUIRE); }
__attribute__((visibility("default")))
u32 precap_test_get_hud_visible(void) { return g_hud_visible; }
__attribute__((visibility("default")))
u32 precap_test_get_hud_constructed(void) { return g_hud_constructed; }
__attribute__((visibility("default")))
void precap_test_hud_draw_tick(void *gfx_engine) {
    obj_draw_fb_fn fn = (obj_draw_fb_fn)(void *)__atomic_load_n(
        (u64 *)(g_env.appfw_base + APPFW_GOT_DRAW_FB_RVA), __ATOMIC_ACQUIRE);
    if (fn) fn(gfx_engine);
}

/* =========================================================================
 * MODE 2: PURE READ-ONLY STATUS DUMP (a1-cp-precap-status.so)
 * ========================================================================= */
#elif PRECAP_AP_MODE == 2

__attribute__((constructor))
static void a1_cp_precap_status(void) {
    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    u64 real0 = clock_ns(CLOCK_REALTIME);
    (void)cp_dma_setup();
    capture_cp_status_snapshot_unlocked(t0, real0);
    cp_dma_teardown();
    write_file_all("/tmp_wbshd/a1-cp-precap-status.bin", g_status_buf, (u32)sizeof(g_status_buf));
}

/* =========================================================================
 * MODE 3: STANDALONE REVERSE-ORDER UNINSTALL (a1-cp-precap-uninstall.so)
 * ========================================================================= */
#elif PRECAP_AP_MODE == 3

static u8  g_out[2048];
static u32 g_len = 0;

static void out_bytes(const char *p, u32 n) {
    if (g_len >= sizeof(g_out)) return;
    u32 rem = (u32)sizeof(g_out) - g_len;
    if (n > rem) n = rem;
    for (u32 i = 0; i < n; ++i) g_out[g_len++] = (u8)p[i];
}
static void out_str(const char *s) {
    u32 n = 0; while (s[n]) ++n; out_bytes(s, n);
}
static void out_u64(u64 v) {
    char tmp[24]; u32 n = 0;
    if (v == 0u) { out_bytes("0", 1); return; }
    while (v > 0u && n < sizeof(tmp)) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) out_bytes(&tmp[--n], 1);
}
static void out_i32(i32 v) {
    if (v < 0) { out_bytes("-", 1); out_u64((u64)(-(i64)v)); } else out_u64((u64)v);
}

__attribute__((constructor))
static void a1_cp_precap_uninstall(void) {
    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    out_str("A1-4.00-CP-PRECAP-UNINSTALL v1 (reverse-order clean restore to stock RAM)\n");

    if (!cp_dma_setup()) {
        out_str("VERDICT=ERR_CP_DMA_SETUP\nSTATUS=ERR_CP_DMA_SETUP\n");
        goto done;
    }
    u32 l2_ro = 0, s2 = 0, s3 = 0;
    int vrc = verify_cp_identity_and_stage1(&l2_ro, &s2, &s3);
    out_str("stage1_check rc="); out_i32(vrc); out_str("\n");
    if (vrc != 0) {
        out_str("VERDICT=REFUSED_STAGE1_NOT_LIVE\nSTATUS=ERR_STAGE1_NOT_LIVE\n");
        goto done;
    }
    if (!uipc_setup(t0)) {
        out_str("VERDICT=ERR_NO_OSAL_UIPC_SYMS\nSTATUS=ERR_NO_OSAL_UIPC_SYMS\n");
        goto done;
    }
    u32 ping_res = 99u;
    int prc = uipc_send_v4(0x00F41F40u, 0, 0u, &ping_res);
    out_str("uipc_ping rc="); out_i32(prc); out_str(" cp_res="); out_u64(ping_res); out_str("\n");
    if (prc != 0 || ping_res != 7u) {
        out_str("VERDICT=ERR_UIPC_PING_FAILED\nSTATUS=ERR_UIPC_PING_FAILED\n");
        goto done;
    }

    u32 any_h = 0, c_nz = 99u, d_nz = 99u;
    int urc = cp_engine_uninstall(&any_h, &c_nz, &d_nz);
    out_str("uninstall rc="); out_i32(urc);
    out_str(" any_hook="); out_u64(any_h);
    out_str(" code_nz="); out_u64(c_nz);
    out_str(" data_nz="); out_u64(d_nz); out_str("\n");
    if (urc != 0) {
        out_str("VERDICT=ERR_UNINSTALL\nSTATUS=ERR_UNINSTALL\n");
        goto done;
    }
    out_str("VERDICT=CP_PRECAP_UNINSTALLED_STOCK\nSTATUS=OK elapsed_us=");
    out_u64((clock_ns(CLOCK_MONOTONIC) - t0) / 1000ull); out_str("\n");

done:
    cp_dma_teardown();
    write_file_all("/tmp_wbshd/a1-cp-precap-uninstall.bin", g_out, g_len);
}
#endif
