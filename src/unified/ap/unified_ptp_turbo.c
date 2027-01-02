/*
 * ILCE-1 (gen-1) official 4.00 — Pure-RAM PC Remote USB 3.2 PTP Custom Opcode Bridge
 *
 * Intercepts libInfraRemote.so MrpwOperationsManager::Get() and
 * MtpRemotePcWorker::UnregisterPtpInfo() via their writable .got.plt slots
 * (outside GNU_RELRO) and appends two vendor PTP opcodes to libptp.so's
 * PTPW_OP_TABLE:
 *   - 0x92F0 (MYA1_GET_HMONI, dir=2 Cam->Host): live 60/90/120 Hz H_MONI UYVY + CNTPCT
 *   - 0x92F1 (MYA1_SET_AF,    dir=1 Host->Cam): 64 B AF proposal -> CP Page 1 (120 Hz AF)
 *
 * Zero flash writes, zero heap allocations, zero libc dependencies,
 * strict ILCE-1 4.00 instruction fingerprinting before any RAM write.
 */

#include <stdint.h>
#include "unified_ptp_turbo.h"
#include "../cp_ai_p1/p1_step3_abi.h"

extern void *memset(void *dst, int c, unsigned long n);
extern void *memcpy(void *dst, const void *src, unsigned long n);

#define RTLD_DEFAULT ((void *)0)
struct dl_info {
    const char *fname;
    void       *base;
    const char *sname;
    void       *saddr;
};
extern void *dlsym(void *handle, const char *symbol);
extern int   dladdr(const void *addr, struct dl_info *info);

/* Verified ILCE-1 (Gen-1) Official Firmware 4.00 libInfraRemote.so RVAs & Fingerprints */
enum {
    SYS_openat             = 56,
    SYS_close              = 57,
    SYS_read               = 63,
    SYS_futex              = 98,
    FUTEX_WAIT_PRIV        = 128,
    FUTEX_WAKE_PRIV        = 129,
    AT_FDCWD               = -100,
    O_RDONLY               = 0,

    REM_MRPW_GET_RVA       = 0x000E6540u, /* MrpwOperationsManager::Get() */
    REM_MRPW_GET_INSN0     = 0xA9BA7BFDu, /* stp x29, x30, [sp, #-0x60]! */
    REM_MRPW_GET_INSN1     = 0x910003FDu, /* mov x29, sp */
    REM_REG_INFO_RVA       = 0x000AA1ECu, /* MtpRemotePcWorker::RegisterPtpInfo() */
    REM_REG_INFO_INSN0     = 0xA9BE7BFDu, /* stp x29, x30, [sp, #-0x20]! */
    REM_UNREG_INFO_RVA     = 0x000AA224u, /* MtpRemotePcWorker::UnregisterPtpInfo() */
    REM_UNREG_INFO_INSN0   = 0xA9BE7BFDu, /* stp x29, x30, [sp, #-0x20]! */
    REM_WORKER_INFO_RVA    = 0x001551C8u, /* MtpRemotePcWorker::s_workerInfo (PTPW_INFO**) */

    /* Writable .got.plt slots in libInfraRemote.so (section .got.plt 0x150fe8..0x154980, outside RELRO) */
    REM_GOT_MRPW_GET_RVA   = 0x00154420u,
    REM_GOT_UNREG_INFO_RVA = 0x001531D8u,

    /* PTP container types & response codes */
    PTP_TYPE_DATA          = 2u,
    PTP_TYPE_RESPONSE      = 3u,
    PTP_RC_OK              = 0x2001u,
    PTP_RC_GENERAL_ERROR   = 0x2002u,
    PTP_RC_INVALID_PARAM   = 0x201Du,

    /* libptp.so PTPW_OP_TABLE direction values */
    PTPW_DIR_NONE          = 0u,
    PTPW_DIR_HOST_TO_CAM   = 1u,
    PTPW_DIR_CAM_TO_HOST   = 2u,

    TURBO_MAX_OPS          = 256u,
    TURBO_CLIENT_HOLD_NS   = 2000000000ull, /* 2.0 s exclusive CP proposal lease */
};

/* Exact libptp.so PTPW_OP_INFO layout (ptpm + 0x30, verified from ptpm_store_op_info 0x8774) */
typedef struct {
    u32 num_params;  /* +0x00 */
    u16 opcode;      /* +0x04 */
    u16 pad;         /* +0x06 */
    u32 trans_id;    /* +0x08 */
    u32 params[5];   /* +0x0C..+0x1F */
    u32 unk20;       /* +0x20 */
    u32 unk24;       /* +0x24 */
    u32 session_id;  /* +0x28 */
} PtpwOpInfo;

/* Exact libptp.so PTPW_OP_TABLE entry (32 bytes, verified from MrpwOperationsManager::Get 0xe6540) */
typedef int (*ptpw_cmd_fn)(const PtpwOpInfo *op, const u8 *raw_cmd, int raw_len);
typedef int (*ptpw_dat_fn)(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len, u8 *phys_buf);
typedef int (*ptpw_res_fn)(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len);

typedef struct {
    u16         opcode;    /* +0x00 */
    u16         pad;       /* +0x02 */
    u32         direction; /* +0x04 */
    ptpw_cmd_fn cmd_fn;    /* +0x08 */
    ptpw_dat_fn dat_fn;    /* +0x10 */
    ptpw_res_fn res_fn;    /* +0x18 */
} PtpwOpEntry;

typedef char ptpw_chk_entry[sizeof(PtpwOpEntry) == 32u ? 1 : -1];

typedef PtpwOpEntry *(*mrpw_get_fn)(void);
typedef void         (*mrpw_unreg_fn)(void);

static u64           g_rem_base          = 0ull;
static mrpw_get_fn   g_orig_mrpw_get     = 0;
static mrpw_unreg_fn g_orig_mrpw_unreg   = 0;
static u64           g_saved_got_get     = 0ull;
static u64           g_saved_got_unreg   = 0ull;
static PtpwOpEntry  *g_orig_op_table     = 0;
static volatile u32  g_hooked            = 0u;
static volatile u32  g_turbo_enabled     = 0u; /* Opt-in via Setup -> Extension -> USB Turbo AF */
static volatile u32  g_pc_remote_active  = 0u;
static volatile u32  g_suspended         = 0u;
static volatile u64  g_last_client_ns    = 0ull;
static volatile u32  g_turbo_prop_active = 0u;

static PtpwOpEntry   g_turbo_op_table[TURBO_MAX_OPS];

/* Single-transaction state (libptp.so processes one PTP transaction at a time sequentially) */
typedef struct {
    u16          mode;
    u16          res_code;
    u32          header_sent;
    u32          pix_off;
    u32          pix_total;
    u64          src_phys;
    u64          dma_t0_ns;
    u32          dma_us_acc;
    u32          zc_used;
    MyA1FrameHdr hdr;
} Tx92F0State;

typedef struct {
    u16 res_code;
    u16 pad;
    u32 applied_mode;
    u32 cp_diag_word;
    u32 rx_done;
} Rx92F1State;

static Tx92F0State g_tx;
static Rx92F1State g_rx;
static u32         g_last_dma_us  = 0u;
static u32         g_last_zc_ok   = 0u;
static u32         g_last_buf_4k  = 0u;
static volatile u32 g_snap_lock   = 0u;
static u64         g_hdr_snap_ns  = 0ull;
__attribute__((aligned(8))) static P1S3Header g_hdr_snap;

