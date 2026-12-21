/*
 * ILCE-1 (gen-1) 4.00 Single-Process Card Auto-Loader (/usr/tool/libefence.so)
 *
 * Triggered ONLY for /usr/bin/im.elf via stock /usr/bin/bootin.elf:
 *   /setting/mode/dmode   = "3p"
 *   /setting/mode/preload = "/usr/tool/libefence.so"
 *
 * Security & fail-closed invariants:
 *   - Built with -nostdlib: DT_NEEDED=["libdl.so.2"], imports <= {"dlopen","dlsym"}, 0 RWX.
 *   - Defense-in-depth: verifies /proc/self/cmdline == "/usr/bin/im.elf" via raw syscalls;
 *     any other process returns in <1 us with zero allocations.
 *   - Spawns a single detached worker thread that waits for appFw.so + libInfraFsys.so
 *     and a mounted CFexpress Type A / SD slot (/nondev/rm3, /nondev/rm2, /dev/nvme0n1,
 *     /dev/nvme1n1, /dev/mmca, /dev/mmcb, or mounted drive bitmask).
 *   - Checks X:/A1PLUGIN.OFF (and legacy X:/PRECAP.OFF) kill switch first.
 *   - Reads X:/A1PLUGIN.SHA (64 hex chars) and X:/A1PLUGIN.SO (4 KiB .. 1 MiB) read-only.
 *   - Verifies ELF64 AArch64 ET_DYN header + built-in FIPS 180-4 SHA-256 exact match.
 *   - Writes volatile RAM marker /tmp_wbshd/a1-cardload.flag (so card-loaded V1.5x keeps
 *     USB in normal photo-transfer mode instead of uninstalling pre-capture).
 *   - Stages to volatile RAM /tmp_wbshd/a1-card-payload.so, calls dlopen(RTLD_NOW|RTLD_LOCAL),
 *     and immediately unlinks the staging file (zero card handles left open!).
 */
#include <stdint.h>
#include <stddef.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

extern void *dlopen(const char *filename, int flags);
extern void *dlsym(void *handle, const char *symbol);

#define RTLD_LOCAL   0
#define RTLD_NOW     2
#define RTLD_DEFAULT ((void *)0)

enum {
    SYS_unlinkat  = 35,
    SYS_openat    = 56,
    SYS_close     = 57,
    SYS_read      = 63,
    SYS_write     = 64,
    SYS_nanosleep = 101,
    AT_FDCWD      = -100,
    O_RDONLY      = 0,
    O_WRONLY      = 1,
    O_CREAT       = 0100,
    O_TRUNC       = 01000,
    O_APPEND      = 02000,
};

#define MIN_SO_SIZE    4096u
#define MAX_SO_SIZE    (1024u * 1024u)
#define FSYS_READ_FLAG 1u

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

static void sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec  = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    sc3(SYS_nanosleep, (i64)&ts, 0, 0);
}

static size_t c_strlen(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }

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

static void log_line(const char *msg) {
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1cardload.log",
                 O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        sc3(SYS_write, fd, (i64)msg, (i64)c_strlen(msg));
        sc3(SYS_write, fd, (i64)"\n", 1);
        sc3(SYS_close, fd, 0, 0);
    }
}

