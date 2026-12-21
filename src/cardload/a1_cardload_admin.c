/*
 * ILCE-1 (gen-1) 4.00 Card-Loader Step 3 / Step 4 / Status / Uninstall Admin Modules
 *
 * Pure AArch64 freestanding syscalls (0 libc, 0 RWX, DT_FLAGS_1=0x1 non-NODELETE so
 * libJiritsu.so unloads cleanly after each admin run without needing battery pulls).
 *
 * Compile-time ADMIN_MODE:
 *   1 = STATUS      : Pure read-only audit of /usr/tool/libefence.so, /setting/mode/{dmode,preload},
 *                     /tmp_wbshd/a1cardload.log, /tmp_wbshd/a1-cardload.flag, /proc/mounts (/usr).
 *   2 = STEP3_PLACE : Zero-effect pre-flight! Refuses if /setting/mode/{dmode,preload} exist or
 *                     a foreign /usr/tool/libefence.so exists. Remounts /usr rw (preserving stock
 *                     sync,noatime,nodiratime), writes /usr/tool/.libefence.tmp (0755), fsync,
 *                     readback SHA-256 check, atomic rename -> /usr/tool/libefence.so, fsync dir,
 *                     remounts /usr ro, sync(), post-RO readback SHA-256 check!
 *   3 = STEP4_ENABLE: First verifies /usr/tool/libefence.so exact size & SHA-256. Writes
 *                     /setting/mode/preload = "/usr/tool/libefence.so" (22 B) + fsync + readback,
 *                     ONLY THEN writes /setting/mode/dmode = "3p\n" (3 B) + fsync + dir fsync +
 *                     sync() + readback!
 *   4 = UNINSTALL   : Deletes /setting/mode/dmode & /setting/mode/preload FIRST + dir fsync +
 *                     sync() + verifies ENOENT; then remounts /usr rw, unlinks /usr/tool/libefence.so
 *                     (and any leftover .libefence.tmp), dir fsync, remounts /usr ro, sync(),
 *                     verifies ENOENT -> 100% byte-for-byte stock!
 *   5 = UPDATE_LDR  : Atomic in-place upgrade of /usr/tool/libefence.so from exact known previous
 *                     version (PREV_LOADER_BLOB_SHA256) to new LOADER_BLOB_SHA256 without touching
 *                     /setting/mode/{dmode,preload}: remount /usr rw -> write .tmp + fsync + SHA ->
 *                     atomic renameat -> dir fsync -> remount /usr ro -> sync() -> post-RO SHA!
 */
#include <stdint.h>
#include <stddef.h>
#include "loader_blob.h"

#ifndef ADMIN_MODE
#error "ADMIN_MODE must be defined (1=status, 2=step3, 3=step4, 4=uninstall, 5=update_loader)"
#endif

typedef uint8_t  u8;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

enum {
    SYS_unlinkat  = 35,
    SYS_renameat  = 38,
    SYS_mount     = 40,
    SYS_fchmod    = 52,
    SYS_openat    = 56,
    SYS_close     = 57,
    SYS_read      = 63,
    SYS_write     = 64,
    SYS_sync      = 81,
    SYS_fsync     = 82,

    AT_FDCWD      = -100,
    O_RDONLY      = 0,
    O_WRONLY      = 1,
    O_CREAT       = 0100,
    O_TRUNC       = 01000,
    O_DIRECTORY   = 040000,

    ENOENT        = 2,

    MS_RDONLY      = 1,
    MS_SYNCHRONOUS = 16,
    MS_REMOUNT     = 32,
    MS_NOATIME     = 1024,
    MS_NODIRATIME  = 2048,
};

#define USR_MOUNT_FLAGS_RW (MS_REMOUNT | MS_SYNCHRONOUS | MS_NOATIME | MS_NODIRATIME)
#define USR_MOUNT_FLAGS_RO (MS_REMOUNT | MS_RDONLY | MS_SYNCHRONOUS | MS_NOATIME | MS_NODIRATIME)

#define REPORT_PATH  "/tmp_wbshd/a1-cl-admin.txt"
#define EFENCE_DIR   "/usr/tool"
#define EFENCE_TMP   "/usr/tool/.libefence.tmp"
#define EFENCE_PATH  "/usr/tool/libefence.so"
#define MODE_DIR     "/setting/mode"
#define DMODE_PATH   "/setting/mode/dmode"
#define PRELOAD_PATH "/setting/mode/preload"
#define CARDLOG_PATH "/tmp_wbshd/a1cardload.log"
#define FLAG_PATH    "/tmp_wbshd/a1-cardload.flag"

