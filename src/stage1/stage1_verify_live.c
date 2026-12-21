/* ILCE-1 (gen-1) 4.00 Stage 1 Post-Cold-Boot Verification Probe (v1)
 *
 * Compile modes:
 *   -DSTAGE1_VERIFY_UIPC=0 -> build/a1-stage1-verify-ro.so
 *       100% pure read-only (DMM+mmap+sen_dma_transfer(0) + /dev/nflasha5 O_RDONLY).
 *       Verifies WBI2 header, 4 CP identity pages, live MMU L2 PTE of 0x00f41000
 *       (0x00f4163e = XN=0 vs 0x00f4163f = XN=1), 0x0041f000 (hook), 0x00f41000 (handler).
 *
 *   -DSTAGE1_VERIFY_UIPC=1 -> build/a1-stage1-verify-uipc.so
 *       First runs ALL verify-ro checks and refuses to send any UIPC message unless
 *       Stage 1 base (L2=0x00f4163e + S2 + S3) is verified live.
 *       Then runs a 5-probe RAM-only UIPC v4 smoke test on route 0x90030001:
 *         P1: 20B size=0 v4 probe -> expects magic='PTCH', result=7 (PATCH_BAD_WIDTH)
 *         P2: v4 write 16B test pattern to RX smoke scratch 0x00f41f40 -> result=0 + DMA readback match
 *         P3: v4 restore 16B zeros to 0x00f41f40 -> result=0 + DMA readback all-zero
 *         P4: negative test targeting SELF_START 0x00f41b64 -> expects result=3 (PATCH_BAD_TARGET)
 *         P5: negative test targeting unmapped guard 0x010c0000 -> expects result=3 (PATCH_BAD_TARGET)
 *       ZERO Sony instructions touched; ZERO NOR writes!
 */
#include "build/sector_blobs.h"

#ifndef STAGE1_VERIFY_UIPC
#define STAGE1_VERIFY_UIPC 0
#endif

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int i32;
typedef unsigned long u64;
typedef long i64;

enum {
    SYS_openat     = 56,
    SYS_close      = 57,
    SYS_read       = 63,
    SYS_write      = 64,
    SYS_nanosleep  = 101,
    SYS_clock_get  = 113,
    SYS_munmap     = 215,
    SYS_mmap       = 222,
    AT_FDCWD       = -100,
    O_RDONLY       = 0,
    O_WRONLY       = 1,
    O_CREAT        = 0100,
    O_TRUNC        = 01000,
    A64_O_RDWR_SYNC = 0x101002,
};

extern void *dlsym(void *handle, const char *symbol);
#define RTLD_DEFAULT ((void *)0)

typedef u64  (*dmm_alloc_fn)(u32 size, u32 *out_handle);
typedef void (*dmm_free_fn)(u32 handle);
typedef u32  (*sen_dma_fn)(u32 dir, u64 cp_addr, u64 ap_phys, u32 size);

#if STAGE1_VERIFY_UIPC
typedef i32  (*osal_valloc_fn)(u32 route, void **out_msg, u32 size, i32 timeout);
typedef void (*osal_set_src_fn)(void *msg, u32 src);
typedef i32  (*osal_snd_fn)(u32 route, void *msg);
typedef i32  (*osal_free_fn)(u32 route, void *msg);
#endif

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

static u8  g_out[4096];
static u32 g_len = 0;
static u8  g_page[4096] __attribute__((aligned(64)));

static dmm_alloc_fn g_alloc = 0;
static dmm_free_fn  g_free  = 0;
static sen_dma_fn   g_dma   = 0;
static u64 g_phys = 0, g_map_base = 0, g_map_len = 0, g_mapped = 0;
static u32 g_handle = 0;

static void out_bytes(const char *p, u32 n) {
    if (g_len >= sizeof(g_out)) return;
    u32 rem = (u32)sizeof(g_out) - g_len;
    if (n > rem) n = rem;
    for (u32 i = 0; i < n; ++i) g_out[g_len++] = (u8)p[i];
}

static void out_str(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    out_bytes(s, n);
}