static void u32_to_dec(u32 v, char *out) {
    char tmp[16];
    int n = 0;
    if (v == 0) { out[0] = '0'; out[1] = 0; return; }
    while (v > 0) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    out[n] = 0;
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

typedef int (*pthread_create_fn)(u64 *tid, const void *attr, void *(*fn)(void *), void *arg);
typedef int (*pthread_detach_fn)(u64 tid);
typedef u8  (*fsys_get_drive_letter_fn)(const char *dev);
typedef u32 (*fsys_get_mount_drives_fn)(void);
typedef i32 (*fsys_open_fn)(const char *path, void **handle, u32 flags);
typedef i32 (*fsys_read_fn)(void *handle, void *buf, i32 size);
typedef i32 (*fsys_close_fn)(void *handle);

static u8 g_so_buf[MAX_SO_SIZE + 4u];
static volatile u32 g_started = 0u;

static int is_im_elf(void) {
    char buf[64];
    c_memset(buf, 0, sizeof(buf));
    i64 fd = sc4(SYS_openat, AT_FDCWD, (i64)"/proc/self/cmdline", O_RDONLY, 0);
    if (fd < 0) return 0;
    i64 n = sc3(SYS_read, fd, (i64)buf, (i64)(sizeof(buf) - 1u));
    sc3(SYS_close, fd, 0, 0);
    if (n < 15) return 0;
    return (c_memcmp(buf, "/usr/bin/im.elf", 16) == 0) ? 1 : 0;
}

static int valid_elf64_aarch64_dyn(const u8 *b, u32 n) {
    if (n < 64u) return 0;
    if (b[0] != 0x7fu || b[1] != 'E' || b[2] != 'L' || b[3] != 'F' ||
        b[4] != 2u || b[5] != 1u || b[6] != 1u) return 0;
    u16 e_type      = (u16)(b[16] | ((u16)b[17] << 8));
    u16 e_machine   = (u16)(b[18] | ((u16)b[19] << 8));
    u64 e_phoff     = 0;
    for (int i = 0; i < 8; ++i) e_phoff |= ((u64)b[32 + i] << (i * 8));
    u16 e_ehsize    = (u16)(b[52] | ((u16)b[53] << 8));
    u16 e_phentsize = (u16)(b[54] | ((u16)b[55] << 8));
    u16 e_phnum     = (u16)(b[56] | ((u16)b[57] << 8));
    if (e_type != 3u || e_machine != 183u || e_ehsize != 64u || e_phentsize != 56u || e_phnum == 0u) return 0;
    if (e_phoff > (u64)n || (u64)e_phnum > ((u64)n - e_phoff) / 56ull) return 0;
    return 1;
}

static char to_lower_hex(char c) {
    if (c >= 'A' && c <= 'F') return (char)(c - 'A' + 'a');
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) return c;
    return 0;
}

static u32 collect_mounted_drives(fsys_get_mount_drives_fn fn_mask, fsys_get_drive_letter_fn fn_ltr, u8 out[26]) {
    u32 dmask = fn_mask();
    if (dmask == 0u) return 0u;
    u32 seen = 0u;
    u32 cnt = 0u;
    static const char *const DEVS[6] = {
        "/nondev/rm3", "/nondev/rm2", "/dev/nvme0n1", "/dev/nvme1n1", "/dev/mmca", "/dev/mmcb"
    };
    for (int i = 0; i < 6; ++i) {
        u8 l = fn_ltr(DEVS[i]);
        if (l >= 'A' && l <= 'Z') {
            u32 bit = 1u << (l - 'A');
            if ((dmask & bit) != 0u && (seen & bit) == 0u) {
                seen |= bit;
                out[cnt++] = l;
            }
        }
    }
    for (u32 b = 0; b < 26u; ++b) {
        u32 bit = 1u << b;
        if ((dmask & bit) != 0u && (seen & bit) == 0u) {
            seen |= bit;
            out[cnt++] = (u8)('A' + b);
        }
    }
    return cnt;
}

static int file_exists_on_drive(fsys_open_fn fn_open, fsys_close_fn fn_close, u8 drv, const char *suffix) {
    char path[24];
    path[0] = (char)drv;
    size_t slen = c_strlen(suffix);
    if (slen > sizeof(path) - 2u) return 0;
    c_memcpy(path + 1, suffix, slen + 1u);
    void *fh = (void *)0;
    if (fn_open(path, &fh, FSYS_READ_FLAG) == 0 && fh) {
        fn_close(fh);
        return 1;
    }
    return 0;
}