#define MAYBE_UNUSED __attribute__((unused))

static MAYBE_UNUSED inline i64 sc0(i64 nr) {
    register i64 x0 __asm__("x0") = 0;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}

static MAYBE_UNUSED inline i64 sc1(i64 nr, i64 a0) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
    return x0;
}

static MAYBE_UNUSED inline i64 sc2(i64 nr, i64 a0, i64 a1) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x8) : "memory");
    return x0;
}

static inline i64 sc3(i64 nr, i64 a0, i64 a1, i64 a2) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
    return x0;
}

static inline i64 sc4(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x8) : "memory");
    return x0;
}

static MAYBE_UNUSED inline i64 sc5(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x8) : "memory");
    return x0;
}

static MAYBE_UNUSED size_t c_strlen(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }

static int c_memcmp(const void *a, const void *b, size_t n) {
    const u8 *pa = (const u8 *)a, *pb = (const u8 *)b;
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    }
    return 0;
}

static void c_memset(void *dst, int v, size_t n) {
    u8 *d = (u8 *)dst;
    for (size_t i = 0; i < n; ++i) d[i] = (u8)v;
}

static void c_memcpy(void *dst, const void *src, size_t n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}

/* Report ring in BSS, flushed atomically at end */
static char g_rep[8192];
static u32  g_rep_len = 0u;
static u8   g_io_buf[65536];

static void rep_str(const char *s) {
    while (*s && g_rep_len + 1u < sizeof(g_rep)) g_rep[g_rep_len++] = *s++;
    g_rep[g_rep_len] = 0;
}

static void rep_ch(char c) {
    if (g_rep_len + 1u < sizeof(g_rep)) {
        g_rep[g_rep_len++] = c;
        g_rep[g_rep_len] = 0;
    }
}

static void rep_i64(i64 v) {
    char tmp[32];
    int n = 0;
    u64 uv;
    if (v < 0) {
        rep_ch('-');
        uv = (u64)(-(v + 1)) + 1ull;
    } else {
        uv = (u64)v;
    }
    if (uv == 0ull) { rep_ch('0'); return; }
    while (uv > 0ull) { tmp[n++] = (char)('0' + (uv % 10ull)); uv /= 10ull; }
    while (n > 0) rep_ch(tmp[--n]);
}

static MAYBE_UNUSED void rep_hex_bytes(const u8 *b, u32 n) {
    static const char H[] = "0123456789abcdef";
    for (u32 i = 0; i < n; ++i) {
        rep_ch(H[b[i] >> 4]);
        rep_ch(H[b[i] & 0xfu]);
    }
}

static void rep_flush(void) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)REPORT_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        u32 off = 0;
        while (off < g_rep_len) {
            i64 w = sc3(SYS_write, fd, (i64)(g_rep + off), (i64)(g_rep_len - off));
            if (w <= 0) break;
            off += (u32)w;
        }
        sc3(SYS_close, fd, 0, 0);
    }
}

/* Pure-C FIPS 180-4 SHA-256 */
static const u32 SHA256_K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline u32 rotr32(u32 x, u32 n) { return (x >> n) | (x << (32u - n)); }

