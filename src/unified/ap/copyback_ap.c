/* Camera side of copyback.c: Fsys_* calls, its own thread, and a log in camera memory. */
#include "copyback.h"
#include "unified_shared.h"

extern void *dlsym(void *handle, const char *symbol);
/* card.inc */
int a1_card_quiet(void);
u32 a1_settings_rev(void);
void a1_card_moved(u32 from, u32 to);
/* unified_bus.c */
void a1_model_dropped(u32 group);
u32 a1_keep_wanted(void);
void a1_keep_set(u32 on);
void a1_keep_refused(u32 reason);

enum {
    SYS_openat = 56, SYS_close = 57, SYS_read = 63, SYS_write = 64, SYS_munmap = 215, SYS_mmap = 222,
    AT_FDCWD = -100, O_RDONLY = 0, O_WRONLY_CREAT_TRUNC_APPEND = 03101,
    CLOCK_BOOTTIME = 7, /* unlike CLOCK_MONOTONIC, counts time asleep */
};

static i64 sc6(i64 nr, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 x0 __asm__("x0") = a;
    register i64 x1 __asm__("x1") = b;
    register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d;
    register i64 x4 __asm__("x4") = e;
    register i64 x5 __asm__("x5") = f;
    register i64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
    return x0;
}

static struct {
    u32 (*mask)(void);
    u8 (*letter)(const char *device);
    i32 (*open)(const char *, void **, u32);
    i32 (*read)(void *, void *, i32);
    i32 (*write)(void *, const void *, i32);
    i32 (*flush)(void *);
    i32 (*close)(void *);
    i32 (*remove)(const char *);
    i32 (*rename)(const char *, const char *);
    i32 (*mkdir)(const char *);
} fs;
static i64 log_fd = -1;
/* Same names and order as a1_card_loader.c. */
static const char *const devices[6] = {
    "/nondev/rm3", "/nondev/rm2", "/dev/nvme0n1", "/dev/nvme1n1", "/dev/mmca", "/dev/mmcb",
};

static u64 ap_now(void *x) { (void)x; return ubus_clock_ns(CLOCK_BOOTTIME) / 1000000u; }
static void ap_sleep(void *x, u32 ms) { (void)x; ubus_sleep_us(ms * 1000u); }
static u32 ap_mask(void *x) { (void)x; return fs.mask(); }
static u32 ap_slot_letter(void *x, u32 slot) { (void)x; return slot - 1u < 6u ? fs.letter(devices[slot - 1u]) : 0; }
static u32 ap_slot(void *x, u32 letter) {
    for (u32 s = 1; s <= 6u; ++s) if (ap_slot_letter(x, s) == letter) return s;
    return 0;
}
static i32 ap_open(void *x, const char *p, void **h, u32 flags) { (void)x; return fs.open(p, h, flags); }
static i32 ap_read(void *x, void *h, void *b, i32 n) { (void)x; return fs.read(h, b, n); }
static i32 ap_write(void *x, void *h, const void *b, i32 n) { (void)x; return fs.write(h, b, n); }
static i32 ap_flush(void *x, void *h) { (void)x; return fs.flush(h); }
static i32 ap_close(void *x, void *h) { (void)x; return fs.close(h); }
static i32 ap_remove(void *x, const char *p) { (void)x; return fs.remove(p); }
static i32 ap_rename(void *x, const char *p, const char *n) { (void)x; return fs.rename(p, n); }
static i32 ap_mkdir(void *x, const char *p) { (void)x; return fs.mkdir(p); }
static int ap_quiet(void *x) { (void)x; return a1_card_quiet(); }
static u32 ap_rev(void *x) { (void)x; return a1_settings_rev(); }
static void ap_moved(void *x, u32 from, u32 to) { (void)x; a1_card_moved(from, to); }