static void *loader_thread(void *arg) {
    (void)arg;
    log_line("BOOTIN_PRELOAD_START im.elf");

    fsys_get_drive_letter_fn fn_ltr   = (fsys_get_drive_letter_fn)0;
    fsys_get_mount_drives_fn fn_mask  = (fsys_get_mount_drives_fn)0;
    fsys_open_fn             fn_open  = (fsys_open_fn)0;
    fsys_read_fn             fn_read  = (fsys_read_fn)0;
    fsys_close_fn            fn_close = (fsys_close_fn)0;

    u8 drv = 0;
    u32 fsys_ready_tick = 0u;
    u32 first_mount_tick = 0u;
    int saw_any_mount = 0;
    for (u32 tick = 0; tick < 450u; ++tick) {
        sleep_ms(200u);
        if (!fn_open) {
            if (!dlsym(RTLD_DEFAULT, "Application_System_Init")) continue;
            fn_ltr   = (fsys_get_drive_letter_fn)dlsym(RTLD_DEFAULT, "Fsys_GetDriveLetter");
            fn_mask  = (fsys_get_mount_drives_fn)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
            fn_open  = (fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
            fn_read  = (fsys_read_fn)dlsym(RTLD_DEFAULT, "Fsys_Read");
            fn_close = (fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
            if (!fn_ltr || !fn_mask || !fn_open || !fn_read || !fn_close) {
                fn_open = (fsys_open_fn)0;
                continue;
            }
            fsys_ready_tick = tick;
            log_line("CARDLOAD_FSYS_READY");
        }
        u8 drvs[26];
        u32 ndrv = collect_mounted_drives(fn_mask, fn_ltr, drvs);
        if (ndrv == 0u) {
            if (!saw_any_mount && tick - fsys_ready_tick >= 150u) break; /* 30 s no card -> fail-closed */
            continue;
        }
        if (!saw_any_mount) {
            saw_any_mount = 1;
            first_mount_tick = tick;
        }
        /* Wait 600 ms after first mount so both Slot 1 & Slot 2 finish mounting */
        if (tick - first_mount_tick < 3u) continue;

        /* 1. Kill switch X:/A1PLUGIN.OFF (or legacy X:/PRECAP.OFF) on ANY mounted slot aborts immediately */
        for (u32 i = 0; i < ndrv; ++i) {
            if (file_exists_on_drive(fn_open, fn_close, drvs[i], ":/A1PLUGIN.OFF") ||
                file_exists_on_drive(fn_open, fn_close, drvs[i], ":/PRECAP.OFF")) {
                log_line("CARDLOAD_RESULT ABORT_PLUGIN_OFF");
                return (void *)0;
            }
        }
        /* 2. Look for X:/A1PLUGIN.SHA across all mounted slots in priority order */
        for (u32 i = 0; i < ndrv; ++i) {
            if (file_exists_on_drive(fn_open, fn_close, drvs[i], ":/A1PLUGIN.SHA")) {
                drv = drvs[i];
                break;
            }
        }
        if (drv) break;
        if (tick - first_mount_tick >= 15u) break; /* 3.0 s after mount, no A1PLUGIN.SHA on any slot */
    }

    if (!saw_any_mount) {
        log_line("CARDLOAD_RESULT NO_CARD");
        return (void *)0;
    }
    if (!drv) {
        log_line("CARDLOAD_RESULT ABORT_NO_SHA");
        return (void *)0;
    }

    char drv_log[20] = "CARDLOAD_DRIVE X:";
    drv_log[15] = (char)drv;
    log_line(drv_log);

    char p_sha[20] = "X:/A1PLUGIN.SHA";
    char p_so[20]  = "X:/A1PLUGIN.SO";
    p_sha[0] = (char)drv;
    p_so[0]  = (char)drv;

    /* 2. Read expected SHA-256 from X:/A1PLUGIN.SHA */
    void *fh = (void *)0;
    if (fn_open(p_sha, &fh, FSYS_READ_FLAG) != 0 || !fh) {
        log_line("CARDLOAD_RESULT ABORT_NO_SHA");
        return (void *)0;
    }
    char sha_raw[80];
    c_memset(sha_raw, 0, sizeof(sha_raw));
    i32 sn = fn_read(fh, sha_raw, 72);
    fn_close(fh);
    if (sn < 64) {
        log_line("CARDLOAD_RESULT ABORT_BAD_SHA_FILE");
        return (void *)0;
    }
    char expect_hex[65];
    for (int i = 0; i < 64; ++i) {
        char hc = to_lower_hex(sha_raw[i]);
        if (!hc) {
            log_line("CARDLOAD_RESULT ABORT_BAD_SHA_HEX");
            return (void *)0;
        }
        expect_hex[i] = hc;
    }
    expect_hex[64] = 0;

    /* 3. Read X:/A1PLUGIN.SO */
    fh = (void *)0;
    if (fn_open(p_so, &fh, FSYS_READ_FLAG) != 0 || !fh) {
        log_line("CARDLOAD_RESULT ABORT_NO_SO");
        return (void *)0;
    }
    u32 total = 0;
    i32 rrc = 0;
    while (total <= MAX_SO_SIZE) {
        u32 ask = (MAX_SO_SIZE + 1u - total);
        if (ask > 32768u) ask = 32768u;
        rrc = fn_read(fh, g_so_buf + total, (i32)ask);
        if (rrc <= 0) break;
        total += (u32)rrc;
    }
    fn_close(fh);
    if (rrc != 0 || total < MIN_SO_SIZE || total > MAX_SO_SIZE) {
        log_line("CARDLOAD_RESULT ABORT_BAD_SIZE");
        return (void *)0;
    }

    /* 4. ELF64 AArch64 ET_DYN check */
    if (!valid_elf64_aarch64_dyn(g_so_buf, total)) {
        log_line("CARDLOAD_RESULT ABORT_BAD_ELF");
        return (void *)0;
    }

    /* 5. Pure-C SHA-256 verification */
    char actual_hex[65];
    sha256_hex(g_so_buf, total, actual_hex);
    if (c_memcmp(actual_hex, expect_hex, 64) != 0) {
        log_line("CARDLOAD_RESULT ABORT_SHA_MISMATCH");
        return (void *)0;
    }

    /* 6. Write volatile RAM card-loaded flag so payload keeps USB normal for photo transfer */
    i64 ffd = sc4(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-cardload.flag",
                  O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (ffd >= 0) {
        char fmsg[2] = { (char)drv, '\n' };
        sc3(SYS_write, ffd, (i64)fmsg, 2);
        sc3(SYS_close, ffd, 0, 0);
    }

    /* 7. Stage into volatile RAM /tmp_wbshd/a1-card-payload.so, dlopen, immediately unlink */
    static const char STAGE[] = "/tmp_wbshd/a1-card-payload.so";
    i64 wfd = sc4(SYS_openat, AT_FDCWD, (i64)STAGE, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    if (wfd < 0) {
        log_line("CARDLOAD_RESULT ABORT_STAGE_OPEN");
        return (void *)0;
    }
    u32 wr = 0;
    while (wr < total) {
        i64 nw = sc3(SYS_write, wfd, (i64)(g_so_buf + wr), (i64)(total - wr));
        if (nw <= 0) {
            sc3(SYS_close, wfd, 0, 0);
            sc3(SYS_unlinkat, AT_FDCWD, (i64)STAGE, 0);
            log_line("CARDLOAD_RESULT ABORT_STAGE_WRITE");
            return (void *)0;
        }
        wr += (u32)nw;
    }
    sc3(SYS_close, wfd, 0, 0);

    void *h = dlopen(STAGE, RTLD_NOW | RTLD_LOCAL);
    sc3(SYS_unlinkat, AT_FDCWD, (i64)STAGE, 0);
    if (!h) {
        log_line("CARDLOAD_RESULT ABORT_DLOPEN_FAIL");
        return (void *)0;
    }

    char num[16];
    u32_to_dec(total, num);
    log_line("CARDLOAD_RESULT OK_LOADED");
    log_line(num);
    log_line(actual_hex);
    return (void *)0;
}

__attribute__((constructor))
static void a1_efence_init(void) {
    if (!is_im_elf()) return;
    if (__atomic_exchange_n(&g_started, 1u, __ATOMIC_ACQ_REL) != 0u) return;
    pthread_create_fn p_create = (pthread_create_fn)dlsym(RTLD_DEFAULT, "pthread_create");
    pthread_detach_fn p_detach = (pthread_detach_fn)dlsym(RTLD_DEFAULT, "pthread_detach");
    if (!p_create) return;
    u64 tid = 0;
    if (p_create(&tid, (const void *)0, loader_thread, (void *)0) == 0 && p_detach) {
        p_detach(tid);
    }
}