static void sha256_transform(u32 st[8], const u8 blk[64]) {
    u32 w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((u32)blk[i * 4] << 24) | ((u32)blk[i * 4 + 1] << 16) |
               ((u32)blk[i * 4 + 2] << 8) | (u32)blk[i * 4 + 3];
    }
    for (int i = 16; i < 64; ++i) {
        u32 s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        u32 s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u32 a = st[0], b = st[1], c = st[2], d = st[3];
    u32 e = st[4], f = st[5], g = st[6], h = st[7];
    for (int i = 0; i < 64; ++i) {
        u32 S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        u32 ch = (e & f) ^ ((~e) & g);
        u32 t1 = h + S1 + ch + SHA256_K[i] + w[i];
        u32 S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        u32 maj = (a & b) ^ (a & c) ^ (b & c);
        u32 t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

static void sha256_hex(const u8 *data, u32 len, char out_hex[65]) {
    u32 st[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    u32 off = 0;
    while (len - off >= 64u) {
        sha256_transform(st, data + off);
        off += 64u;
    }
    u8 tail[128];
    c_memset(tail, 0, sizeof(tail));
    u32 rem = len - off;
    if (rem) c_memcpy(tail, data + off, rem);
    tail[rem] = 0x80u;
    u32 pad_len = (rem < 56u) ? 64u : 128u;
    u64 bit_len = (u64)len * 8ull;
    for (int i = 0; i < 8; ++i) {
        tail[pad_len - 1u - (u32)i] = (u8)((bit_len >> (i * 8)) & 0xffu);
    }
    sha256_transform(st, tail);
    if (pad_len == 128u) sha256_transform(st, tail + 64);
    static const char HEX[] = "0123456789abcdef";
    for (int i = 0; i < 8; ++i) {
        for (int j = 7; j >= 0; --j) {
            out_hex[i * 8 + (7 - j)] = HEX[(st[i] >> (j * 4)) & 0xfu];
        }
    }
    out_hex[64] = 0;
}

/* Read entire file into buf (up to cap). Returns bytes read >=0, or negative errno. */
static i64 read_whole_file(const char *path, u8 *buf, u32 cap) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0);
    if (fd < 0) return fd;
    u32 tot = 0;
    while (tot < cap) {
        i64 n = sc3(SYS_read, fd, (i64)(buf + tot), (i64)(cap - tot));
        if (n < 0) { sc3(SYS_close, fd, 0, 0); return n; }
        if (n == 0) break;
        tot += (u32)n;
    }
    sc3(SYS_close, fd, 0, 0);
    return (i64)tot;
}

static MAYBE_UNUSED i64 fsync_dir(const char *dir_path) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)dir_path, O_RDONLY | O_DIRECTORY, 0);
    if (fd < 0) return fd;
    i64 rc = sc1(SYS_fsync, fd);
    sc3(SYS_close, fd, 0, 0);
    return rc;
}

static MAYBE_UNUSED i64 write_file_sync(const char *path, const u8 *data, u32 len, u32 mode) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)path, O_WRONLY | O_CREAT | O_TRUNC, (i64)mode);
    if (fd < 0) return fd;
    u32 off = 0;
    while (off < len) {
        i64 w = sc3(SYS_write, fd, (i64)(data + off), (i64)(len - off));
        if (w <= 0) { sc3(SYS_close, fd, 0, 0); return (w < 0) ? w : -5; }
        off += (u32)w;
    }
    sc2(SYS_fchmod, fd, (i64)mode);
    i64 frc = sc1(SYS_fsync, fd);
    sc3(SYS_close, fd, 0, 0);
    return frc;
}

static MAYBE_UNUSED int file_exists(const char *path) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0);
    if (fd < 0) return 0;
    sc3(SYS_close, fd, 0, 0);
    return 1;
}

static MAYBE_UNUSED int verify_efence_file(const char *path, char out_hex[65], i64 *out_len) {
    i64 n = read_whole_file(path, g_io_buf, (u32)sizeof(g_io_buf));
    *out_len = n;
    if (n < 0) { out_hex[0] = 0; return -1; }
    sha256_hex(g_io_buf, (u32)n, out_hex);
    if ((u32)n == LOADER_BLOB_LEN && c_memcmp(out_hex, LOADER_BLOB_SHA256, 64) == 0) {
        return 1; /* exact match */
    }
    return 0; /* exists but mismatch */
}

static MAYBE_UNUSED i64 remount_usr(int rw) {
    u64 flags = rw ? (u64)USR_MOUNT_FLAGS_RW : (u64)USR_MOUNT_FLAGS_RO;
    return sc5(SYS_mount, (i64)"/dev/nflasha15", (i64)"/usr", (i64)"ext2", (i64)flags, 0);
}