static void out_hex(u64 v, u32 nibbles) {
    static const char hx[] = "0123456789abcdef";
    char tmp[16];
    for (u32 i = 0; i < nibbles; ++i) tmp[nibbles - 1u - i] = hx[(v >> (i * 4u)) & 0xfu];
    out_bytes(tmp, nibbles);
}

static void out_u64(u64 v) {
    char tmp[24];
    u32 n = 0;
    if (v == 0u) { out_bytes("0", 1); return; }
    while (v > 0u && n < sizeof(tmp)) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u) out_bytes(&tmp[--n], 1);
}

static u64 fnv1a_64(const u8 *b, u32 n) {
    u64 h = 14695981039346656037ull;
    for (u32 i = 0; i < n; ++i) {
        h ^= (u64)b[i];
        h *= 1099511628211ull;
    }
    return h;
}

static u32 load_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 now_ns(void) {
    u64 ts[2] = {0, 0};
    sc6(SYS_clock_get, 1, (i64)ts, 0, 0, 0, 0);
    return ts[0] * 1000000000ull + ts[1];
}

static int cp_setup(void) {
    g_alloc = (dmm_alloc_fn)dlsym(RTLD_DEFAULT, "_Z9dmm_allocjPj");
    g_free  = (dmm_free_fn)dlsym(RTLD_DEFAULT, "_Z8dmm_freej");
    g_dma   = (sen_dma_fn)dlsym(RTLD_DEFAULT, "sen_dma_transfer");
    if (!g_alloc || !g_free || !g_dma) {
        out_str("VERDICT=INDETERMINATE_NO_SEN_DMA\nSTATUS=ERR_NO_SEN_DMA\n");
        return 0;
    }
    g_handle = 0;
    g_phys = g_alloc(4096u, &g_handle);
    if (!g_phys || (g_phys & 63ull) || g_phys < 0x400000000ull || g_phys + 4096ull > 0x500000000ull) {
        out_str("VERDICT=INDETERMINATE_DMM_ALLOC_ERR\nSTATUS=ERR_DMM_ALLOC phys=0x");
        out_hex(g_phys, 12);
        out_str("\n");
        return 0;
    }
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)"/dev/mem", A64_O_RDWR_SYNC, 0, 0, 0);
    if (fd < 0) {
        out_str("VERDICT=INDETERMINATE_DEVMEM_ERR\nSTATUS=ERR_DEVMEM\n");
        return 0;
    }
    u64 lead = g_phys & 4095ull;
    g_map_len = (lead + 4096ull + 4095ull) & ~4095ull;
    i64 m = sc6(SYS_mmap, 0, (i64)g_map_len, 3, 1, fd, (i64)(g_phys - lead));
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (m < 0 || ((u64)m & 4095ull)) {
        out_str("VERDICT=INDETERMINATE_MMAP_ERR\nSTATUS=ERR_MMAP\n");
        return 0;
    }
    g_map_base = (u64)m;
    g_mapped = g_map_base + lead;
    return 1;
}

static void cp_teardown(void) {
    if (g_map_base && g_map_len) {
        sc6(SYS_munmap, (i64)g_map_base, (i64)g_map_len, 0, 0, 0, 0);
        g_map_base = 0;
        g_mapped = 0;
        g_map_len = 0;
    }
    if (g_free && g_handle) {
        g_free(g_handle);
        g_handle = 0;
    }
}

/* Strictly read-only 64-byte aligned CP DMA read (identical to proven cp_ro_survey.c). */
static int read_cp_ro(u32 cp_va, u8 *dst, u32 count) {
    if (!g_mapped || !g_dma || !count || count > 4096u) return 0;
    u32 aligned_va = cp_va & ~63u;
    u32 lead = cp_va - aligned_va;
    u32 aligned_len = (lead + count + 63u) & ~63u;
    if (aligned_len > 4096u) return 0;
    volatile u8 *p = (volatile u8 *)g_mapped;
    for (u32 i = 0; i < aligned_len; ++i) p[i] = 0xeeu;
    u32 rc = g_dma(0u, (u64)aligned_va, g_phys, aligned_len);
    if (rc != 0u) return 0;
    for (u32 i = 0; i < count; ++i) dst[i] = p[lead + i];
    return 1;
}