static inline void snap_lock(void) {
    while (__atomic_test_and_set(&g_snap_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void snap_unlock(void) {
    __atomic_clear(&g_snap_lock, __ATOMIC_RELEASE);
}

/* Non-blocking async CP AF mailbox: USB thread posts latest proposal (< 5 us) and wakes
 * uai_coord_thread via futex so UIPC + HUD never stall 0x92F0/0x92F1 USB throughput! */
static volatile u32   g_af_mbox_lock = 0u;
static volatile u32   g_af_mbox_seq  = 0u;
static u32            g_af_mbox_done = 0u;
static MyA1AfProposal g_af_mbox_req;
static volatile u32   g_last_applied_mode = 0u;
static u32            g_turbo_rt_ever_active = 0u;

static inline void mbox_lock(void) {
    while (__atomic_test_and_set(&g_af_mbox_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void mbox_unlock(void) {
    __atomic_clear(&g_af_mbox_lock, __ATOMIC_RELEASE);
}

static inline i64 sc6_local(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5);

static inline void mbox_wake_worker(void) {
    __atomic_fetch_add(&g_af_mbox_seq, 1u, __ATOMIC_RELEASE);
    (void)sc6_local(SYS_futex, (i64)&g_af_mbox_seq, FUTEX_WAKE_PRIV, 0x7FFFFFFF, 0, 0, 0);
}

static void enqueue_af_proposal(const MyA1AfProposal *req) {
    mbox_lock();
    g_af_mbox_req = *req;
    mbox_unlock();
    mbox_wake_worker();
}

static inline void wr_le16(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
}
static inline void wr_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
    p[2] = (u8)((v >> 16) & 0xFFu);
    p[3] = (u8)((v >> 24) & 0xFFu);
}
static inline u32 rd_u32_mem(u64 addr) {
    return *(const volatile u32 *)(uintptr_t)addr;
}

static inline i64 sc6_local(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

static int parse_hex_u64(const char *s, u64 *out) {
    u64 v = 0ull;
    int digits = 0;
    while (*s) {
        char c = *s++;
        u64 d;
        if (c >= '0' && c <= '9') d = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (u64)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
        ++digits;
    }
    if (digits < 6) return 0;
    *out = v;
    return 1;
}

static int str_contains(const char *hay, u32 hay_len, const char *needle, u32 nlen) {
    if (nlen == 0u || hay_len < nlen) return 0;
    for (u32 i = 0u; i + nlen <= hay_len; ++i) {
        u32 j = 0u;
        while (j < nlen && hay[i + j] == needle[j]) ++j;
        if (j == nlen) return 1;
    }
    return 0;
}

/* Locate libInfraRemote.so load base via /proc/self/maps (works even if dlopen'd late or RTLD_LOCAL) */
static u64 find_libinfraremote_base_maps(void) {
    i64 fd = sc6_local(SYS_openat, AT_FDCWD, (i64)"/proc/self/maps", O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0ull;
    static const char kName[] = "/libInfraRemote.so";
    char buf[4096];
    char line[320];
    u32 lpos = 0u;
    u64 found = 0ull;
    for (;;) {
        i64 n = sc6_local(SYS_read, fd, (i64)buf, (i64)sizeof(buf), 0, 0, 0);
        if (n <= 0) break;
        for (i64 i = 0; i < n; ++i) {
            char c = buf[i];
            if (c == '\n') {
                line[lpos] = '\0';
                /* Match first r-xp mapping with file offset 00000000 */
                if (str_contains(line, lpos, kName, (u32)(sizeof(kName) - 1u)) &&
                    str_contains(line, lpos, " r-xp 00000000 ", 15u)) {
                    u64 b = 0ull;
                    if (parse_hex_u64(line, &b) && (b & 0xFFFull) == 0ull) {
                        found = b;
                        break;
                    }
                }
                lpos = 0u;
            } else if (lpos + 1u < sizeof(line)) {
                line[lpos++] = c;
            }
        }
        if (found) break;
    }
    sc6_local(SYS_close, fd, 0, 0, 0, 0, 0);
    return found;
}

static inline void touch_client_lease(void) {
    u64 now = ubus_clock_ns(1 /* CLOCK_MONOTONIC */);
    if (now) __atomic_store_n(&g_last_client_ns, now, __ATOMIC_RELEASE);
}

static int ensure_cp_ready_for_turbo(void) {
    if (__atomic_load_n(&g_suspended, __ATOMIC_ACQUIRE)) return 0;
    if (!ubus_dma_is_ready()) return 0;
    u32 cp_ready = 0u;
    uai_turbo_get_cam_diag(&cp_ready, 0, 0, 0, 0);
    return cp_ready ? 1 : 0;
}

/* ==================== 0x92F0: MYA1_GET_HMONI (TX Cam -> Host) ==================== */

static int turbo_92f0_cmd(const PtpwOpInfo *op, const u8 *raw_cmd, int raw_len) {
    (void)raw_cmd;
    (void)raw_len;
    touch_client_lease();
    __atomic_store_n(&g_pc_remote_active, 1u, __ATOMIC_RELEASE);

    memset(&g_tx, 0, sizeof(g_tx));
    g_tx.res_code = PTP_RC_OK;

    u32 raw_p0   = (op && op->num_params >= 1u) ? op->params[0] : 0u;
    u32 mode     = raw_p0 & 0xFFu;
    u32 skip_dup = (raw_p0 & MYA1_GET_FL_SKIP_DUP) ? 1u : 0u;
    u32 last_seq = (op && op->num_params >= 2u) ? op->params[1] : 0u;
    if (mode > 2u) {
        g_tx.res_code = PTP_RC_INVALID_PARAM;
        mode = 0u;
    }
    g_tx.mode = (u16)mode;

    /* Optional zero-overhead AF piggyback packed in params[2..4] of 0x92F0!
     * Delivered asynchronously on uai_coord_thread while sen_dma + USB 3.2 stream pixels. */
    if (op && op->num_params >= 5u && (op->params[4] & MYA1_AF_FL_ACTIVE) != 0u) {
        u32 p2 = op->params[2];
        u32 p3 = op->params[3];
        u32 p4 = op->params[4];
        u16 cx = (u16)(p2 & 0xFFFFu);
        u16 cy = (u16)((p2 >> 16) & 0xFFFFu);
        u16 bw = (u16)(p3 & 0xFFFFu);
        u16 bh = (u16)((p3 >> 16) & 0xFFFFu);
        if (bw < 16u) bw = 76u;
        if (bh < 16u) bh = 60u;
        u16 hw = (u16)(bw >> 1), hh = (u16)(bh >> 1);
        MyA1AfProposal pb;
        memset(&pb, 0, sizeof(pb));
        pb.magic    = MYA1_AF_MAGIC;
        pb.version  = MYA1_PROTO_VERSION;
        pb.flags    = (u16)(p4 & 0xFFu);
        pb.cx       = cx;
        pb.cy       = cy;
        pb.x0       = (cx > hw) ? (u16)(cx - hw) : 0u;
        pb.y0       = (cy > hh) ? (u16)(cy - hh) : 0u;
        pb.x1       = (u16)(cx + hw);
        pb.y1       = (u16)(cy + hh);
        pb.score    = 880u;
        pb.af_kind  = (u16)P1S3_TGT_BODY;
        pb.class_id = (u16)P1S3_CLS_HUMAN;
        pb.step_x   = (int8_t)((p4 >> 8) & 0xFFu);
        pb.step_y   = (int8_t)((p4 >> 16) & 0xFFu);
        pb.track_id = ((p4 >> 24) & 0xFFu) | 1u;
        enqueue_af_proposal(&pb);
    }

    MyA1FrameHdr *fh = &g_tx.hdr;
    fh->magic   = MYA1_FRAME_MAGIC;
    fh->version = MYA1_PROTO_VERSION;
    fh->mode    = (u16)mode;
    fh->pixfmt  = (mode >= 1u) ? 2u : 1u; /* 2 = UYVY starting at +116 payload (+128 container, 64B aligned for zero-copy DMA!) */

    u32 cp_ready = 0u, af_in_foc = 0u, s1_s2 = 0u, foc_info = 0u, orient = 0u;
    int bus_ok = ensure_cp_ready_for_turbo();
    uai_turbo_get_cam_diag(&cp_ready, &af_in_foc, &s1_s2, &foc_info, &orient);

    u32 sf = 0u;
    if (bus_ok)   sf |= MYA1_SF_DMA_READY;
    if (cp_ready) sf |= MYA1_SF_CP_P1_READY;
    if (af_in_foc) sf |= MYA1_SF_AF_IN_FOCUS;
    if (s1_s2)    sf |= MYA1_SF_S1_OR_S2;
    if (uai_turbo_h10_is_armed()) sf |= MYA1_SF_H10_ARMED;
    fh->focus_info = (u16)(foc_info & 0xFFFFu);
    /* Pack live DMA perf telemetry in upper bits of cam_orient:
     * b0..1=orient(0..3), b2=zc_ok, b4..15=buf_cap_4kb(0..4095 -> up to 16 MiB), b16..31=last_dma_us */
    fh->cam_orient = (orient & 3u) |
                     ((g_last_zc_ok & 1u) << 2) |
                     ((g_last_buf_4k & 0xFFFu) << 4) |
                     ((g_last_dma_us & 0xFFFFu) << 16);

    int hdr_ok = 0;
    P1S3Header local_hdr;
    memset(&local_hdr, 0, sizeof(local_hdr));
    if (bus_ok && cp_ready) {
        /* If client passed last_seq on a frame fetch:
         * - With MYA1_GET_FL_SKIP_DUP: fast-poll <= 2.0 ms (ZERO 4 ms Linux jiffy sleep!), then return
         *   64 B header-only (MYA1_SF_DUP) so USB never stalls 10 ms or wastes 545 KB DMA on duplicates.
         * - Legacy client (no SKIP_DUP): fast-poll <= 2.5 ms, then short sleep up to 10 ms. */
        u64 wait_t0 = ubus_clock_ns(1);
        u64 fast_cap = skip_dup ? 2000000ull : 2500000ull;
        u64 total_cap = skip_dup ? 2000000ull : 10000000ull;
        u32 max_wait = (mode >= 1u && last_seq != 0u) ? (skip_dup ? 16u : 40u) : 1u;
        for (u32 iter = 0u; iter < max_wait; ++iter) {
            if (ubus_read_cp_ro(P1S3_HDR_VA, (u8 *)&local_hdr, P1S3_HDR_SIZE) &&
                local_hdr.magic == P1S3_MAGIC) {
                hdr_ok = 1;
                u64 snap_t = ubus_clock_ns(1);
                snap_lock();
                g_hdr_snap = local_hdr;
                g_hdr_snap_ns = snap_t;
                snap_unlock();
                if (local_hdr.latest.seq != last_seq) break;
            }
            if (iter + 1u >= max_wait) break;
            u64 now = ubus_clock_ns(1);
            if (!now) { if (!skip_dup) ubus_sleep_us(200u); else break; continue; }
            if (wait_t0 && now >= wait_t0 && (now - wait_t0) >= total_cap) break;
            if (wait_t0 && now >= wait_t0 && (now - wait_t0) < fast_cap) {
                u64 target = now + 150000ull;
                while (ubus_clock_ns(1) < target) {
                    __asm__ volatile("yield" ::: "memory");
                }
            } else {
                ubus_sleep_us(200u);
            }
        }
    }

    if (hdr_ok) {
        const P1S3HistSlot *lat = &local_hdr.latest;
        if (lat->is_movie)              sf |= MYA1_SF_IS_MOVIE;
        if (local_hdr.rt.rt_area_mode)  sf |= MYA1_SF_RT_AREA_MODE;
        if (local_hdr.rt.rt_active)     sf |= MYA1_SF_RT_ACTIVE;

        fh->moni_seq     = lat->seq;
        fh->capture_tick = lat->capture_tick;
        fh->rt_gen       = local_hdr.rt.cp_generation;
        fh->rt_stock_id  = local_hdr.rt.rt_stock_id;
        fh->rt_raw_x     = local_hdr.rt.raw_x;
        fh->rt_raw_y     = local_hdr.rt.raw_y;
        fh->rt_raw_w     = local_hdr.rt.raw_w;
        fh->rt_raw_h     = local_hdr.rt.raw_h;
        fh->af_r2_inj    = (u16)(local_hdr.af_r2_injected & 0xFFFFu);
        fh->af_hu_inj    = (u16)(local_hdr.af_hu_injected & 0xFFFFu);
        fh->rt_af_inj    = (u16)(local_hdr.rt.rt_af_applied & 0xFFFFu);

        if (mode == 0u) {
            fh->width  = lat->l0_w ? lat->l0_w : 640u;
            fh->height = lat->l0_h ? lat->l0_h : 426u;
            fh->stride = lat->l0_stride ? lat->l0_stride : fh->width;
            if (lat->seq != 0u && lat->l1_phys >= 0x100000000ull) sf |= MYA1_SF_FRAME_OK;
        } else if (skip_dup && last_seq != 0u && lat->seq == last_seq) {
            /* No new H_MONI VSync yet: reply with 64 B header only (0 B DMA) so USB stays free for AF! */
            fh->width      = (mode == 2u) ? lat->l0_w : lat->l1_w;
            fh->height     = (mode == 2u) ? lat->l0_h : lat->l1_h;
            fh->stride     = (mode == 2u) ? lat->l0_stride : lat->l1_stride;
            fh->pixfmt     = 1u;
            fh->data_bytes = 0u;
            sf |= MYA1_SF_DUP;
        } else {
            u64 phys   = (mode == 2u) ? lat->l0_phys   : lat->l1_phys;
            u16 w      = (mode == 2u) ? lat->l0_w      : lat->l1_w;
            u16 h      = (mode == 2u) ? lat->l0_h      : lat->l1_h;
            u16 stride = (mode == 2u) ? lat->l0_stride : lat->l1_stride;
            if (stride < w) stride = w;
            u32 max_w  = (mode == 2u) ? 768u : 400u;
            u32 max_h  = (mode == 2u) ? 512u : 280u;
            if (phys >= 0x100000000ull && (phys & 63ull) == 0ull &&
                w >= 160u && w <= max_w && h >= 100u && h <= max_h && stride <= max_w) {
                u32 bytes = (u32)h * (u32)stride * 2u;
                if (bytes > 0u && bytes <= 786432u) {
                    fh->width      = w;
                    fh->height     = h;
                    fh->stride     = stride;
                    fh->data_bytes = bytes;
                    g_tx.src_phys  = phys;
                    g_tx.pix_total = bytes;
                    sf |= MYA1_SF_FRAME_OK;
                }
            }
        }
    }

    fh->status_flags = sf;
    return 0;
}

static int turbo_92f0_dat(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len, u8 *phys_buf) {
    if (!buf || !out_len || buf_cap < 128) return (int)PTP_RC_GENERAL_ERROR;
    g_last_buf_4k = (u32)buf_cap >> 12;

    u32 pos = 0u;
    if (!g_tx.header_sent) {
        u32 hdr_bytes = (g_tx.hdr.pixfmt == 2u && g_tx.pix_total > 0u) ? 116u : (u32)sizeof(MyA1FrameHdr);
        u32 total_container = 12u + hdr_bytes + g_tx.pix_total;
        wr_le32(buf + 0u, total_container);
        wr_le16(buf + 4u, (u16)PTP_TYPE_DATA);
        wr_le16(buf + 6u, op ? op->opcode : (u16)MYA1_PTP_OP_GET_HMONI);
        wr_le32(buf + 8u, op ? op->trans_id : 0u);
        memcpy(buf + 12u, &g_tx.hdr, sizeof(MyA1FrameHdr));
        if (hdr_bytes > (u32)sizeof(MyA1FrameHdr)) {
            memset(buf + 12u + sizeof(MyA1FrameHdr), 0, hdr_bytes - sizeof(MyA1FrameHdr));
        }
        pos = 12u + hdr_bytes; /* 128 B = exact 64B aligned when pixfmt == 2! */
        g_tx.header_sent = 1u;
    }

    u64 t0 = ubus_clock_ns(1);
    u64 dst_phys_base = (u64)(uintptr_t)phys_buf;
    u32 dmm_sz = ubus_dmm_size();
    u32 max_dma = (dmm_sz > 128u) ? (dmm_sz - 128u) : 0u;

    while (g_tx.pix_off < g_tx.pix_total && pos < (u32)buf_cap) {
        u32 rem_pix = g_tx.pix_total - g_tx.pix_off;
        u32 rem_buf = (u32)buf_cap - pos;
        u32 want = (rem_pix < rem_buf) ? rem_pix : rem_buf;
        if (!g_tx.src_phys) {
            memset(buf + pos, 0, want);
            pos += want;
            g_tx.pix_off += want;
            continue;
        }

        /* Fast zero-copy path: hardware sen_dma directly from CP H_MONI -> USB DMM phys_buf!
         * Try single-shot full-frame burst first (e.g. 545 KB L0 in 1 DMA!), falling back to 256 KB chunks. */
        u64 src_addr = g_tx.src_phys + (u64)g_tx.pix_off;
        u64 dst_addr = dst_phys_base + (u64)pos;
        u32 zc_len = want & ~63u;
        if (zc_len > 0u && dst_phys_base >= 0x400000000ull && dst_phys_base < 0x500000000ull &&
            (src_addr & 63ull) == 0ull && (dst_addr & 63ull) == 0ull) {
            if (ubus_dma_phys_to_phys(src_addr, dst_addr, zc_len)) {
                g_tx.zc_used = 1u;
                pos += zc_len;
                g_tx.pix_off += zc_len;
                continue;
            }
            if (zc_len > 262144u && ubus_dma_phys_to_phys(src_addr, dst_addr, 262144u)) {
                g_tx.zc_used = 1u;
                pos += 262144u;
                g_tx.pix_off += 262144u;
                continue;
            }
        }

        /* Fallback staging path (e.g. unaligned tail or PTP-IP with phys_buf == NULL) */
        if (max_dma == 0u) {
            memset(buf + pos, 0, want);
            pos += want;
            g_tx.pix_off += want;
            continue;
        }
        if (want > max_dma) want = max_dma;
        u64 base = src_addr & ~63ull;
        u32 lead = (u32)(src_addr - base);
        u32 aligned_len = (lead + want + 63u) & ~63u;
        if (aligned_len > dmm_sz) {
            want = (dmm_sz - lead) & ~63u;
            if (want == 0u) break;
            aligned_len = (lead + want + 63u) & ~63u;
        }
        if (!ubus_dma_phys_to_buf_off(base, lead, buf + pos, want, aligned_len)) {
            memset(buf + pos, 0, want);
        }
        pos += want;
        g_tx.pix_off += want;
    }

    u64 t1 = ubus_clock_ns(1);
    if (t1 > t0) g_tx.dma_us_acc += (u32)((t1 - t0) / 1000ull);
    if (g_tx.pix_off >= g_tx.pix_total && g_tx.pix_total > 0u) {
        g_last_dma_us = g_tx.dma_us_acc;
        g_last_zc_ok  = g_tx.zc_used;
    }

    *out_len = (int)pos;
    return 0;
}

static int turbo_92f0_res(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len) {
    if (!buf || !out_len || buf_cap < 12) return (int)PTP_RC_GENERAL_ERROR;
    wr_le32(buf + 0u, 12u);
    wr_le16(buf + 4u, (u16)PTP_TYPE_RESPONSE);
    wr_le16(buf + 6u, g_tx.res_code);
    wr_le32(buf + 8u, op ? op->trans_id : 0u);
    *out_len = 12;
    return 0;
}

/* ==================== 0x92F1: MYA1_SET_AF (RX Host -> Cam) ==================== */

static int turbo_92f1_cmd(const PtpwOpInfo *op, const u8 *raw_cmd, int raw_len) {
    (void)op;
    (void)raw_cmd;
    (void)raw_len;
    touch_client_lease();
    __atomic_store_n(&g_pc_remote_active, 1u, __ATOMIC_RELEASE);
    memset(&g_rx, 0, sizeof(g_rx));
    g_rx.res_code = PTP_RC_OK;
    return 0;
}

static void apply_af_proposal_worker(const MyA1AfProposal *in_req) {
    if (!in_req || !ensure_cp_ready_for_turbo()) {
        __atomic_store_n(&g_last_applied_mode, 3u, __ATOMIC_RELEASE);
        return;
    }
    MyA1AfProposal req = *in_req;
    if ((req.flags & MYA1_AF_FL_ACTIVE) == 0u) {
        (void)uai_turbo_publish_proposal(0u, 0u, 0ull, 0u, 0u, 0u,
                                         0u, 0u, 0u, 0u, 0u, 0u,
                                         320u, 213u, 640u, 426u, 0, 0,
                                         0u, 0u, 0u, 1);
        (void)uai_turbo_h10_step(0u, 0u, 0u, 0u, 0u, 0ull,
                                 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0, 0, 1);
        g_turbo_rt_ever_active = 0u;
        __atomic_store_n(&g_turbo_prop_active, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&g_last_applied_mode, 0u, __ATOMIC_RELEASE);
        uhud_publish_ai(0, 0);
        return;
    }

    /* Reuse very fresh CP header (< 12 ms old) only outside RT area mode; in Tracking:*
     * always read fresh P1S3_HDR_VA (~0.1 ms DMA) so H8/H9 rt_stock_id & H10 raw_x/raw_y are exact! */
    P1S3Header hdr;
    u64 now_ns = ubus_clock_ns(1);
    int hdr_ok = 0;
    int snap_fresh = 0;
    snap_lock();
    if (g_hdr_snap.magic == P1S3_MAGIC && g_hdr_snap_ns && now_ns >= g_hdr_snap_ns &&
        (now_ns - g_hdr_snap_ns) < 12000000ull && !g_hdr_snap.rt.rt_area_mode) {
        hdr = g_hdr_snap;
        snap_fresh = 1;
    }
    snap_unlock();
    if (snap_fresh) {
        hdr_ok = 1;
    } else if (ubus_read_cp_ro(P1S3_HDR_VA, (u8 *)&hdr, P1S3_HDR_SIZE) && hdr.magic == P1S3_MAGIC) {
        snap_lock();
        g_hdr_snap = hdr;
        g_hdr_snap_ns = now_ns;
        snap_unlock();
        hdr_ok = 1;
    }

    u32 moni_seq = req.moni_seq;
    u64 cap_tick = req.capture_tick;
    if ((!moni_seq || !cap_tick) && hdr_ok) {
        moni_seq = hdr.latest.seq;
        cap_tick = hdr.latest.capture_tick;
    }

    u16 ref_l0_w = req.ref_l0_w ? req.ref_l0_w : (hdr_ok && hdr.latest.l0_w ? hdr.latest.l0_w : 640u);
    u16 ref_l0_h = req.ref_l0_h ? req.ref_l0_h : (hdr_ok && hdr.latest.l0_h ? hdr.latest.l0_h : 426u);
    u16 ref_l1_w = req.ref_l1_w ? req.ref_l1_w : (hdr_ok && hdr.latest.l1_w ? hdr.latest.l1_w : 320u);
    u16 ref_l1_h = req.ref_l1_h ? req.ref_l1_h : (hdr_ok && hdr.latest.l1_h ? hdr.latest.l1_h : 213u);

    u16 x0 = req.x0, y0 = req.y0, x1 = req.x1, y1 = req.y1;
    if (x1 > ref_l0_w) x1 = ref_l0_w;
    if (y1 > ref_l0_h) y1 = ref_l0_h;
    if (x0 >= x1) {
        if (x1 >= 2u) x0 = (u16)(x1 - 2u);
        else { x0 = 0u; x1 = 2u; }
    }
    if (y0 >= y1) {
        if (y1 >= 2u) y0 = (u16)(y1 - 2u);
        else { y0 = 0u; y1 = 2u; }
    }
    u16 cx = req.cx, cy = req.cy;
    if (cx >= ref_l0_w) cx = (u16)((x0 + x1) >> 1);
    if (cy >= ref_l0_h) cy = (u16)((y0 + y1) >> 1);

    u32 cls = (req.class_id >= 1u && req.class_id <= 7u) ? (u32)req.class_id : P1S3_CLS_HUMAN;
    u16 kind = (req.af_kind >= 1u && req.af_kind <= 3u) ? req.af_kind : (u16)P1S3_TGT_BODY;
    u16 score = req.score;
    if (score < 350u) score = 350u;
    if (score > 1000u) score = 1000u;

    int8_t sx = req.step_x;
    int8_t sy = req.step_y;
    if (sx < -14) sx = -14;
    if (sx > 14)  sx = 14;
    if (sy < -14) sy = -14;
    if (sy > 14)  sy = 14;

    u32 ovr = (req.flags & MYA1_AF_FL_OVERRIDE) ? P1S3_PF_OVERRIDE_STOCK : 0u;
    int use_rt = (hdr_ok && hdr.rt.rt_active && hdr.rt.cp_generation != 0u &&
                  (req.flags & MYA1_AF_FL_ALLOW_RT) != 0u &&
                  ref_l0_w == 640u && ref_l0_h == 426u) ? 1 : 0;

    /* Update camera EVF/LCD HUD IMMEDIATELY (before UIPC round-trips!) ONLY in plain Wide mode
     * (never in Tracking:* where Sony draws its own native white/green RT tracking box!). */
    int in_rt_area = (hdr_ok && hdr.rt.rt_area_mode) ? 1 : 0;
    if (!use_rt && !in_rt_area && (req.flags & MYA1_AF_FL_ALLOW_WIDE) != 0u) {
        u32 af_in_foc = 0u, orient = 0u;
        uai_turbo_get_cam_diag(0, &af_in_foc, 0, 0, &orient);
        i32 ldx = (i32)sx * 3;
        i32 ldy = (i32)sy * 3;
        i32 hx0 = (i32)x0 + ldx, hy0 = (i32)y0 + ldy;
        i32 hx1 = (i32)x1 + ldx, hy1 = (i32)y1 + ldy;
        if (hx0 < 0) { hx1 -= hx0; hx0 = 0; }
        if (hy0 < 0) { hy1 -= hy0; hy0 = 0; }
        if (hx1 > (i32)ref_l0_w) { hx0 -= (hx1 - (i32)ref_l0_w); hx1 = (i32)ref_l0_w; }
        if (hy1 > (i32)ref_l0_h) { hy0 -= (hy1 - (i32)ref_l0_h); hy1 = (i32)ref_l0_h; }
        if (hx0 < 0) hx0 = 0;
        if (hy0 < 0) hy0 = 0;
        UnifiedHudAiOverlay ov;
        memset(&ov, 0, sizeof(ov));
        ov.mode           = UHUD_MODE_AF_BODY;
        ov.l1_w           = ref_l1_w;
        ov.l1_h           = ref_l1_h;
        ov.body_on        = 1u;
        ov.body_box[0]    = (u16)((u32)hx0 >> 1);
        ov.body_box[1]    = (u16)((u32)hy0 >> 1);
        ov.body_box[2]    = (u16)((u32)hx1 >> 1);
        ov.body_box[3]    = (u16)((u32)hy1 >> 1);
        ov.box_is_primary = 1u;
        ov.af_in_focus    = af_in_foc ? 1u : 0u;
        ov.fast_on        = 1u;
        ov.source_seq     = moni_seq;
        ov.cam_rot        = orient & 3u;
        ov.rt_observed_ns = now_ns;
        ov.wide_until_ns  = af_in_foc ? (now_ns + 250000000ull) : 0ull;
        uhud_publish_ai(&ov, 0);
    } else if (use_rt) {
        uhud_publish_ai(0, 0);
    }

    int ok = 0;
    u32 applied = 0u;
    if (use_rt) {
        g_turbo_rt_ever_active = 1u;
        if (x1 >= 640u) x1 = 639u;
        if (y1 >= 426u) y1 = 425u;
        if (x0 >= x1) x0 = (x1 >= 2u) ? (u16)(x1 - 2u) : 0u;
        if (y0 >= y1) y0 = (y1 >= 2u) ? (u16)(y1 - 2u) : 0u;
        cx = (u16)((x0 + x1) >> 1);
        cy = (u16)((y0 + y1) >> 1);

        u32 rt_gen = (req.rt_gen != 0u && req.rt_gen == hdr.rt.cp_generation) ? req.rt_gen : hdr.rt.cp_generation;
        u32 rt_nid = (req.rt_stock_id != 0u && req.rt_gen == hdr.rt.cp_generation) ? req.rt_stock_id : hdr.rt.rt_stock_id;
        u32 rt_sub = req.track_id ? req.track_id : 1u;
        u32 pflags = P1S3_PF_RT | P1S3_PF_AF_EN | ovr;
        ok = uai_turbo_publish_proposal(pflags, moni_seq, cap_tick, cls, kind, score,
                                        x0, y0, x1, y1, cx, cy,
                                        ref_l1_w, ref_l1_h, ref_l0_w, ref_l0_h,
                                        0, 0, rt_gen, rt_nid, rt_sub, 0);
        /* Event-driven H10 STAPLE re-anchor: pulls Sony's native 120 Hz STAPLE template
         * right back onto our phone NPU target whenever STAPLE drifts outside (x0..x1, y0..y1)! */
        (void)uai_turbo_h10_step(hdr.rt.rt_area_mode, hdr.rt.rt_active, hdr.rt.cp_generation,
                                 hdr.rt.raw_x, hdr.rt.raw_y, cap_tick,
                                 cx, cy, x0, y0, x1, y1, ref_l0_w, ref_l0_h,
                                 ovr != 0u, 0, 0);
        applied = ok ? 2u : 3u;
    } else if (hdr_ok && hdr.rt.rt_area_mode && (req.flags & MYA1_AF_FL_ALLOW_RT) != 0u) {
        /* In Tracking:* mode while native STAPLE is lost or dropped to green dots (rt_active==0):
         * arm H10 RESCUE/REVIVE so Sony's native 120 Hz STAPLE immediately snaps back onto target! */
        int h10_ok = uai_turbo_h10_step(hdr.rt.rt_area_mode, 0u, 0u,
                                        hdr.rt.raw_x, hdr.rt.raw_y, cap_tick,
                                        cx, cy, x0, y0, x1, y1, ref_l0_w, ref_l0_h,
                                        ovr != 0u, g_turbo_rt_ever_active ? 1 : 0, 0);
        if ((req.flags & MYA1_AF_FL_ALLOW_WIDE) != 0u) {
            u32 pflags = P1S3_PF_AF_EN | P1S3_PF_GUIDE_EN |
                         P1S3_PF_RING_BIRD_ANIM | P1S3_PF_RING_HUMAN | ovr;
            ok = uai_turbo_publish_proposal(pflags, moni_seq, cap_tick, cls, kind, score,
                                            x0, y0, x1, y1, cx, cy,
                                            ref_l1_w, ref_l1_h, ref_l0_w, ref_l0_h,
                                            sx, sy, 0u, 0u, 0u, 0);
        }
        applied = (ok || h10_ok) ? 1u : 3u;
    } else if ((req.flags & MYA1_AF_FL_ALLOW_WIDE) != 0u) {
        g_turbo_rt_ever_active = 0u;
        (void)uai_turbo_h10_step(0u, 0u, 0u, 0u, 0u, 0ull,
                                 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0, 0, 1);
        u32 pflags = P1S3_PF_AF_EN | P1S3_PF_GUIDE_EN |
                     P1S3_PF_RING_BIRD_ANIM | P1S3_PF_RING_HUMAN | ovr;
        ok = uai_turbo_publish_proposal(pflags, moni_seq, cap_tick, cls, kind, score,
                                        x0, y0, x1, y1, cx, cy,
                                        ref_l1_w, ref_l1_h, ref_l0_w, ref_l0_h,
                                        sx, sy, 0u, 0u, 0u, 0);
        applied = ok ? 1u : 3u;
    } else {
        g_turbo_rt_ever_active = 0u;
        (void)uai_turbo_h10_step(0u, 0u, 0u, 0u, 0u, 0ull,
                                 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0, 0, 1);
    }
    __atomic_store_n(&g_last_applied_mode, applied, __ATOMIC_RELEASE);

    if (ok) {
        __atomic_store_n(&g_turbo_prop_active, 1u, __ATOMIC_RELEASE);
    }
}

/* Called by uai_coord_thread while Turbo USB client is active: wakes in < 50 us on AF job! */
void uptp_service_async_af(void) {
    u32 seq = __atomic_load_n(&g_af_mbox_seq, __ATOMIC_ACQUIRE);
    if (seq == g_af_mbox_done) {
        struct { i64 sec; i64 nsec; } ts = { 0, 15000000 }; /* 15 ms relative timeout */
        (void)sc6_local(SYS_futex, (i64)&g_af_mbox_seq, FUTEX_WAIT_PRIV, (i64)seq, (i64)&ts, 0, 0);
        seq = __atomic_load_n(&g_af_mbox_seq, __ATOMIC_ACQUIRE);
        if (seq == g_af_mbox_done) return;
    }
    MyA1AfProposal req;
    mbox_lock();
    req = g_af_mbox_req;
    g_af_mbox_done = __atomic_load_n(&g_af_mbox_seq, __ATOMIC_ACQUIRE);
    mbox_unlock();
    apply_af_proposal_worker(&req);
}

static int turbo_92f1_dat(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len, u8 *phys_buf) {
    (void)op;
    (void)buf_cap;
    (void)phys_buf;
    if (g_rx.rx_done) return 0;
    g_rx.rx_done = 1u;

    if (!buf || !out_len || *out_len < (int)(12u + sizeof(MyA1AfProposal))) {
        g_rx.res_code = PTP_RC_INVALID_PARAM;
        return 0;
    }

    MyA1AfProposal req;
    memcpy(&req, buf + 12u, sizeof(req));
    if (req.magic != MYA1_AF_MAGIC || req.version != MYA1_PROTO_VERSION) {
        g_rx.res_code = PTP_RC_INVALID_PARAM;
        return 0;
    }

    if (!ensure_cp_ready_for_turbo()) {
        g_rx.applied_mode = 3u; /* cp_not_ready */
        return 0;
    }

    /* Post asynchronously to uai_coord_thread (< 5 us!) so USB thread NEVER blocks on UIPC or HUD lock! */
    enqueue_af_proposal(&req);

    P1S3Header snap;
    snap_lock();
    snap = g_hdr_snap;
    snap_unlock();

    if ((req.flags & MYA1_AF_FL_ACTIVE) == 0u) {
        g_rx.applied_mode = 0u;
    } else if (snap.magic == P1S3_MAGIC && snap.rt.rt_active &&
               (req.flags & MYA1_AF_FL_ALLOW_RT) != 0u) {
        g_rx.applied_mode = 2u;
    } else if ((req.flags & MYA1_AF_FL_ALLOW_WIDE) != 0u) {
        g_rx.applied_mode = 1u;
    } else {
        g_rx.applied_mode = __atomic_load_n(&g_last_applied_mode, __ATOMIC_ACQUIRE);
    }

    if (snap.magic == P1S3_MAGIC) {
        u32 inj = (snap.af_r2_injected + snap.af_hu_injected + snap.rt.rt_af_applied) & 0xFFFFu;
        g_rx.cp_diag_word = inj | ((snap.rt.rt_active ? 1u : 0u) << 16) |
                            ((snap.rt.rt_area_mode ? 1u : 0u) << 17);
    }
    return 0;
}

static int turbo_92f1_res(const PtpwOpInfo *op, u8 *buf, int buf_cap, int *out_len) {
    if (!buf || !out_len || buf_cap < 20) return (int)PTP_RC_GENERAL_ERROR;
    wr_le32(buf + 0u, 20u);
    wr_le16(buf + 4u, (u16)PTP_TYPE_RESPONSE);
    wr_le16(buf + 6u, g_rx.res_code);
    wr_le32(buf + 8u, op ? op->trans_id : 0u);
    wr_le32(buf + 12u, g_rx.applied_mode);
    wr_le32(buf + 16u, g_rx.cp_diag_word);
    *out_len = 20;
    return 0;
}

/* ==================== libInfraRemote.so .got.plt Hooks ==================== */

static PtpwOpEntry *wrap_op_table(PtpwOpEntry *orig) {
    if (!orig) return 0;
    g_orig_op_table = orig;

    u32 cnt = 0u;
    while (cnt < TURBO_MAX_OPS - 3u && orig[cnt].opcode != 0u) {
        if (orig[cnt].opcode == MYA1_PTP_OP_GET_HMONI || orig[cnt].opcode == MYA1_PTP_OP_SET_AF) {
            /* Already wrapped */
            __atomic_store_n(&g_pc_remote_active, 1u, __ATOMIC_RELEASE);
            return orig;
        }
        g_turbo_op_table[cnt] = orig[cnt];
        ++cnt;
    }

    g_turbo_op_table[cnt].opcode    = (u16)MYA1_PTP_OP_GET_HMONI;
    g_turbo_op_table[cnt].pad       = 0u;
    g_turbo_op_table[cnt].direction = PTPW_DIR_CAM_TO_HOST;
    g_turbo_op_table[cnt].cmd_fn    = turbo_92f0_cmd;
    g_turbo_op_table[cnt].dat_fn    = turbo_92f0_dat;
    g_turbo_op_table[cnt].res_fn    = turbo_92f0_res;
    ++cnt;

    g_turbo_op_table[cnt].opcode    = (u16)MYA1_PTP_OP_SET_AF;
    g_turbo_op_table[cnt].pad       = 0u;
    g_turbo_op_table[cnt].direction = PTPW_DIR_HOST_TO_CAM;
    g_turbo_op_table[cnt].cmd_fn    = turbo_92f1_cmd;
    g_turbo_op_table[cnt].dat_fn    = turbo_92f1_dat;
    g_turbo_op_table[cnt].res_fn    = turbo_92f1_res;
    ++cnt;

    memset(&g_turbo_op_table[cnt], 0, sizeof(PtpwOpEntry));
    __atomic_store_n(&g_pc_remote_active, 1u, __ATOMIC_RELEASE);
    return g_turbo_op_table;
}

static PtpwOpEntry *hook_mrpw_get(void) {
    if (!g_orig_mrpw_get) return 0;
    PtpwOpEntry *orig = g_orig_mrpw_get();
    return wrap_op_table(orig);
}

static void clear_turbo_proposal_if_active(void) {
    g_turbo_rt_ever_active = 0u;
    if (__atomic_exchange_n(&g_turbo_prop_active, 0u, __ATOMIC_ACQ_REL) != 0u) {
        if (ubus_dma_is_ready()) {
            (void)uai_turbo_publish_proposal(0u, 0u, 0ull, 0u, 0u, 0u,
                                             0u, 0u, 0u, 0u, 0u, 0u,
                                             320u, 213u, 640u, 426u, 0, 0,
                                             0u, 0u, 0u, 1);
            (void)uai_turbo_h10_step(0u, 0u, 0u, 0u, 0u, 0ull,
                                     0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0, 0, 1);
        }
        uhud_publish_ai(0, 0);
    }
}

static void hook_mrpw_unreg(void) {
    __atomic_store_n(&g_pc_remote_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_last_client_ns, 0ull, __ATOMIC_RELEASE);
    clear_turbo_proposal_if_active();
    if (g_orig_mrpw_unreg) g_orig_mrpw_unreg();
}

static void sync_live_worker_table(void) {
    if (!g_rem_base) return;
    u8 *winfo = *(u8 *volatile *)(uintptr_t)(g_rem_base + REM_WORKER_INFO_RVA);
    if (!winfo) {
        if (__atomic_load_n(&g_pc_remote_active, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_pc_remote_active, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&g_last_client_ns, 0ull, __ATOMIC_RELEASE);
            clear_turbo_proposal_if_active();
        }
        return;
    }
    PtpwOpEntry *cur_tbl = *(PtpwOpEntry *volatile *)(uintptr_t)(winfo + 0x28u);
    if (!cur_tbl) {
        if (__atomic_load_n(&g_pc_remote_active, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_pc_remote_active, 0u, __ATOMIC_RELEASE);
            __atomic_store_n(&g_last_client_ns, 0ull, __ATOMIC_RELEASE);
            clear_turbo_proposal_if_active();
        }
        return;
    }
    if (cur_tbl != g_turbo_op_table) {
        PtpwOpEntry *wrapped = wrap_op_table(cur_tbl);
        if (wrapped) {
            __atomic_store_n((PtpwOpEntry **)(uintptr_t)(winfo + 0x28u), wrapped, __ATOMIC_RELEASE);
        }
    } else {
        __atomic_store_n(&g_pc_remote_active, 1u, __ATOMIC_RELEASE);
    }
}

static void unhook_runtime(void) {
    __atomic_store_n(&g_pc_remote_active, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_last_client_ns, 0ull, __ATOMIC_RELEASE);
    mbox_wake_worker();
    clear_turbo_proposal_if_active();

    if (!__atomic_exchange_n(&g_hooked, 0u, __ATOMIC_ACQ_REL) || !g_rem_base) return;

    volatile u64 *slot_get   = (volatile u64 *)(uintptr_t)(g_rem_base + REM_GOT_MRPW_GET_RVA);
    volatile u64 *slot_unreg = (volatile u64 *)(uintptr_t)(g_rem_base + REM_GOT_UNREG_INFO_RVA);
    if (g_saved_got_get)   __atomic_store_n(slot_get,   g_saved_got_get,   __ATOMIC_RELEASE);
    if (g_saved_got_unreg) __atomic_store_n(slot_unreg, g_saved_got_unreg, __ATOMIC_RELEASE);

    u8 *winfo = *(u8 *volatile *)(uintptr_t)(g_rem_base + REM_WORKER_INFO_RVA);
    if (winfo && g_orig_op_table) {
        PtpwOpEntry *cur = __atomic_load_n((PtpwOpEntry **)(uintptr_t)(winfo + 0x28u), __ATOMIC_ACQUIRE);
        if (cur == g_turbo_op_table) {
            __atomic_store_n((PtpwOpEntry **)(uintptr_t)(winfo + 0x28u), g_orig_op_table, __ATOMIC_RELEASE);
        }
    }
}

int uptp_init(void) {
    if (!__atomic_load_n(&g_turbo_enabled, __ATOMIC_ACQUIRE)) {
        return 0;
    }
    if (__atomic_load_n(&g_hooked, __ATOMIC_ACQUIRE)) {
        sync_live_worker_table();
        return 1;
    }

    u64 base = 0ull;
    void *s_get = dlsym(RTLD_DEFAULT, "_ZN21MrpwOperationsManager3GetEv");
    if (s_get) {
        struct dl_info di;
        memset(&di, 0, sizeof(di));
        if (dladdr(s_get, &di) && di.base && (u64)s_get - (u64)di.base == REM_MRPW_GET_RVA) {
            base = (u64)di.base;
        }
    }
    if (!base) {
        base = find_libinfraremote_base_maps();
    }
    if (!base) return 0;

    /* Exact ILCE-1 4.00 libInfraRemote.so prologue instruction verification */
    if (rd_u32_mem(base + REM_MRPW_GET_RVA + 0u) != REM_MRPW_GET_INSN0 ||
        rd_u32_mem(base + REM_MRPW_GET_RVA + 4u) != REM_MRPW_GET_INSN1 ||
        rd_u32_mem(base + REM_REG_INFO_RVA)      != REM_REG_INFO_INSN0 ||
        rd_u32_mem(base + REM_UNREG_INFO_RVA)    != REM_UNREG_INFO_INSN0) {
        return 0;
    }

    g_rem_base        = base;
    g_orig_mrpw_get   = (mrpw_get_fn)(uintptr_t)(base + REM_MRPW_GET_RVA);
    g_orig_mrpw_unreg = (mrpw_unreg_fn)(uintptr_t)(base + REM_UNREG_INFO_RVA);

    volatile u64 *slot_get   = (volatile u64 *)(uintptr_t)(base + REM_GOT_MRPW_GET_RVA);
    volatile u64 *slot_unreg = (volatile u64 *)(uintptr_t)(base + REM_GOT_UNREG_INFO_RVA);
    g_saved_got_get   = __atomic_load_n(slot_get, __ATOMIC_ACQUIRE);
    g_saved_got_unreg = __atomic_load_n(slot_unreg, __ATOMIC_ACQUIRE);

    __atomic_store_n(slot_get,   (u64)(uintptr_t)&hook_mrpw_get,   __ATOMIC_RELEASE);
    __atomic_store_n(slot_unreg, (u64)(uintptr_t)&hook_mrpw_unreg, __ATOMIC_RELEASE);

    /* If PC Remote was ALREADY active before hook install, wrap live op_table immediately! */
    sync_live_worker_table();

    __atomic_store_n(&g_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
}

static u64 g_last_poll_ns = 0ull;

void uptp_poll(void) {
    u64 now = ubus_clock_ns(1);
    if (now && g_last_poll_ns && now >= g_last_poll_ns && (now - g_last_poll_ns) < 100000000ull) {
        return; /* throttle to 10 Hz */
    }
    g_last_poll_ns = now;
    if (!__atomic_load_n(&g_turbo_enabled, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&g_hooked, __ATOMIC_ACQUIRE)) unhook_runtime();
        return;
    }
    if (!__atomic_load_n(&g_hooked, __ATOMIC_ACQUIRE)) {
        (void)uptp_init();
    } else {
        sync_live_worker_table();
        if (__atomic_load_n(&g_turbo_prop_active, __ATOMIC_ACQUIRE) &&
            !uptp_is_turbo_client_active(now)) {
            clear_turbo_proposal_if_active();
        }
    }
}

void uptp_on_suspend(void) {
    __atomic_store_n(&g_suspended, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_last_client_ns, 0ull, __ATOMIC_RELEASE);
    mbox_wake_worker();
    clear_turbo_proposal_if_active();
}

void uptp_on_resume(void) {
    __atomic_store_n(&g_suspended, 0u, __ATOMIC_RELEASE);
}

void uptp_shutdown(void) {
    unhook_runtime();
}

int uptp_is_pc_remote_active(void) {
    if (!__atomic_load_n(&g_turbo_enabled, __ATOMIC_ACQUIRE)) return 0;
    return __atomic_load_n(&g_pc_remote_active, __ATOMIC_ACQUIRE) ? 1 : 0;
}

int uptp_is_turbo_client_active(u64 now_ns) {
    if (!__atomic_load_n(&g_turbo_enabled, __ATOMIC_ACQUIRE)) return 0;
    u64 last = __atomic_load_n(&g_last_client_ns, __ATOMIC_ACQUIRE);
    if (!last || !now_ns || now_ns < last) return 0;
    return ((now_ns - last) < TURBO_CLIENT_HOLD_NS) ? 1 : 0;
}

/* ==================== Native Menu Toggle + Isolated Card Persistence (A1PTPT.CFG) ==================== */

extern u8 ext_current_drive(void);

typedef i32 (*ptp_fsys_open_fn)(const char *, void **, u32);
typedef i32 (*ptp_fsys_read_fn)(void *, void *, i32);
typedef i32 (*ptp_fsys_write_fn)(void *, const void *, i32);
typedef i32 (*ptp_fsys_flush_fn)(void *);
typedef i32 (*ptp_fsys_close_fn)(void *);
typedef i32 (*ptp_fsys_remove_fn)(const char *);
typedef i32 (*ptp_fsys_rename_fn)(const char *, const char *);

typedef struct {
    u32 magic;    /* 0x54505450 "PTPT" */
    u32 version;  /* 1 */
    u32 enabled;  /* 0 or 1 */
    u32 crc;
} TurboPrefCfg;

static u32 g_tpref_loaded = 0u;
static u32 g_tpref_dirty  = 0u;
static u32 g_tpref_tries  = 0u;
static u64 g_tpref_retry  = 0ull;

static u32 tpref_crc32(const TurboPrefCfg *c) {
    u32 v = ~0u;
    const u8 *p = (const u8 *)c;
    for (u32 i = 0u; i < 12u; ++i) {
        v ^= p[i];
        for (u32 j = 0u; j < 8u; ++j) v = (v >> 1) ^ (0xEDB88320u & (0u - (v & 1u)));
    }
    return ~v;
}

static void tpref_path(char out[24], u8 drv, const char *name) {
    out[0] = (char)drv;
    out[1] = ':';
    out[2] = '/';
    u32 i = 0u;
    while (name[i] && i < 18u) { out[3u + i] = name[i]; ++i; }
    out[3u + i] = '\0';
}

u32 uptp_get_enabled(void) {
    return __atomic_load_n(&g_turbo_enabled, __ATOMIC_ACQUIRE) ? 1u : 0u;
}

void uptp_set_enabled(u32 on) {
    u32 val = on ? 1u : 0u;
    u32 prev = __atomic_exchange_n(&g_turbo_enabled, val, __ATOMIC_ACQ_REL);
    g_tpref_dirty = 1u;
    g_tpref_tries = 0u;
    g_tpref_retry = 0ull;
    if (val) {
        (void)uptp_init();
    } else if (prev || __atomic_load_n(&g_hooked, __ATOMIC_ACQUIRE)) {
        unhook_runtime();
    }
}

void uptp_pref_idle(u64 now_ns) {
    if (g_tpref_loaded && !g_tpref_dirty) return;
    if (now_ns && now_ns < g_tpref_retry) return;
    u8 drv = ext_current_drive();
    if (!drv) return;

    ptp_fsys_open_fn  fo = (ptp_fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    ptp_fsys_read_fn  fr = (ptp_fsys_read_fn)dlsym(RTLD_DEFAULT, "Fsys_Read");
    ptp_fsys_close_fn fc = (ptp_fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!fo || !fr || !fc) return;

    char cfg_path[24];
    tpref_path(cfg_path, drv, "A1PTPT.CFG");

    if (!g_tpref_loaded) {
        void *h = 0;
        if (fo(cfg_path, &h, 1u /* READ */) == 0 && h) {
            TurboPrefCfg cfg;
            memset(&cfg, 0, sizeof(cfg));
            i32 n = fr(h, &cfg, (i32)sizeof(cfg));
            (void)fc(h);
            if (n == (i32)sizeof(cfg) && cfg.magic == 0x54505450u && cfg.version == 1u &&
                cfg.enabled <= 1u && cfg.crc == tpref_crc32(&cfg)) {
                if (!g_tpref_dirty) {
                    __atomic_store_n(&g_turbo_enabled, cfg.enabled, __ATOMIC_RELEASE);
                    if (cfg.enabled) (void)uptp_init();
                }
            }
        }
        g_tpref_loaded = 1u;
        if (!g_tpref_dirty) return;
    }

    if (!g_tpref_dirty || g_tpref_tries >= 4u) return;
    g_tpref_retry = now_ns + 1000000000ull;
    ++g_tpref_tries;

    ptp_fsys_write_fn  fw  = (ptp_fsys_write_fn)dlsym(RTLD_DEFAULT, "Fsys_Write");
    ptp_fsys_flush_fn  ff  = (ptp_fsys_flush_fn)dlsym(RTLD_DEFAULT, "Fsys_Flush");
    ptp_fsys_rename_fn frn = (ptp_fsys_rename_fn)dlsym(RTLD_DEFAULT, "Fsys_Rename");
    ptp_fsys_remove_fn frm = (ptp_fsys_remove_fn)dlsym(RTLD_DEFAULT, "Fsys_Remove");
    if (!fw || !ff || !frn || !frm) return;

    char tmp_path[24];
    tpref_path(tmp_path, drv, "A1PTPT.TMP");
    TurboPrefCfg next;
    next.magic   = 0x54505450u;
    next.version = 1u;
    next.enabled = uptp_get_enabled();
    next.crc     = tpref_crc32(&next);

    void *h = 0;
    if (fo(tmp_path, &h, 0x0Eu /* WRITE_TRUNC */) != 0 || !h) return;
    i32 nw = fw(h, &next, (i32)sizeof(next));
    i32 fl = ff(h);
    i32 cl = fc(h);
    if (nw != (i32)sizeof(next) || fl != 0 || cl != 0 || ext_current_drive() != drv) {
        (void)frm(tmp_path);
        return;
    }
    (void)frm(cfg_path);
    if (frn(tmp_path, "A1PTPT.CFG") != 0) {
        (void)frm(tmp_path);
        return;
    }
    g_tpref_dirty = 0u;
    g_tpref_tries = 0u;
}