#if ADMIN_MODE == 1
static void run_status(void) {
    rep_str("MODE=STATUS\n");
    rep_str("EMBEDDED_EFENCE_LEN="); rep_i64((i64)LOADER_BLOB_LEN); rep_ch('\n');
    rep_str("EMBEDDED_EFENCE_SHA256="); rep_str(LOADER_BLOB_SHA256); rep_ch('\n');

    char hex[65];
    i64 len = 0;
    int m = verify_efence_file(EFENCE_PATH, hex, &len);
    rep_str("EFENCE_EXISTS="); rep_i64(m >= 0 ? 1 : 0); rep_ch('\n');
    rep_str("EFENCE_LEN="); rep_i64(len); rep_ch('\n');
    if (m >= 0) {
        rep_str("EFENCE_SHA256="); rep_str(hex); rep_ch('\n');
        rep_str("EFENCE_MATCH="); rep_i64(m == 1 ? 1 : 0); rep_ch('\n');
    }

    i64 dn = read_whole_file(DMODE_PATH, g_io_buf, 128u);
    rep_str("DMODE_EXISTS="); rep_i64(dn >= 0 ? 1 : 0); rep_ch('\n');
    if (dn >= 0) {
        rep_str("DMODE_LEN="); rep_i64(dn); rep_ch('\n');
        rep_str("DMODE_HEX="); rep_hex_bytes(g_io_buf, (u32)dn); rep_ch('\n');
    }

    i64 pn = read_whole_file(PRELOAD_PATH, g_io_buf, 128u);
    rep_str("PRELOAD_EXISTS="); rep_i64(pn >= 0 ? 1 : 0); rep_ch('\n');
    if (pn >= 0) {
        rep_str("PRELOAD_LEN="); rep_i64(pn); rep_ch('\n');
        rep_str("PRELOAD_HEX="); rep_hex_bytes(g_io_buf, (u32)pn); rep_ch('\n');
    }

    i64 fn = read_whole_file(FLAG_PATH, g_io_buf, 64u);
    rep_str("CARDLOAD_FLAG_EXISTS="); rep_i64(fn >= 0 ? 1 : 0); rep_ch('\n');

    i64 ln = read_whole_file(CARDLOG_PATH, g_io_buf, 2048u);
    rep_str("CARDLOG_EXISTS="); rep_i64(ln >= 0 ? 1 : 0); rep_ch('\n');
    if (ln > 0) {
        rep_str("---CARDLOG_BEGIN---\n");
        for (i64 i = 0; i < ln; ++i) rep_ch((char)g_io_buf[i]);
        if (g_io_buf[ln - 1] != '\n') rep_ch('\n');
        rep_str("---CARDLOG_END---\n");
    }

    i64 mn = read_whole_file("/proc/mounts", g_io_buf, 8192u);
    if (mn > 0) {
        /* Extract lines containing " /usr " or " /setting " */
        i64 start = 0;
        for (i64 i = 0; i <= mn; ++i) {
            if (i == mn || g_io_buf[i] == '\n') {
                i64 ll = i - start;
                int hit = 0;
                for (i64 j = start; j + 6 <= i; ++j) {
                    if (g_io_buf[j] == ' ' && g_io_buf[j+1] == '/' &&
                        g_io_buf[j+2] == 'u' && g_io_buf[j+3] == 's' &&
                        g_io_buf[j+4] == 'r' && g_io_buf[j+5] == ' ') { hit = 1; break; }
                }
                for (i64 j = start; !hit && j + 10 <= i; ++j) {
                    if (c_memcmp(g_io_buf + j, " /setting ", 10) == 0) { hit = 1; break; }
                }
                if (hit && ll > 0) {
                    rep_str("MOUNT=");
                    for (i64 j = start; j < i; ++j) rep_ch((char)g_io_buf[j]);
                    rep_ch('\n');
                }
                start = i + 1;
            }
        }
    }

    rep_str("VERDICT=STATUS_OK\n");
}
#endif