#if STAGE1_VERIFY_UIPC
static void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static void sleep_us(u32 us) {
    u64 ts[2];
    ts[0] = us / 1000000u;
    ts[1] = (u64)(us % 1000000u) * 1000ull;
    sc6(SYS_nanosleep, (i64)ts, 0, 0, 0, 0, 0);
}

static int uipc_send_v4_and_wait(
    osal_valloc_fn fn_valloc, osal_set_src_fn fn_set_src,
    osal_snd_fn fn_snd, osal_free_fn fn_free,
    u32 seq, u32 dst_va, const u8 *data, u32 size, u32 *out_res
) {
    const u32 ROUTE = 0x90030001u;
    u32 msg_len = (size == 0u) ? 20u : (8u + 6u + size);
    void *msg = 0;
    if (fn_valloc(ROUTE, &msg, msg_len, 1000) != 0 || !msg) return -1;
    if (fn_set_src) fn_set_src(msg, ROUTE);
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
    if (fn_snd(ROUTE, msg) != 0) {
        fn_free(ROUTE, msg);
        return -2;
    }
    u8 st[16];
    for (u32 iter = 0; iter < 500u; ++iter) {
        sleep_us(iter < 25u ? 200u : 1000u);
        if (read_cp_ro(0x00f41f00u, st, 16u)) {
            if (load_le32(st) == 0x50544348u && load_le32(st + 4) == seq) {
                *out_res = load_le32(st + 8);
                return 0;
            }
        }
    }
    return -3;
}
#endif

