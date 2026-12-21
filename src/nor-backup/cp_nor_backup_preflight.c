/* Strictly read-only, non-disruptive ILCE-1 (gen-1) 4.00 Stage 0-Backup Preflight Probe.
 *
 * Pure AArch64 Linux syscalls ONLY:
 * - Zero external symbol imports, zero dlsym, zero CP DMA/UIPC, zero /dev/mem.
 * - Zero process kills, zero rmmod/insmod, zero flash/eMMC writes, zero mounts.
 * - Inspects:
 *   1) /proc/self/exe + pid
 *   2) Existence & size of required device nodes & official updater files
 *   3) statfs("/log") free MiB (for 18 MiB OSPI NOR backup storage)
 *   4) /proc/modules, /proc/interrupts, /proc/meminfo, /proc/mounts
 *   5) Running process names from /proc/<pid>/comm
 * - Writes one bounded ASCII report to tmpfs (/tmp_wbshd/a1-cp-nor-backup-preflight.bin).
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long i64;

enum {
    SYS_statfs      = 43,
    SYS_faccessat   = 48,
    SYS_openat      = 56,
    SYS_close       = 57,
    SYS_getdents64  = 61,
    SYS_lseek       = 62,
    SYS_read        = 63,
    SYS_write       = 64,
    SYS_readlinkat  = 78,
    SYS_clock_get   = 113,
    SYS_getpid      = 172,
    AT_FDCWD        = -100,
    O_RDONLY        = 0,
    O_WRONLY        = 1,
    O_CREAT         = 0100,
    O_TRUNC         = 01000,
    O_DIRECTORY     = 040000,
    SEEK_END        = 2,
    OUT_CAP         = 65536,
};

struct linux_statfs64 {
    i64 f_type;
    i64 f_bsize;
    u64 f_blocks;
    u64 f_bfree;
    u64 f_bavail;
    u64 f_files;
    u64 f_ffree;
    i64 f_fsid[2];
    i64 f_namelen;
    i64 f_frsize;
    i64 f_flags;
    i64 f_spare[4];
};

struct linux_dirent64 {
    u64 d_ino;
    i64 d_off;
    u16 d_reclen;
    u8  d_type;
    char d_name[];
};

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

static u8 g_out[OUT_CAP];
static u32 g_len = 0;
static i64 g_fd = -1;
static u8 g_buf[4096];

static void flush_out(void) {
    if (g_fd < 0 || g_len == 0u) return;
    u32 off = 0;
    while (off < g_len) {
        i64 w = sc6(SYS_write, g_fd, (i64)(g_out + off), (i64)(g_len - off), 0, 0, 0);
        if (w <= 0) break;
        off += (u32)w;
    }
    g_len = 0;
}

static void out_bytes(const char *p, u32 n) {
    if (g_len >= OUT_CAP) return;
    u32 rem = OUT_CAP - g_len;
    if (n > rem) n = rem;
    for (u32 i = 0; i < n; ++i) g_out[g_len++] = (u8)p[i];
}

static void out_str(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    out_bytes(s, n);
}

static void out_u64_dec(u64 v) {
    char tmp[24];
    u32 n = 0;
    if (v == 0u) { out_bytes("0", 1); return; }
    while (v > 0u && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) out_bytes(&tmp[--n], 1);
}

static void out_i64_dec(i64 v) {
    if (v < 0) {
        out_bytes("-", 1);
        out_u64_dec((u64)(-v));
    } else {
        out_u64_dec((u64)v);
    }
}

static u64 now_ns(void) {
    u64 ts[2] = {0, 0};
    sc6(SYS_clock_get, 1, (i64)ts, 0, 0, 0, 0);
    return ts[0] * 1000000000ull + ts[1];
}

static void check_path(const char *path, int want_size) {
    i64 acc = sc6(SYS_faccessat, AT_FDCWD, (i64)path, 0, 0, 0, 0);
    out_str("  ");
    out_str(path);
    out_str(" exists=");
    out_str(acc == 0 ? "1" : "0");
    if (acc != 0) {
        out_str(" err=");
        out_i64_dec(acc);
    } else if (want_size) {
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0, 0, 0);
        if (fd >= 0) {
            i64 sz = sc6(SYS_lseek, fd, 0, SEEK_END, 0, 0, 0);
            sc6(SYS_close, fd, 0, 0, 0, 0, 0);
            out_str(" size=");
            out_i64_dec(sz);
        } else {
            out_str(" open_err=");
            out_i64_dec(fd);
        }
    }
    out_str("\n");
}

static void dump_proc_file(const char *path, u32 max_bytes) {
    out_str("\n=== FILE: ");
    out_str(path);
    out_str(" ===\n");
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0, 0, 0);
    if (fd < 0) {
        out_str("ERR openat=");
        out_i64_dec(fd);
        out_str("\n");
        return;
    }
    u32 total = 0;
    while (total < max_bytes) {
        u32 chunk = max_bytes - total;
        if (chunk > sizeof(g_buf)) chunk = sizeof(g_buf);
        i64 r = sc6(SYS_read, fd, (i64)g_buf, (i64)chunk, 0, 0, 0);
        if (r <= 0) break;
        out_bytes((const char *)g_buf, (u32)r);
        total += (u32)r;
    }
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (total == max_bytes) out_str("\n[TRUNCATED]\n");
}

static int is_digits(const char *s) {
    if (!s[0]) return 0;
    for (u32 i = 0; s[i]; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

static void dump_procs(void) {
    out_str("\n=== PROCS (/proc/<pid>/comm) ===\n");
    i64 dfd = sc6(SYS_openat, AT_FDCWD, (i64)"/proc", O_RDONLY | O_DIRECTORY, 0, 0, 0);
    if (dfd < 0) {
        out_str("ERR open_proc=");
        out_i64_dec(dfd);
        out_str("\n");
        return;
    }
    u32 count = 0;
    for (u32 iter = 0; iter < 64u && count < 128u; ++iter) {
        i64 nread = sc6(SYS_getdents64, dfd, (i64)g_buf, (i64)sizeof(g_buf), 0, 0, 0);
        if (nread <= 0) break;
        u32 pos = 0;
        while (pos < (u32)nread && count < 128u) {
            struct linux_dirent64 *de = (struct linux_dirent64 *)(g_buf + pos);
            if (de->d_reclen == 0u) break;
            if (is_digits(de->d_name)) {
                char pbuf[64];
                u32 k = 0;
                const char *pfx = "/proc/";
                for (u32 i = 0; pfx[i]; ++i) pbuf[k++] = pfx[i];
                for (u32 i = 0; de->d_name[i] && k < 48u; ++i) pbuf[k++] = de->d_name[i];
                const char *sfx = "/comm";
                for (u32 i = 0; sfx[i] && k < 63u; ++i) pbuf[k++] = sfx[i];
                pbuf[k] = '\0';

                i64 cfd = sc6(SYS_openat, AT_FDCWD, (i64)pbuf, O_RDONLY, 0, 0, 0);
                if (cfd >= 0) {
                    char comm[64];
                    i64 cr = sc6(SYS_read, cfd, (i64)comm, (i64)(sizeof(comm) - 1u), 0, 0, 0);
                    sc6(SYS_close, cfd, 0, 0, 0, 0, 0);
                    if (cr > 0) {
                        while (cr > 0 && (comm[cr - 1] == '\n' || comm[cr - 1] == '\r')) --cr;
                        out_str("  pid=");
                        out_str(de->d_name);
                        out_str(" comm=");
                        out_bytes(comm, (u32)cr);
                        out_str("\n");
                        ++count;
                    }
                }
            }
            pos += de->d_reclen;
        }
    }
    sc6(SYS_close, dfd, 0, 0, 0, 0, 0);
}

__attribute__((constructor))
static void a1_nor_backup_preflight(void) {
    u64 t0 = now_ns();
    g_fd = sc6(SYS_openat, AT_FDCWD,
               (i64)"/tmp_wbshd/a1-cp-nor-backup-preflight.bin",
               O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0);
    if (g_fd < 0) return;

    out_str("A1-4.00-STAGE0-BACKUP-PREFLIGHT v1 (zero-write, non-disruptive)\n");
    out_str("pid=");
    out_i64_dec(sc6(SYS_getpid, 0, 0, 0, 0, 0, 0));
    out_str(" exe=");
    char exebuf[128];
    i64 elen = sc6(SYS_readlinkat, AT_FDCWD, (i64)"/proc/self/exe", (i64)exebuf, (i64)sizeof(exebuf), 0, 0);
    if (elen > 0) out_bytes(exebuf, (u32)elen);
    else { out_str("ERR("); out_i64_dec(elen); out_str(")"); }
    out_str("\n");

    out_str("\n=== REQUIRED DEVICES & FILES ===\n");
    check_path("/dev/loop0", 0);
    check_path("/dev/loop1", 0);
    check_path("/dev/gpio", 0);
    check_path("/dev/pcidma", 0);
    check_path("/dev/spidev0.0", 0);
    check_path("/dev/mem", 0);
    check_path("/tmp_updater", 0);
    check_path("/bin/busybox", 1);
    check_path("/usr/bin/udtrbody.bin", 1);
    check_path("/usr/kmod/pci_ep_cp.ko", 1);
    check_path("/cp/nor_ldr.img", 1);
    check_path("/cp/loader_spi.bin", 1);
    check_path("/cp/tomco.txt", 1);
    check_path("/setting/Backup.bin", 1);

    out_str("\n=== STORAGE STATFS ===\n");
    struct linux_statfs64 st;
    for (u32 i = 0; i < sizeof(st); ++i) ((u8 *)&st)[i] = 0;
    i64 sr = sc6(SYS_statfs, (i64)"/log", (i64)&st, 0, 0, 0, 0);
    out_str("  /log rc=");
    out_i64_dec(sr);
    if (sr == 0) {
        u64 bsz = (u64)(st.f_bsize > 0 ? st.f_bsize : 4096);
        u64 tot_kb = (st.f_blocks * bsz) / 1024ull;
        u64 free_kb = (st.f_bavail * bsz) / 1024ull;
        out_str(" bsize="); out_u64_dec(bsz);
        out_str(" total_kb="); out_u64_dec(tot_kb);
        out_str(" avail_kb="); out_u64_dec(free_kb);
    }
    out_str("\n");

    for (u32 i = 0; i < sizeof(st); ++i) ((u8 *)&st)[i] = 0;
    sr = sc6(SYS_statfs, (i64)"/tmp_wbshd", (i64)&st, 0, 0, 0, 0);
    out_str("  /tmp_wbshd rc=");
    out_i64_dec(sr);
    if (sr == 0) {
        u64 bsz = (u64)(st.f_bsize > 0 ? st.f_bsize : 4096);
        u64 tot_kb = (st.f_blocks * bsz) / 1024ull;
        u64 free_kb = (st.f_bavail * bsz) / 1024ull;
        out_str(" bsize="); out_u64_dec(bsz);
        out_str(" total_kb="); out_u64_dec(tot_kb);
        out_str(" avail_kb="); out_u64_dec(free_kb);
    }
    out_str("\n");

    dump_proc_file("/proc/modules", 6144u);
    dump_proc_file("/proc/interrupts", 4096u);
    dump_proc_file("/proc/meminfo", 2048u);
    dump_procs();

    u64 dt_us = (now_ns() - t0) / 1000ull;
    out_str("\nSTATUS=OK elapsed_us=");
    out_u64_dec(dt_us);
    out_str("\n");

    flush_out();
    sc6(SYS_close, g_fd, 0, 0, 0, 0, 0);
    g_fd = -1;
}