#if ADMIN_MODE == 2
static void run_step3_place(void) {
    rep_str("MODE=STEP3_PLACE\n");
    rep_str("EMBEDDED_EFENCE_LEN="); rep_i64((i64)LOADER_BLOB_LEN); rep_ch('\n');
    rep_str("EMBEDDED_EFENCE_SHA256="); rep_str(LOADER_BLOB_SHA256); rep_ch('\n');

    /* Step 3 invariant: /setting/mode/{dmode,preload} must NOT already exist */
    if (file_exists(DMODE_PATH) || file_exists(PRELOAD_PATH)) {
        rep_str("VERDICT=ERR_SETTING_MODE_NOT_EMPTY\n");
        return;
    }

    char hex[65];
    i64 len = 0;
    int pre = verify_efence_file(EFENCE_PATH, hex, &len);
    if (pre == 1) {
        rep_str("EFENCE_SHA256="); rep_str(hex); rep_ch('\n');
        rep_str("VERDICT=STEP3_ALREADY_PLACED_OK\n");
        return;
    }
    if (pre == 0) {
        rep_str("EXISTING_LEN="); rep_i64(len); rep_ch('\n');
        rep_str("EXISTING_SHA256="); rep_str(hex); rep_ch('\n');
        rep_str("VERDICT=ERR_FOREIGN_EFENCE\n");
        return;
    }

    i64 mrc = remount_usr(1);
    rep_str("REMOUNT_RW_RC="); rep_i64(mrc); rep_ch('\n');
    if (mrc != 0) {
        rep_str("VERDICT=ERR_REMOUNT_RW_FAILED\n");
        return;
    }

    i64 wrc = write_file_sync(EFENCE_TMP, LOADER_BLOB_DATA, LOADER_BLOB_LEN, 0755u);
    rep_str("WRITE_TMP_RC="); rep_i64(wrc); rep_ch('\n');
    if (wrc != 0) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_WRITE_TMP_FAILED\n");
        return;
    }

    int tv = verify_efence_file(EFENCE_TMP, hex, &len);
    rep_str("TMP_VERIFY_MATCH="); rep_i64(tv); rep_ch('\n');
    if (tv != 1) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_TMP_SHA_MISMATCH\n");
        return;
    }

    i64 rrc = sc4(SYS_renameat, AT_FDCWD, (i64)EFENCE_TMP, AT_FDCWD, (i64)EFENCE_PATH);
    rep_str("RENAME_RC="); rep_i64(rrc); rep_ch('\n');
    i64 drc = fsync_dir(EFENCE_DIR);
    rep_str("DIR_FSYNC_RC="); rep_i64(drc); rep_ch('\n');
    if (rrc != 0) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_RENAME_FAILED\n");
        return;
    }

    i64 rorc = remount_usr(0);
    sc0(SYS_sync);
    rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
    if (rorc != 0) {
        rep_str("VERDICT=ERR_REMOUNT_RO_FAILED\n");
        return;
    }

    int post = verify_efence_file(EFENCE_PATH, hex, &len);
    rep_str("POST_RO_LEN="); rep_i64(len); rep_ch('\n');
    rep_str("POST_RO_SHA256="); rep_str(hex); rep_ch('\n');
    if (post != 1) {
        rep_str("VERDICT=ERR_POST_RO_SHA_MISMATCH\n");
        return;
    }
    rep_str("VERDICT=STEP3_LIBEFENCE_PLACED_RO_VERIFIED\n");
}
#endif

#if ADMIN_MODE == 3
static void run_step4_enable(void) {
    rep_str("MODE=STEP4_ENABLE\n");

    /* Strict precondition: /usr/tool/libefence.so MUST exist and match exact SHA-256 */
    char hex[65];
    i64 len = 0;
    int ev = verify_efence_file(EFENCE_PATH, hex, &len);
    rep_str("EFENCE_MATCH="); rep_i64(ev); rep_ch('\n');
    if (ev != 1) {
        rep_str("EFENCE_LEN="); rep_i64(len); rep_ch('\n');
        rep_str("VERDICT=ERR_NO_VERIFIED_LIBEFENCE\n");
        return;
    }

    static const u8 PRELOAD_BYTES[] = "/usr/tool/libefence.so"; /* 22 B, NO newline */
    static const u32 PRELOAD_LEN = 22u;
    static const u8 DMODE_BYTES[] = "3p\n"; /* 3 B, matches stock change_mode.sh */
    static const u32 DMODE_LEN = 3u;

    /* 1. Write /setting/mode/preload FIRST */
    i64 prc = write_file_sync(PRELOAD_PATH, PRELOAD_BYTES, PRELOAD_LEN, 0644u);
    rep_str("WRITE_PRELOAD_RC="); rep_i64(prc); rep_ch('\n');
    if (prc != 0) {
        rep_str("VERDICT=ERR_WRITE_PRELOAD_FAILED\n");
        return;
    }
    i64 prd = read_whole_file(PRELOAD_PATH, g_io_buf, 64u);
    if (prd != (i64)PRELOAD_LEN || c_memcmp(g_io_buf, PRELOAD_BYTES, PRELOAD_LEN) != 0) {
        rep_str("VERDICT=ERR_PRELOAD_READBACK_MISMATCH\n");
        return;
    }

    /* 2. ONLY AFTER preload is verified, write /setting/mode/dmode = "3p\n" */
    i64 drc = write_file_sync(DMODE_PATH, DMODE_BYTES, DMODE_LEN, 0644u);
    rep_str("WRITE_DMODE_RC="); rep_i64(drc); rep_ch('\n');
    if (drc != 0) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)PRELOAD_PATH, 0);
        fsync_dir(MODE_DIR);
        sc0(SYS_sync);
        rep_str("VERDICT=ERR_WRITE_DMODE_FAILED\n");
        return;
    }
    i64 dfsync = fsync_dir(MODE_DIR);
    sc0(SYS_sync);
    rep_str("MODE_DIR_FSYNC_RC="); rep_i64(dfsync); rep_ch('\n');

    i64 drd = read_whole_file(DMODE_PATH, g_io_buf, 64u);
    if (drd != (i64)DMODE_LEN || c_memcmp(g_io_buf, DMODE_BYTES, DMODE_LEN) != 0) {
        rep_str("VERDICT=ERR_DMODE_READBACK_MISMATCH\n");
        return;
    }

    rep_str("PRELOAD_VERIFIED=1\n");
    rep_str("DMODE_VERIFIED=1\n");
    rep_str("VERDICT=STEP4_BOOTIN_3P_ENABLED\n");
}
#endif