__attribute__((constructor))
static void a1_stage1_verify_live(void) {
    u64 t0 = now_ns();
#if STAGE1_VERIFY_UIPC
    out_str("A1-4.00-STAGE1-VERIFY-UIPC v1 (RO verify + 5-probe RAM-only UIPC v4 smoke test)\n");
#else
    out_str("A1-4.00-STAGE1-VERIFY-RO v1 (pure read-only DMM+mmap CP DMA + live MMU XN=0 check)\n");
#endif

    /* 1. Strictly read /dev/nflasha5 first 16 B */
    u8 wbi[16];
    for (u32 i = 0; i < 16u; ++i) wbi[i] = 0;
    i64 wfd = sc6(SYS_openat, AT_FDCWD, (i64)"/dev/nflasha5", O_RDONLY, 0, 0, 0);
    i64 wr = -1;
    if (wfd >= 0) {
        wr = sc6(SYS_read, wfd, (i64)wbi, 16, 0, 0, 0);
        sc6(SYS_close, wfd, 0, 0, 0, 0, 0);
    }
    out_str("nflasha5_hdr16_rc=");
    if (wr < 0) { out_str("-"); out_u64((u64)(-wr)); } else out_u64((u64)wr);
    out_str(" hex=");
    for (u32 i = 0; i < 16u; ++i) out_hex(wbi[i], 2);
    out_str("\n");
    if (wr != 16) {
        out_str("VERDICT=INDETERMINATE_NFLASHA5_READ_FAILED\nSTATUS=ERR_NFLASHA5_READ\n");
        goto done;
    }
    int wbi_all_zero = 1;
    for (u32 i = 0; i < 16u; ++i) if (wbi[i] != 0u) { wbi_all_zero = 0; break; }
    out_str("wbi2_hdr16_all_zero="); out_str(wbi_all_zero ? "1\n" : "0\n");

    /* 2. Setup DMM+mmap read-only DMA */
    if (!cp_setup()) goto done;

    /* 3. Verify 4 CP .text identity pages */
    static const u32 id_addrs[4] = { 0x00128000u, 0x00256000u, 0x00348000u, 0x00897000u };
    static const u64 id_hashes[4] = {
        STAGE1_ID_FNV0, STAGE1_ID_FNV1, STAGE1_ID_FNV2, STAGE1_ID_FNV3
    };
    for (u32 i = 0; i < 4u; ++i) {
        int ok = read_cp_ro(id_addrs[i], g_page, 4096u);
        u64 h = fnv1a_64(g_page, 4096u);
        if (!ok || h != id_hashes[i]) {
            out_str("VERDICT=INDETERMINATE_CP_IDENTITY_MISMATCH\nSTATUS=ERR_CP_IDENTITY_MISMATCH page=");
            out_u64(i); out_str(" ok="); out_u64((u64)ok); out_str(" got=0x"); out_hex(h, 16); out_str("\n");
            goto done;
        }
    }
    out_str("cp_identity_4pages=OK\n");

    /* 4. Read live CP MMU L2 PTE for 0x00f41000 via l1_ptr @ 0x00108f1c */
    u8 tmp4[4];
    if (!read_cp_ro(0x00108f1cu, tmp4, 4u)) {
        out_str("VERDICT=INDETERMINATE_DMA_MMU_ERR\nSTATUS=ERR_DMA_L1_PTR\n");
        goto done;
    }
    u32 l1_base = load_le32(tmp4);
    u32 l1_e = 0, l2_e = 0;
    if (l1_base < 0x00108000u || l1_base >= 0x02000000u || (l1_base & 0x3fffu) ||
        !read_cp_ro(l1_base + (0x00fu * 4u), tmp4, 4u)) {
        out_str("VERDICT=INDETERMINATE_DMA_MMU_ERR\nSTATUS=ERR_DMA_L1_ENT\n");
        goto done;
    }
    l1_e = load_le32(tmp4);
    if ((l1_e & 3u) != 1u || !read_cp_ro((l1_e & ~0x3ffu) + (0x41u * 4u), tmp4, 4u)) {
        out_str("VERDICT=INDETERMINATE_DMA_MMU_ERR\nSTATUS=ERR_DMA_L2_ENT\n");
        goto done;
    }
    l2_e = load_le32(tmp4);
    out_str("mmu_l1_base=0x"); out_hex(l1_base, 8);
    out_str(" l1_0f=0x"); out_hex(l1_e, 8);
    out_str(" l2_00f41000=0x"); out_hex(l2_e, 8); out_str("\n");

    /* 5. Read live S2 (0x0041f000) & S3 (0x00f41000) */
    if (!read_cp_ro(0x0041f000u, g_page, 4096u)) {
        out_str("VERDICT=INDETERMINATE_DMA_S2_ERR\nSTATUS=ERR_DMA_S2\n");
        goto done;
    }
    u64 s2_fnv = fnv1a_64(g_page, 4096u);
    u32 hook_u32 = load_le32(g_page + 0x0000u);

    if (!read_cp_ro(0x00f41000u, g_page, 4096u)) {
        out_str("VERDICT=INDETERMINATE_DMA_S3_ERR\nSTATUS=ERR_DMA_S3\n");
        goto done;
    }
    /* Compute FNV-1a over code region [0..0x0F00) so STATUS_VA at 0x0F00..0x0F0F does not perturb code hash */
    u64 s3_code_fnv = fnv1a_64(g_page, 0x0F00u);
    u32 s3_entry_u32 = load_le32(g_page + 0x0B64u);

    out_str("s2_0041f000_u32=0x"); out_hex(hook_u32, 8);
    out_str(" s2_fnv64=0x"); out_hex(s2_fnv, 16); out_str("\n");
    out_str("s3_00f41b64_u32=0x"); out_hex(s3_entry_u32, 8);
    out_str(" s3_code_fnv64=0x"); out_hex(s3_code_fnv, 16); out_str("\n");

    int is_stage1 = (l2_e == 0x00f4163eu && s2_fnv == STAGE1_S2_PATCH_FNV64 && s3_code_fnv == STAGE1_S3_PATCH_CODE_FNV64);

#if !STAGE1_VERIFY_UIPC
    int is_stock  = (l2_e == 0x00f4163fu && s2_fnv == STAGE1_S2_STOCK_FNV64 && s3_code_fnv == STAGE1_S3_STOCK_CODE_FNV64);
    if (is_stage1) {
        if (wbi_all_zero) {
            out_str("VERDICT=STAGE1_BASE_LOADED_RO_WBI2_ZERO\nSTATUS=OK elapsed_us=");
        } else {
            out_str("VERDICT=STAGE1_BASE_LOADED_RO_WBI2_NONZERO\nSTATUS=WARN_WBI2_NONZERO elapsed_us=");
        }
        out_u64((now_ns() - t0) / 1000ull); out_str("\n");
    } else if (is_stock) {
        if (wbi_all_zero) {
            out_str("VERDICT=STOCK_CPAPP_PRESENT_WBI2_ZERO\nSTATUS=OK elapsed_us=");
        } else {
            out_str("VERDICT=STOCK_CPAPP_PRESENT_WBI2_NONZERO\nSTATUS=OK_WBI2_NONZERO elapsed_us=");
        }
        out_u64((now_ns() - t0) / 1000ull); out_str("\n");
    } else {
        out_str("VERDICT=UNEXPECTED_CONTENT\nSTATUS=ERR_UNEXPECTED_CONTENT elapsed_us=");
        out_u64((now_ns() - t0) / 1000ull); out_str("\n");
    }
#else
    if (!is_stage1) {
        out_str("VERDICT=REFUSED_STAGE1_NOT_LOADED\nSTATUS=ERR_STAGE1_NOT_LOADED elapsed_us=");
        out_u64((now_ns() - t0) / 1000ull); out_str("\n");
        goto done;
    }

    /* 6. Live RAM-only UIPC v4 5-probe smoke test (zero Sony code touched) */
    osal_valloc_fn  fn_valloc  = (osal_valloc_fn)dlsym(RTLD_DEFAULT, "osal_valloc_msg_wait");
    osal_set_src_fn fn_set_src = (osal_set_src_fn)dlsym(RTLD_DEFAULT, "osal_set_msg_src");
    osal_snd_fn     fn_snd     = (osal_snd_fn)dlsym(RTLD_DEFAULT, "osal_snd_msg");
    osal_free_fn    fn_free    = (osal_free_fn)dlsym(RTLD_DEFAULT, "osal_free_msg");
    if (!fn_valloc || !fn_snd || !fn_free) {
        out_str("VERDICT=ERR_NO_OSAL_UIPC_SYMS\nSTATUS=ERR_NO_OSAL_UIPC_SYMS\n");
        goto done;
    }

    /* Use monotonic-derived non-zero base seq so repeated runs never collide with cached STATUS_VA */
    u32 base_seq = (u32)((t0 >> 8) & 0x00ffff00u) | 0xA1000000u;
    u32 res = 99u;
    int rc;

    /* Probe 1: 20B size=0 v4 instant ping (expects result=7 PATCH_BAD_WIDTH) */
    rc = uipc_send_v4_and_wait(fn_valloc, fn_set_src, fn_snd, fn_free, base_seq + 1u, 0x00f41f40u, 0, 0u, &res);
    out_str("probe1_ping rc="); if (rc < 0) { out_str("-"); out_u64((u64)(-rc)); } else out_u64((u64)rc);
    out_str(" cp_res="); out_u64(res); out_str("\n");
    if (rc != 0 || res != 7u) {
        out_str("VERDICT=UIPC_PROBE1_PING_FAILED\nSTATUS=ERR_UIPC_PROBE1\n");
        goto done;
    }

    /* Probe 2: Write 16B pattern to dedicated RX smoke scratch 0x00f41f40 */
    static const u8 pat16[16] = {
        0xA1, 0x04, 0x00, 0x55, 0x11, 0x22, 0x33, 0x44,
        0xDE, 0xAD, 0xBE, 0xEF, 0x31, 0x41, 0x59, 0x26
    };
    u8 rb16[16];
    rc = uipc_send_v4_and_wait(fn_valloc, fn_set_src, fn_snd, fn_free, base_seq + 2u, 0x00f41f40u, pat16, 16u, &res);
    int rb_ok = (rc == 0 && res == 0u && read_cp_ro(0x00f41f40u, rb16, 16u));
    int pat_match = rb_ok;
    if (pat_match) for (u32 i = 0; i < 16u; ++i) if (rb16[i] != pat16[i]) { pat_match = 0; break; }
    out_str("probe2_write16 rc="); if (rc < 0) { out_str("-"); out_u64((u64)(-rc)); } else out_u64((u64)rc);
    out_str(" cp_res="); out_u64(res); out_str(" match="); out_u64((u64)pat_match); out_str("\n");
    if (!pat_match) {
        out_str("VERDICT=UIPC_PROBE2_WRITE_FAILED\nSTATUS=ERR_UIPC_PROBE2\n");
        goto done;
    }

    /* Probe 3: Restore 16B zeros to 0x00f41f40 */
    static const u8 zero16[16] = {0};
    rc = uipc_send_v4_and_wait(fn_valloc, fn_set_src, fn_snd, fn_free, base_seq + 3u, 0x00f41f40u, zero16, 16u, &res);
    rb_ok = (rc == 0 && res == 0u && read_cp_ro(0x00f41f40u, rb16, 16u));
    int zero_match = rb_ok;
    if (zero_match) for (u32 i = 0; i < 16u; ++i) if (rb16[i] != 0u) { zero_match = 0; break; }
    out_str("probe3_restore0 rc="); if (rc < 0) { out_str("-"); out_u64((u64)(-rc)); } else out_u64((u64)rc);
    out_str(" cp_res="); out_u64(res); out_str(" match="); out_u64((u64)zero_match); out_str("\n");
    if (!zero_match) {
        out_str("VERDICT=UIPC_PROBE3_RESTORE_FAILED\nSTATUS=ERR_UIPC_PROBE3\n");
        goto done;
    }

    /* Probe 4: Negative self-protection test (0x00f41b64 -> expects result=3 PATCH_BAD_TARGET) */
    rc = uipc_send_v4_and_wait(fn_valloc, fn_set_src, fn_snd, fn_free, base_seq + 4u, 0x00f41b64u, pat16, 4u, &res);
    out_str("probe4_self_guard rc="); if (rc < 0) { out_str("-"); out_u64((u64)(-rc)); } else out_u64((u64)rc);
    out_str(" cp_res="); out_u64(res); out_str("\n");
    if (rc != 0 || res != 3u) {
        out_str("VERDICT=UIPC_PROBE4_SELF_GUARD_FAILED\nSTATUS=ERR_UIPC_PROBE4\n");
        goto done;
    }

    /* Probe 5: Negative unmapped guard-page test (0x010c0000 -> expects result=3 PATCH_BAD_TARGET) */
    rc = uipc_send_v4_and_wait(fn_valloc, fn_set_src, fn_snd, fn_free, base_seq + 5u, 0x010c0000u, pat16, 4u, &res);
    out_str("probe5_mmuguard rc="); if (rc < 0) { out_str("-"); out_u64((u64)(-rc)); } else out_u64((u64)rc);
    out_str(" cp_res="); out_u64(res); out_str("\n");
    if (rc != 0 || res != 3u) {
        out_str("VERDICT=UIPC_PROBE5_MMUGUARD_FAILED\nSTATUS=ERR_UIPC_PROBE5\n");
        goto done;
    }

    out_str("VERDICT=STAGE1_UIPC_V4_LIVE_OK\nSTATUS=OK elapsed_us=");
    out_u64((now_ns() - t0) / 1000ull); out_str("\n");
#endif

done:
    cp_teardown();
    {
#if STAGE1_VERIFY_UIPC
        const char *rpath = "/tmp_wbshd/a1-stage1-verify-uipc.bin";
#else
        const char *rpath = "/tmp_wbshd/a1-stage1-verify-ro.bin";
#endif
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)rpath,
                     O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0);
        if (fd >= 0) {
            u32 off = 0;
            while (off < g_len) {
                i64 w = sc6(SYS_write, fd, (i64)(g_out + off), (i64)(g_len - off), 0, 0, 0);
                if (w <= 0) break;
                off += (u32)w;
            }
            sc6(SYS_close, fd, 0, 0, 0, 0, 0);
        }
    }
}