static i64 read_text(const char *path, char *buf, i64 cap) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0;
    i64 n = sc6(SYS_read, fd, (i64)buf, cap - 1, 0, 0, 0);
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (n < 0) n = 0;
    buf[n] = 0;
    return n;
}
static u32 ap_usable(void *x) {
    (void)x;
    static const char key[] = "MemAvailable:";
    char text[1024];
    (void)read_text("/proc/meminfo", text, sizeof text);
    for (const char *p = text; *p; ++p) {
        u32 i = 0, v = 0;
        while (key[i] && p[i] == key[i]) ++i;
        if (key[i]) continue;
        for (p += i; *p == ' '; ++p) {}
        for (; *p >= '0' && *p <= '9'; ++p) v = v * 10u + (u32)(*p - '0');
        return v;
    }
    return 0;
}
static void *ap_map(void *x, size_t n) {
    (void)x;
    i64 p = sc6(SYS_mmap, 0, (i64)n, 3, 0x22, -1, 0); /* read-write, private, anonymous */
    return p < 0 && p > -4096 ? (void *)0 : (void *)p;
}
static void ap_unmap(void *x, void *p, size_t n) { (void)x; (void)sc6(SYS_munmap, (i64)p, (i64)n, 0, 0, 0, 0); }
static void ap_dropped(void *x, u32 group) { (void)x; a1_model_dropped(group); }
static void ap_refresh(void *x) { (void)x; uai_probe_card_now(); }
static u32 ap_wanted(void *x) { (void)x; return a1_keep_wanted(); }
static void ap_set(void *x, u32 on) { (void)x; a1_keep_set(on); }
static void ap_refused(void *x, u32 reason) { (void)x; a1_keep_refused(reason); }
static void ap_log(void *x, const char *line) {
    (void)x;
    i64 n = 0;
    while (line[n]) ++n;
    if (log_fd < 0) return;
    sc6(SYS_write, log_fd, (i64)line, n, 0, 0, 0);
    sc6(SYS_write, log_fd, (i64)"\n", 1, 0, 0, 0);
}

static void *copyback_thread(void *arg) {
    (void)arg;
    static const CbOps ops = {
        0, ap_now, ap_sleep, ap_mask, ap_slot, ap_slot_letter, ap_open, ap_read, ap_write, ap_flush, ap_close,
        ap_remove, ap_rename, ap_quiet, ap_rev, ap_moved, ap_usable, ap_map, ap_unmap,
        ap_mkdir, ap_dropped, ap_refresh, ap_wanted, ap_set, ap_refused, ap_log,
    };
    char drive[4];
    /* Not the loader's log: the sound code stops reading that once it reaches 512 bytes. */
    log_fd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-keepext.log", O_WRONLY_CREAT_TRUNC_APPEND, 0644, 0, 0);
    if (!read_text("/tmp_wbshd/a1-cardload.flag", drive, sizeof drive) || drive[0] < 'A' || drive[0] > 'Z')
        ap_log(0, "KEEPEXT 0 OFF drive unknown");
    else
        cb_run(&ops, (u32)drive[0]);
    if (log_fd >= 0) sc6(SYS_close, log_fd, 0, 0, 0, 0, 0);
    log_fd = -1;
    return 0;
}

void a1_copyback_start(void) {
    int (*create)(u64 *, const void *, void *(*)(void *), void *) =
        (int (*)(u64 *, const void *, void *(*)(void *), void *))dlsym(0, "pthread_create");
    int (*detach)(u64) = (int (*)(u64))dlsym(0, "pthread_detach");
    fs.mask = (u32 (*)(void))dlsym(0, "Fsys_GetMountDrives");
    fs.letter = (u8 (*)(const char *))dlsym(0, "Fsys_GetDriveLetter");
    fs.open = (i32 (*)(const char *, void **, u32))dlsym(0, "Fsys_Open");
    fs.read = (i32 (*)(void *, void *, i32))dlsym(0, "Fsys_Read");
    fs.write = (i32 (*)(void *, const void *, i32))dlsym(0, "Fsys_Write");
    fs.flush = (i32 (*)(void *))dlsym(0, "Fsys_Flush");
    fs.close = (i32 (*)(void *))dlsym(0, "Fsys_Close");
    fs.remove = (i32 (*)(const char *))dlsym(0, "Fsys_Remove");
    fs.rename = (i32 (*)(const char *, const char *))dlsym(0, "Fsys_Rename");
    fs.mkdir = (i32 (*)(const char *))dlsym(0, "Fsys_Mkdir");
    u64 tid = 0;
    if (!create || !detach || !fs.mask || !fs.letter || !fs.open || !fs.read || !fs.write || !fs.flush || !fs.close ||
        !fs.remove || !fs.rename || !fs.mkdir) return;
    if (!create(&tid, 0, copyback_thread, 0)) (void)detach(tid);
}