#if ADMIN_MODE == 4
static void run_uninstall(void) {
    rep_str("MODE=UNINSTALL\n");

    /* 1. ALWAYS remove /setting/mode/dmode & /setting/mode/preload FIRST! */
    i64 ud = sc3(SYS_unlinkat, AT_FDCWD, (i64)DMODE_PATH, 0);
    i64 up = sc3(SYS_unlinkat, AT_FDCWD, (i64)PRELOAD_PATH, 0);
    i64 mdf = fsync_dir(MODE_DIR);
    sc0(SYS_sync);
    rep_str("UNLINK_DMODE_RC="); rep_i64(ud); rep_ch('\n');
    rep_str("UNLINK_PRELOAD_RC="); rep_i64(up); rep_ch('\n');
    rep_str("MODE_DIR_FSYNC_RC="); rep_i64(mdf); rep_ch('\n');

    if ((ud != 0 && ud != -ENOENT) || (up != 0 && up != -ENOENT)) {
        rep_str("VERDICT=ERR_UNLINK_MODE_FILES_FAILED\n");
        return;
    }
    if (file_exists(DMODE_PATH) || file_exists(PRELOAD_PATH)) {
        rep_str("VERDICT=ERR_MODE_FILES_STILL_PRESENT\n");
        return;
    }

    /* 2. If /usr/tool/libefence.so or .libefence.tmp exist, remount /usr rw -> unlink -> ro */
    int has_ef = file_exists(EFENCE_PATH);
    int has_tmp = file_exists(EFENCE_TMP);
    rep_str("HAD_EFENCE="); rep_i64(has_ef); rep_ch('\n');
    rep_str("HAD_TMP="); rep_i64(has_tmp); rep_ch('\n');

    if (has_ef || has_tmp) {
        i64 mrc = remount_usr(1);
        rep_str("REMOUNT_RW_RC="); rep_i64(mrc); rep_ch('\n');
        if (mrc != 0) {
            rep_str("VERDICT=ERR_REMOUNT_RW_FAILED\n");
            return;
        }
        i64 ue = sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_PATH, 0);
        i64 ut = sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 edf = fsync_dir(EFENCE_DIR);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("UNLINK_EFENCE_RC="); rep_i64(ue); rep_ch('\n');
        rep_str("UNLINK_TMP_RC="); rep_i64(ut); rep_ch('\n');
        rep_str("EFENCE_DIR_FSYNC_RC="); rep_i64(edf); rep_ch('\n');
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        if ((ue != 0 && ue != -ENOENT) || (ut != 0 && ut != -ENOENT)) {
            rep_str("VERDICT=ERR_UNLINK_EFENCE_FAILED\n");
            return;
        }
        if (rorc != 0) {
            rep_str("VERDICT=ERR_REMOUNT_RO_FAILED\n");
            return;
        }
    }

    if (file_exists(EFENCE_PATH) || file_exists(EFENCE_TMP)) {
        rep_str("VERDICT=ERR_EFENCE_STILL_PRESENT\n");
        return;
    }
    rep_str("VERDICT=UNINSTALLED_100PCT_STOCK\n");
}
#endif

#if ADMIN_MODE == 5
static void run_update_loader(void) {
    rep_str("MODE=UPDATE_LOADER\n");
    rep_str("EMBEDDED_EFENCE_LEN="); rep_i64((i64)LOADER_BLOB_LEN); rep_ch('\n');
    rep_str("EMBEDDED_EFENCE_SHA256="); rep_str(LOADER_BLOB_SHA256); rep_ch('\n');
    rep_str("EXPECTED_PREV_LEN="); rep_i64((i64)PREV_LOADER_BLOB_LEN); rep_ch('\n');
    rep_str("EXPECTED_PREV_SHA256="); rep_str(PREV_LOADER_BLOB_SHA256); rep_ch('\n');

    char hex[65];
    i64 len = 0;
    int pre = verify_efence_file(EFENCE_PATH, hex, &len);
    rep_str("PRE_LEN="); rep_i64(len); rep_ch('\n');
    if (pre >= 0) {
        rep_str("PRE_SHA256="); rep_str(hex); rep_ch('\n');
    }
    if (pre == 1) {
        rep_str("VERDICT=UPDATE_ALREADY_LATEST_OK\n");
        return;
    }
    if (pre < 0 || (u32)len != PREV_LOADER_BLOB_LEN ||
        c_memcmp(hex, PREV_LOADER_BLOB_SHA256, 64) != 0) {
        rep_str("VERDICT=ERR_UNEXPECTED_EXISTING_EFENCE\n");
        return;
    }

    i64 mrc = remount_usr(1);
    rep_str("REMOUNT_RW_RC="); rep_i64(mrc); rep_ch('\n');
    if (mrc != 0) {
        rep_str("VERDICT=ERR_REMOUNT_RW_FAILED\n");
        return;
    }

    i64 wrc = write_file_sync(EFENCE_TMP, LOADER_BLOB_DATA, LOADER_BLOB_LEN, 0755u);
    rep_str("WRITE_TMP_RC="); rep_i64(wrc); rep_ch('\n');
    if (wrc != 0) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_WRITE_TMP_FAILED\n");
        return;
    }

    int tv = verify_efence_file(EFENCE_TMP, hex, &len);
    rep_str("TMP_VERIFY_MATCH="); rep_i64(tv); rep_ch('\n');
    if (tv != 1) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_TMP_SHA_MISMATCH\n");
        return;
    }

    /* Atomic inode swap on ext2: /usr/tool/libefence.so is never absent or half-written */
    i64 rrc = sc4(SYS_renameat, AT_FDCWD, (i64)EFENCE_TMP, AT_FDCWD, (i64)EFENCE_PATH);
    rep_str("RENAME_RC="); rep_i64(rrc); rep_ch('\n');
    i64 drc = fsync_dir(EFENCE_DIR);
    rep_str("DIR_FSYNC_RC="); rep_i64(drc); rep_ch('\n');
    if (rrc != 0) {
        sc3(SYS_unlinkat, AT_FDCWD, (i64)EFENCE_TMP, 0);
        i64 rorc = remount_usr(0);
        sc0(SYS_sync);
        rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
        rep_str("VERDICT=ERR_RENAME_FAILED\n");
        return;
    }

    i64 rorc = remount_usr(0);
    sc0(SYS_sync);
    rep_str("REMOUNT_RO_RC="); rep_i64(rorc); rep_ch('\n');
    if (rorc != 0) {
        rep_str("VERDICT=ERR_REMOUNT_RO_FAILED\n");
        return;
    }

    int post = verify_efence_file(EFENCE_PATH, hex, &len);
    rep_str("POST_RO_LEN="); rep_i64(len); rep_ch('\n');
    rep_str("POST_RO_SHA256="); rep_str(hex); rep_ch('\n');
    if (post != 1) {
        rep_str("VERDICT=ERR_POST_RO_SHA_MISMATCH\n");
        return;
    }
    rep_str("VERDICT=UPDATE_LIBEFENCE_RO_VERIFIED\n");
}
#endif

__attribute__((constructor))
static void a1_cl_admin_entry(void) {
    g_rep_len = 0u;
    g_rep[0] = 0;
#if ADMIN_MODE == 1
    run_status();
#elif ADMIN_MODE == 2
    run_step3_place();
#elif ADMIN_MODE == 3
    run_step4_enable();
#elif ADMIN_MODE == 4
    run_uninstall();
#elif ADMIN_MODE == 5
    run_update_loader();
#endif
    rep_flush();
}
