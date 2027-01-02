/*
 * ILCE-1 (gen-1) official 4.00 — FL2 / FL3 Production Host Adapter for RT842+
 *
 * Implements the three host contracts required by a1-fl23/v2-handoff (7.870):
 *   1) FlRegistry:
 *      - libObj.so ResourceManager (0x2d2168) -> db (+0x20) -> BankManager (+0x108) ->
 *        retained Bank 2 selectors 5/9, two independently sealed UXC views
 *      - 4x appFw.so OSD icon array GOT swaps (0x5063998, 0x509c118, 0x503a760, 0x5097808)
 *      - Reversible static-node RB-tree insert/replace/erase on appFw.so dictionaries
 *        (SETTINGS 0x6a41758, OPTIONS 0x6a41668, PARENTS 0x6a41728)
 *      - Reversible PT_GNU_RELRO vtable interception on Scene 199 detail controller
 *        (0x4e56688..0x4e56828): intercepts all FL2/FL3 detail +/- / reset / confirm / cancel
 *        BEFORE Sony's setting setters ever run; ZERO writes to B+0x0728b808!
 *   2) FlBridge + CP Page 3 (0x00114000..0x00117FFF):
 *      - fl_preflight + fl_plan() upload + L2 PTE 0x015E0050 flip + 8x Thumb-2 site CAS
 *      - Shooting / pre-capture / recording / mode-transition drain fence
 *      - Native 9x12 B AP->CP packet delivery over 0x90030001 + CP 0x0117E6E0 readback
 *      - Clean suspend/resume lifecycle (zero PCIe traffic during sleep/USB)
 *   3) FlStorage:
 *      - Dual-slot 44 B CRC32 persistence (X:/A1FL23A.CFG & X:/A1FL23B.CFG) via libInfraFsys.so
 *        temp-write + Fsys_Flush + Fsys_Remove + Fsys_Rename + readback verify.
 */

#include <stdint.h>
#include "fl_dial.h"
extern int fl_preflight_mask(uint32_t,uint32_t,uint32_t,uint32_t);
#include <stddef.h>
#include "unified_shared.h"
#include "unified_fl23.h"
#include "fl_bind.h"
#include "fl_jobs.h"
#include "fl_rt842.h"

#define RTLD_DEFAULT ((void *)0)
extern void *dlsym(void *handle, const char *symbol);
extern void *memset(void *dst, int c, unsigned long n);
extern void *memcpy(void *dst, const void *src, unsigned long n);

/* Freestanding Linux AArch64 syscalls */
enum {
    FL_SYS_renameat = 38,
    FL_SYS_openat   = 56,
    FL_SYS_close    = 57,
    FL_SYS_write    = 64,
    FL_SYS_munmap   = 215,
    FL_SYS_mmap     = 222,
    FL_SYS_mprotect = 226,
    FL_AT_FDCWD     = -100,
    FL_O_WR_CT      = 0x241, /* O_WRONLY | O_CREAT | O_TRUNC */
    FL_PROT_READ    = 1,
    FL_PROT_WRITE   = 2,
    FL_MAP_PRIVATE  = 0x02,
    FL_MAP_ANON     = 0x20,
    FL_PT_LOAD      = 1u,
    FL_PT_GNU_RELRO = 0x6474e552u,
    FL_PF_X         = 1u,
    FL_PF_W         = 2u,
};

/* Verified ILCE-1 (gen-1) official 4.00 RVAs & CP VAs */
enum {
    /* appFw.so ELF RVAs */
    FL_RVA_FIND_SETTING        = 0x018952FCu,
    FL_RVA_CL_GET_STOCK        = 0x018C0340u,
    FL_RVA_CL_SET_STOCK        = 0x0192218Cu,
    FL_RVA_CL_SELECT_STOCK     = 0x019457E8u,
    FL_RVA_CL_LOCKED           = 0x018DDE6Cu,
    FL_RVA_CL_FL_LOCKED        = 0x018DE10Cu,
    FL_RVA_CL_PARENT_ROW       = 0x04EFA880u,
    FL_RVA_CL_OPTION_ROWS      = 0x04EAE1E8u,
    FL_RVA_DICT_OPT            = 0x06A41668u,
    FL_RVA_DICT_PARENT         = 0x06A41728u,
    FL_RVA_DICT_SETTING        = 0x06A41758u,
    FL_RVA_SETTING_LANG        = 0x072540D0u,
    FL_RVA_SCENE_ID            = 0x072B5AB0u,
    FL_RVA_CL_RAW_VAL          = 0x072525F0u,
    FL_RVA_CL_DETAIL_BASE      = 0x0728B808u, /* READ-ONLY snapshot of stock FL at init; NEVER written! */
    FL_RVA_CL_DETAIL_STRIDE    = 0x000001C0u,

    /* appFw.so PRM getter RVAs */
    FL_RVA_PROP_MOVIE_REC_STAT = 0x02435DA8u,
    FL_RVA_PROP_STILL_SHOOT    = 0x02437C48u,
    FL_RVA_PROP_SYSTEM_MODE    = 0x02438C0Cu,
    FL_RVA_PROP_SUSPENDING     = 0x02439B30u,
    FL_RVA_PROP_EE_STATUS      = 0x0243BF48u,
    FL_RVA_PROP_DISP_ORIENT    = 0x0243C150u,
    FL_RVA_PROP_WAIT_FIRST     = 0x0243C8A8u,
    FL_RVA_PROP_WAIT_MODE_TR   = 0x0243C9E8u,
    FL_RVA_PROP_MODE_TR_STAT   = 0x0243CA60u,
    FL_RVA_PROP_POWER_OFF      = 0x0243E4F0u,
    FL_RVA_PROP_SHOOT_MODE     = 0x02441218u, /* 0/1/2 = iAuto/SupAuto/Auto */
    FL_RVA_PROP_LIVE_VIEW_DISP = 0x02442140u, /* 0 = Setting Effect ON, 1 = OFF */
    FL_RVA_PROP_PICT_PROFILE   = 0x02442DC0u, /* 0 = Off, 1..15 = PP1..PP11 */
    FL_RVA_PROP_MOVIE_REC_ST   = 0x02451424u,

    /* appFw.so Scene 199 detail controller PT_GNU_RELRO vtable slots & stock targets */
    FL_RVA_DETAIL_GET_FIELD    = 0x01E681F0u,
    FL_RVA_VTAB_UP             = 0x04E56688u, FL_RVA_FN_UP     = 0x01E6A2ACu,
    FL_RVA_VTAB_DOWN           = 0x04E566A8u, FL_RVA_FN_DOWN   = 0x01E6A3B8u,
    FL_RVA_VTAB_RIGHT          = 0x04E566C8u, FL_RVA_FN_RIGHT  = 0x01E6A4D8u,
    FL_RVA_VTAB_LEFT           = 0x04E566E8u, FL_RVA_FN_LEFT   = 0x01E6A5F8u,
    FL_RVA_VTAB_ENTER          = 0x04E56708u, FL_RVA_FN_ENTER  = 0x01E68684u,
    FL_RVA_VTAB_MENU           = 0x04E56758u, FL_RVA_FN_MENU   = 0x01E699A0u,
    FL_RVA_VTAB_STEP_P         = 0x04E56768u, FL_RVA_FN_STEP_P = 0x01E6A704u,
    FL_RVA_VTAB_STEP_M         = 0x04E56778u, FL_RVA_FN_STEP_M = 0x01E6A7E4u,
    FL_RVA_VTAB_RESET          = 0x04E56828u, FL_RVA_FN_RESET  = 0x01E69B24u,

    /* libObj.so ResourceManager RVAs */
    FL_RVA_LIBOBJ_BANK_LOOKUP  = 0x001238A0u,
    FL_RVA_LIBOBJ_RM_PTR       = 0x002D2168u,
    FL_UXC_BANK_ID             = 2u,
    FL_UXC_MAGIC               = 0x07647875u, /* "uxd\x07" */
    FL_UXC_KEY                 = 0x00020008u,
    FL_UXC_OLD_SIZE            = 10213384u,

    /* CP Page 3 & native colour settings VAs */
    FL_CP_L2_PTE_VA            = 0x015E0050u,
    FL_CP_L2_PTE_STOCK         = 0x0011441Fu,
    FL_CP_L2_PTE_EXEC          = 0x0011463Eu,
    FL_CP_SETTINGS_VA          = 0x0117E6E0u,
    FL_CP_PAGE3_BASE           = 0x00114000u,
    FL_CP_PAGE3_LEN            = 0x00004000u, /* 0x00114000..0x00117FFF */

    /* Fsys flags (verified in appFw.so callers of Fsys_Open @ 0x3022e04) */
    FL_FSYS_READ_FLAG          = 1u,
    FL_FSYS_WRITE_TRUNC_FLAG   = 0x0Eu,
};

static inline i64 fl_sc6(i64 nr, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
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

typedef struct {
    u8  e_ident[16];
    u16 e_type, e_machine;
    u32 e_version;
    u64 e_entry, e_phoff, e_shoff;
    u32 e_flags;
    u16 e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} FlElf64Ehdr;

typedef struct {
    u32 p_type, p_flags;
    u64 p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align;
} FlElf64Phdr;

typedef struct {
    uintptr_t base, relro_lo, relro_hi, rw_lo, rw_hi, rx_lo, rx_hi;
} FlElfBounds;

static int fl_parse_elf(uintptr_t base, FlElfBounds *out) {
    memset(out, 0, sizeof(*out));
    if (!base || (base & 4095u)) return 0;
    const FlElf64Ehdr *eh = (const FlElf64Ehdr *)base;
    if (eh->e_ident[0] != 0x7fu || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L'  || eh->e_ident[3] != 'F' ||
        eh->e_ident[4] != 2u   || eh->e_machine != 183u ||
        eh->e_phentsize != sizeof(FlElf64Phdr) ||
        eh->e_phnum == 0u || eh->e_phnum > 64u ||
        eh->e_phoff < sizeof(FlElf64Ehdr) || eh->e_phoff > 4096u) {
        return 0;
    }
    out->base = base;
    const FlElf64Phdr *ph = (const FlElf64Phdr *)(base + (uintptr_t)eh->e_phoff);
    for (u16 i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type == FL_PT_GNU_RELRO) {
            out->relro_lo = base + (uintptr_t)ph[i].p_vaddr;
            out->relro_hi = (out->relro_lo + (uintptr_t)ph[i].p_memsz + 4095u) & ~(uintptr_t)4095u;
        } else if (ph[i].p_type == FL_PT_LOAD) {
            uintptr_t lo = base + (uintptr_t)ph[i].p_vaddr;
            uintptr_t hi = lo + (uintptr_t)ph[i].p_memsz;
            if ((ph[i].p_flags & FL_PF_X) != 0u) {
                if (!out->rx_lo || lo < out->rx_lo) out->rx_lo = lo;
                if (hi > out->rx_hi) out->rx_hi = hi;
            } else if ((ph[i].p_flags & FL_PF_W) != 0u) {
                if (!out->rw_lo || lo < out->rw_lo) out->rw_lo = lo;
                if (hi > out->rw_hi) out->rw_hi = hi;
            }
        }
    }
    return (out->rw_lo && out->rw_hi > out->rw_lo &&
            out->relro_lo && out->relro_hi > out->relro_lo) ? 1 : 0;
}

static int fl_patch_data_ptr(const FlElfBounds *e, uintptr_t slot_addr,
                             uintptr_t expected, uintptr_t replacement, int no_mprotect) {
    if (slot_addr < e->rw_lo || slot_addr + sizeof(uintptr_t) > e->rw_hi) return 0;
    if (e->rx_hi > e->rx_lo && slot_addr < e->rx_hi && slot_addr + sizeof(uintptr_t) > e->rx_lo) return 0;
    if ((slot_addr & 7u) != 0u) return 0;
    uintptr_t cur = __atomic_load_n((const uintptr_t *)slot_addr, __ATOMIC_ACQUIRE);
    if (cur != expected) return 0;

    int in_relro = (!no_mprotect && slot_addr >= e->relro_lo &&
                    slot_addr + sizeof(uintptr_t) <= e->relro_hi);
    if (!in_relro) {
        return __atomic_compare_exchange_n((uintptr_t *)slot_addr, &cur, replacement,
                                           0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
    }

    uintptr_t page = slot_addr & ~(uintptr_t)4095u;
    if (fl_sc6(FL_SYS_mprotect, (i64)page, 4096, FL_PROT_READ | FL_PROT_WRITE, 0, 0, 0) != 0) return 0;
    int ok = __atomic_compare_exchange_n((uintptr_t *)slot_addr, &cur, replacement,
                                         0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
    i64 rc = fl_sc6(FL_SYS_mprotect, (i64)page, 4096, FL_PROT_READ, 0, 0, 0);
    return (ok && rc == 0) ? 1 : 0;
}

/* ==================== Static-Node Reversible libstdc++ RB-Tree Ops ==================== */

typedef struct FlRbNodeBase {
    int color;
    int pad;
    struct FlRbNodeBase *parent;
    struct FlRbNodeBase *left;
    struct FlRbNodeBase *right;
} FlRbNodeBase;

typedef struct {
    FlRbNodeBase base;
    u32 key;
    u32 val32; /* used by PARENTS map (0x28 B) */
    uintptr_t val64; /* used by SETTINGS/OPTIONS maps (0x30 B) */
} FlRbNode;

typedef struct {
    uintptr_t pad0;
    FlRbNodeBase header; /* map + 0x08: parent=root(+0x10), left(+0x18), right(+0x20) */
    size_t count;        /* map + 0x28 (40) */
} FlStdMap;

_Static_assert(offsetof(FlRbNode, base.parent) == 8u,  "rb parent");
_Static_assert(offsetof(FlRbNode, base.left)   == 16u, "rb left");
_Static_assert(offsetof(FlRbNode, base.right)  == 24u, "rb right");
_Static_assert(offsetof(FlRbNode, key)         == 32u, "rb key");
_Static_assert(offsetof(FlRbNode, val32)       == 36u, "rb val32");
_Static_assert(offsetof(FlRbNode, val64)       == 40u, "rb val64");
_Static_assert(sizeof(FlRbNode)                == 48u, "rb size");
_Static_assert(offsetof(FlStdMap, header)      == 8u,  "map hdr");
_Static_assert(offsetof(FlStdMap, count)       == 40u, "map cnt");

typedef void (*rb_ins_rebal_fn)(int insert_left, FlRbNodeBase *x, FlRbNodeBase *p, FlRbNodeBase *hdr);
typedef FlRbNodeBase *(*rb_erase_rebal_fn)(FlRbNodeBase *z, FlRbNodeBase *hdr);

static rb_ins_rebal_fn   g_rb_ins_fn   = 0;
static rb_erase_rebal_fn g_rb_erase_fn = 0;

enum { FL_RB_POOL_CAP = 16u };
static FlRbNode g_fl_rb_pool[FL_RB_POOL_CAP] __attribute__((aligned(8)));
static u8       g_fl_rb_used[FL_RB_POOL_CAP];

static FlRbNode *fl_rb_find(FlStdMap *m, u32 key) {
    if (!m) return 0;
    FlRbNodeBase *cur = m->header.parent;
    while (cur) {
        FlRbNode *n = (FlRbNode *)cur;
        if (key == n->key) return n;
        cur = (key < n->key) ? cur->left : cur->right;
    }
    return 0;
}

static int fl_rb_node_index(const FlRbNode *n) {
    uintptr_t a = (uintptr_t)n;
    uintptr_t lo = (uintptr_t)&g_fl_rb_pool[0];
    uintptr_t hi = (uintptr_t)&g_fl_rb_pool[FL_RB_POOL_CAP];
    if (a < lo || a >= hi || ((a - lo) % sizeof(FlRbNode)) != 0u) return -1;
    return (int)((a - lo) / sizeof(FlRbNode));
}

static FlRbNode *fl_rb_alloc(void) {
    for (u32 i = 0; i < FL_RB_POOL_CAP; ++i) {
        if (!g_fl_rb_used[i]) {
            g_fl_rb_used[i] = 1u;
            memset(&g_fl_rb_pool[i], 0, sizeof(FlRbNode));
            return &g_fl_rb_pool[i];
        }
    }
    return 0;
}

static int fl_rb_replace(FlStdMap *m, int is_u32, u32 key, uintptr_t old_v, uintptr_t new_v) {
    if (!m || !g_rb_ins_fn || !g_rb_erase_fn) return 0;
    FlRbNode *found = fl_rb_find(m, key);

    if (old_v == 0u && new_v != 0u) {
        /* Insert new static node */
        if (found) return 0;
        FlRbNode *n = fl_rb_alloc();
        if (!n) return 0;
        n->key = key;
        if (is_u32) n->val32 = (u32)new_v;
        else        n->val64 = new_v;

        FlRbNodeBase *hdr = &m->header;
        FlRbNodeBase *p = hdr;
        FlRbNodeBase *cur = hdr->parent;
        int ins_left = 1;
        while (cur) {
            p = cur;
            ins_left = (key < ((FlRbNode *)cur)->key) ? 1 : 0;
            cur = ins_left ? cur->left : cur->right;
        }
        g_rb_ins_fn(ins_left, &n->base, p, hdr);
        m->count += 1u;
        return 1;
    }

    if (old_v != 0u && new_v == 0u) {
        /* Erase previously inserted static node */
        if (!found) return 0;
        int idx = fl_rb_node_index(found);
        if (idx < 0 || !g_fl_rb_used[idx]) return 0;
        uintptr_t cur_v = is_u32 ? (uintptr_t)found->val32 : found->val64;
        if (cur_v != old_v) return 0;
        (void)g_rb_erase_fn(&found->base, &m->header);
        if (m->count > 0u) m->count -= 1u;
        g_fl_rb_used[idx] = 0u;
        return 1;
    }

    if (old_v != 0u && new_v != 0u) {
        /* Conditional in-place value swap on existing key (451 or 1925) */
        if (!found) return 0;
        if (is_u32) {
            u32 exp = (u32)old_v;
            return __atomic_compare_exchange_n(&found->val32, &exp, (u32)new_v,
                                               0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
        } else {
            uintptr_t exp = old_v;
            return __atomic_compare_exchange_n(&found->val64, &exp, new_v,
                                               0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ? 1 : 0;
        }
    }
    return 0;
}

/* ==================== Global Host State ==================== */

typedef const void *(*fl_prop_ptr_fn)(void);
typedef u32  (*fl_get_u32_fn)(void);
typedef u32  (*fl_set_u32_fn)(u32);
typedef u32  (*fl_vtab_m0_fn)(void *self);
typedef u32  (*fl_vtab_m1_fn)(void *self, void *arg1);
typedef u32  (*fl_detail_field_fn)(void *self);

typedef u32  (*fl_fsys_drives_fn)(void);
typedef i32  (*fl_fsys_open_fn)(const char *path, void **out_handle, u32 flags);
typedef i32  (*fl_fsys_read_fn)(void *handle, void *buf, i32 len);
typedef i32  (*fl_fsys_write_fn)(void *handle, const void *buf, i32 len);
typedef i32  (*fl_fsys_flush_fn)(void *handle);
typedef i32  (*fl_fsys_close_fn)(void *handle);
typedef i32  (*fl_fsys_remove_fn)(const char *path);
typedef i32  (*fl_fsys_rename_fn)(const char *old_path, const char *new_path);

static uintptr_t   g_appfw_base   = 0u;
static uintptr_t   g_libobj_base  = 0u;
static FlElfBounds g_appfw_elf;
static int         g_card_mode    = 0;
static int         g_test_mode    = 0;
static int         g_no_mprotect  = 0;

static FlUi        g_fl_ui;
static FlView      g_fl_view      __attribute__((aligned(16)));
static FlNative    g_fl_native;
static FlBindings  g_fl_bindings;
static FlBridge    g_fl_bridge;
static FlOps       g_fl_ops;

static u8         *g_uxc_ram      = 0;
static size_t      g_uxc_ram_cap  = 0u;


static volatile u32 g_fl_cp_installed  = 0u;
static volatile u32 g_fl_ui_published  = 0u;
static volatile u32 g_fl_vtab_hooked   = 0u;
static volatile u32 g_fl_suspended     = 0u;
static volatile u32 g_fl_failed_closed = 0u;
static volatile u32 g_fl_save_dirty    = 0u;
static volatile u32 g_fl_loaded_sd     = 0u;
static volatile u32 g_fl_last_scene    = 0xFFFFFFFFu;
static volatile u32 g_fl_commits_ok    = 0u;
static volatile u32 g_fl_commits_err   = 0u;
static volatile u32 g_fl_detail_hits   = 0u;
static volatile u32 g_fl_cp_step       = 0u;
static volatile u32 g_fl_ui_step       = 0u;
static volatile u32 g_fl_diag_dirty    = 0u;
static volatile u32 g_fl_uxc_seen_size = 0u;
static volatile u32 g_fl_uxc_seen_hdr  = 0u;
static volatile u32 g_fl_uxc_seen_sel  = 0u;
static volatile u32 g_fl_sd_saves      = 0u;
static u32          g_fl_cp_retry_cnt  = 0u;
static u64          g_fl_cp_next_ns    = 0ull;
static u32          g_fl_ui_retry_cnt  = 0u;
static u64          g_fl_ui_next_ns    = 0ull;

/* Part of unified_fl23.c, single-owner recovery. CP ranges are plan indexes.
 * AP records write ownership separately from immutable data reuse. */
static FlDial g_dial;
static u32 g_fl_owned, g_wake_pending, g_fresh, g_restore_attempts;
static u32 g_reuse, g_bad_index, g_bad_reason, g_bad_nz, g_restore_rc;
static u32 g_last_raw, g_last_pick, g_dial_count;
static u64 g_restore_after;
/* RT890. Identical bytes in external colour tables are usable read-only.
 * A byte match never grants write/erase ownership. Page 3 code, its PTE,
 * eight sites and stock maps keep the original independent preflight. */
static u32 g_borrowed, g_attempt_count, g_first_failure, g_first_bank;
static u32 g_first_reason, g_first_nz, g_cleanup_failed, g_first_mask;
static u32 g_seen_exact, g_seen_zero, g_seen_other, g_seen_io;
#include "events.h"
enum { BK_IO=1, BK_FOREIGN=2, BK_CHANGED=4, BK_WIRE=5 };
static int fl_span_match(const FlSpan *s,u32 *nz){
    u8 buf[1200];
    *nz=~0u;
    if(!s || !s->bytes || !s->size || s->size>sizeof(buf) ||
       ubus_read_cp_ro(s->addr,buf,s->size)!=1)return -1;
    u32 count=0,diff=0;
    for(u32 j=0;j<s->size;j++){
        count+=buf[j]!=0;
        diff|=buf[j]^s->bytes[j];
    }
    *nz=count;
    return diff ? 0 : 1;
}
static int fl_check_data(const FlPlan *plan,int retained,int readback){
    if(!plan || !plan->data || plan->ndata!=19 || plan->nsites!=8)return 0;
    u32 equal=0,empty=0,other=0,io=0;
    for(u32 k=0;k<19;k++){
        const FlSpan *s=plan->data+k;
        /* Never classify executable memory or the wire as a reusable bank. */
        if(k>=11){
            static const u32 addr[]={0x12ac5b4,0x12ac5f4,0x12ac634,0x12ac674,
                                     0x12b16c4,0x12b19c4,0x12b1cc4,0x12b1fc4};
            if(s->addr!=addr[k-11] || s->size!=(k<15?48u:576u)){g_fl_cp_step=13;return 0;}
        }else if(s->addr<FL_CP_PAGE3_BASE || s->addr>=0x118000u || s->size>0x118000u-s->addr){
            g_fl_cp_step=13;return 0;
        }
        if(!retained && k<11)continue;
        u32 nz,bit=1u<<k;
        int match=fl_span_match(s,&nz);
        if(match==1){equal|=bit;continue;}
        if(!retained && match==0 && !nz){empty|=bit;continue;}
        if(!(io|other)){
            g_bad_index=k;g_bad_nz=nz;
            g_bad_reason=match<0?BK_IO:retained?BK_CHANGED:BK_FOREIGN;
            g_fl_cp_step=(match<0?200u:220u)+k;
        }
        if(match<0)io|=bit;else other|=bit;
    }
    if(!readback){
        g_seen_exact=equal;g_seen_zero=empty;g_seen_other=other;g_seen_io=io;
    }
    if(io|other)return 0;
    if(!retained)g_reuse=equal;
    return 1;
}
/* Check each external slot immediately before a write. A changed slot
 * aborts the transaction, and is never added to the rollback set. */
static int fl_bank_empty(const FlSpan *s,u32 i){
    u32 nz;
    int rc=fl_span_match(s,&nz);
    if(rc==0 && !nz)return 1;
    g_bad_index=i;g_bad_nz=nz;g_bad_reason=rc<0?BK_IO:BK_CHANGED;
    g_fl_cp_step=(rc<0?200u:220u)+i;
    return 0;
}
/* Never clear a borrowed or changed slot. Preserve partial writes on
 * uncertain ownership and report them for the next read-only receipt. */
static void fl_release_bank(const FlPlan *p,u32 i,u32 mask){
    if(i<11 || i>=19 || !(mask&(1u<<i)))return;
    const FlSpan *s=p->data+i;
    u32 nz,chunks=0;
    int rc=fl_span_match(s,&nz);
    if(rc==0 && !nz)return;
    if(rc!=1 || ubus_uipc_zero_range(s->addr,s->size,&chunks)!=0 ||
       fl_span_match(s,&nz)!=0 || nz)g_cleanup_failed|=1u<<i;
}

static int fl_retained_ok(void){
    u32 active=0;
    if(!g_fl_owned || !ubus_read_cp_u32(FL_CONTROL+4u,&active) ||
       active!=g_fl_ui.active || (active && !fl_valid(active))){
        g_bad_reason=BK_WIRE;g_fl_cp_step=240u;
        return 0;
    }
    if(!fl_check_data(fl_plan(),1,0))return 0;
    g_fresh=0;g_fl_cp_step=101u;
    __atomic_store_n(&g_fl_cp_installed,1u,__ATOMIC_RELEASE);
    return 1;
}

static inline u32 fl_cur_portrait(void);
static inline u32 fl_cur_lang(void);

typedef struct {
    u32 magic;          /* 0x33324C46 "FL23" LE */
    u32 version;        /* 1 */
    u32 status_word;
    u32 cp_step;
    u32 ui_step;
    u32 scene;
    u32 lang;
    u32 portrait;
    u32 dict_set;
    u32 dict_opt;
    u32 dict_par;
    u32 uxc_res_size;
    u32 uxc_hdr;
    u32 uxc_sel;
    u32 selected;
    u32 active_word;
    u32 commits_ok;
    u32 commits_err;
    u32 detail_hits;
    u32 sd_loaded;
    u32 sd_saves;
    u32 flags;
} Fl23DiagSnap;

static void fl_flush_diag_snap(u32 scene) {
    if (g_test_mode) return;
    Fl23DiagSnap d;
    memset(&d, 0, sizeof(d));
    d.magic        = 0x33324C46u; /* "FL23" LE */
    d.version      = 1u;
    d.status_word  = ufl23_get_status_word();
    d.cp_step      = __atomic_load_n(&g_fl_cp_step, __ATOMIC_ACQUIRE);
    d.ui_step      = __atomic_load_n(&g_fl_ui_step, __ATOMIC_ACQUIRE);
    d.scene        = scene;
    d.lang         = fl_cur_lang();
    d.portrait     = fl_cur_portrait();
    if (g_appfw_base) {
        d.dict_set = (u32)((const FlStdMap *)(g_appfw_base + FL_RVA_DICT_SETTING))->count;
        d.dict_opt = (u32)((const FlStdMap *)(g_appfw_base + FL_RVA_DICT_OPT))->count;
        d.dict_par = (u32)((const FlStdMap *)(g_appfw_base + FL_RVA_DICT_PARENT))->count;
    }
    d.uxc_res_size = __atomic_load_n(&g_fl_uxc_seen_size, __ATOMIC_ACQUIRE);
    d.uxc_hdr      = __atomic_load_n(&g_fl_uxc_seen_hdr, __ATOMIC_ACQUIRE);
    d.uxc_sel      = __atomic_load_n(&g_fl_uxc_seen_sel, __ATOMIC_ACQUIRE);
    d.selected     = g_fl_ui.current.selected;
    d.active_word  = g_fl_ui.active;
    d.commits_ok   = __atomic_load_n(&g_fl_commits_ok, __ATOMIC_ACQUIRE);
    d.commits_err  = __atomic_load_n(&g_fl_commits_err, __ATOMIC_ACQUIRE);
    d.detail_hits  = __atomic_load_n(&g_fl_detail_hits, __ATOMIC_ACQUIRE);
    d.sd_loaded    = __atomic_load_n(&g_fl_loaded_sd, __ATOMIC_ACQUIRE);
    d.sd_saves     = __atomic_load_n(&g_fl_sd_saves, __ATOMIC_ACQUIRE);
    d.flags        = g_fl_ui.flags;

    u32 extra[]={0x32584c46u,1u,g_fl_cp_step,g_bad_index,g_bad_reason,g_bad_nz,g_reuse,g_fresh,
                 g_wake_pending,g_restore_rc,g_dial_count,g_last_raw,g_last_pick,g_fl_ui.active,
                 0x30393852u,g_attempt_count,g_first_failure,g_first_bank,g_first_reason,g_first_nz,
                 g_first_mask,g_cleanup_failed,g_borrowed,g_seen_exact,g_seen_zero,g_seen_other,g_seen_io,
                 0x33393852u,evt.busy,evt.cancelled,evt.errors,evt.source,evt.rc,evt.raw,evt.target,evt.event_ms,evt.writes,evt.failures,evt.stage,evt.io_rc,evt.tries,evt.pending_gen,evt.boot_menu_ms,evt.boot_ui_ms,evt.pb_mask,evt.pb_calls,evt.pb_draw,evt.pb_last,evt.double_steps,
                 0x34393852u,health.mode,health.rec_stat,health.rec_state,health.stopped,health.mode_sync,health.card_attempts,health.card_result,health.card_uid,health.wakes,health.raw_restore,health.retry_count,health.retry_ok,health.last_phase,health.last_mismatch,health.mode_rc,health.neutral,
                 0x33303952u,rotation.mask,rotation.binds,rotation.turns,rotation.refresh,rotation.lost,rotation.rejects,
                 rotation.error_src,rotation.error_rc,rotation.error_target,rotation.error_ms,rotation.fade_expected,rotation.fade_seen,rotation.request,rotation.rollback,
                 0x37303952u,action.calls,action.held,action.resumed,action.dropped,action.accepted,
                 action.uid,action.scene,action.locks,action.flags,action.ticket,action.reason,
                 action.fade_sent,action.fade_ok,action.fade_fail,action.fade_request,action.fade_value,
                 0x33313952u,resume_log.queued,resume_log.adopted,resume_log.lost,resume_log.reason,
                 resume_log.uid,resume_log.scene,resume_log.reg_ok,resume_log.rebound,resume_log.foreign,
                 resume_log.by_key,resume_log.by_value,resume_log.ordinary,resume_log.last_key,
                 resume_log.late,resume_log.base,resume_log.imported,resume_log.write_gen,
                 resume_log.alias_echo,resume_log.wake_busy};
    i64 ex=fl_sc6(FL_SYS_openat,FL_AT_FDCWD,(i64)"/tmp_wbshd/a1-fl23-extra.tmp",FL_O_WR_CT,0644,0,0);
    if(ex>=0){
        i64 sz=fl_sc6(FL_SYS_write,ex,(i64)extra,sizeof(extra),0,0,0);
        (void)fl_sc6(FL_SYS_close,ex,0,0,0,0,0);
        if(sz==(i64)sizeof(extra))(void)fl_sc6(FL_SYS_renameat,FL_AT_FDCWD,(i64)"/tmp_wbshd/a1-fl23-extra.tmp",
               FL_AT_FDCWD,(i64)"/tmp_wbshd/a1-fl23-extra.bin",0,0);
    }
    i64 fd = fl_sc6(FL_SYS_openat, FL_AT_FDCWD, (i64)"/tmp_wbshd/a1-fl23-diag.tmp", FL_O_WR_CT, 0644, 0, 0);
    if (fd >= 0) {
        (void)fl_sc6(FL_SYS_write, fd, (i64)&d, (i64)sizeof(d), 0, 0, 0);
        (void)fl_sc6(FL_SYS_close, fd, 0, 0, 0, 0, 0);
        (void)fl_sc6(FL_SYS_renameat, FL_AT_FDCWD, (i64)"/tmp_wbshd/a1-fl23-diag.tmp",
                     FL_AT_FDCWD, (i64)"/tmp_wbshd/a1-fl23-diag.bin", 0, 0);
    }
}

static inline int fl_is_standby_scene(u32 scene) {
    /* Matches unified_precap.c PROP_TOP_SCREEN_ID_RVA live-view standby values
     * (real camera: 0, 1, 2, 8, 9, 0xA; QEMU no-lens: 699). */
    return (scene == 0u || scene == 1u || scene == 2u ||
            scene == 8u || scene == 9u || scene == 0xAu || scene == 699u) ? 1 : 0;
}

/* Saved previous CP colour settings at fence for rollback */
static u8          g_saved_cp_color[9];
static u32         g_saved_cp_valid    = 0u;
static u32         g_fence_opened_dma  = 0u;
static u32         g_fl_req_id         = 0x00464C00u;

/* Optional test overrides (for pure offline AArch64 verification without real Fsys/appFw props) */
typedef int (*fl_test_send9_fn)(const FlPacket *pkts, u32 movie);
typedef int (*fl_test_storage_rd_fn)(u32 slot, FlRecord *out);
typedef int (*fl_test_storage_wr_fn)(u32 slot, const FlRecord *rec);
static fl_test_send9_fn      g_test_send9_cb = 0;
static fl_test_storage_rd_fn g_test_st_rd_cb = 0;
static fl_test_storage_wr_fn g_test_st_wr_cb = 0;
static u32                   g_test_busy_mask = 0u;
static u32                   g_test_movie     = 0u;
static u32                   g_test_lang      = 25u;
static u32                   g_test_portrait  = 0u;
static u32                   g_test_detail_field = 1u; /* 1..8 -> Contrast..Clarity */

static inline u32 fl_rd_prop_u32(u32 rva) {
    if (!g_appfw_base || g_test_mode) return 0u;
    fl_prop_ptr_fn fn = (fl_prop_ptr_fn)(g_appfw_base + (uintptr_t)rva);
    const u32 *p = (const u32 *)fn();
    return p ? __atomic_load_n(p, __ATOMIC_ACQUIRE) : 0xFFFFFFFFu;
}

static inline u32 fl_cur_movie(void) {
    if (g_test_mode) return g_test_movie ? 1u : 0u;
    u32 sm = fl_rd_prop_u32(FL_RVA_PROP_SYSTEM_MODE);
    return (sm == 3u) ? 1u : 0u;
}

static u8 *image_manager(void);
static inline u32 fl_cur_portrait(void) {
    if (g_test_mode) return g_test_portrait ? 1u : 0u;
    /* Use the resource selected by the native UI, including the second
     * portrait direction. Orientation enums are not interchangeable. */
    if(g_fl_ui_published){
        u8 *m=image_manager();
        if(m){
            const volatile u8 *slots=*(const volatile u8 *const *)(m+16);
            if(slots){
                u32 sel=slots[40];
                if(sel==9 || sel==5)return sel==9;
            }
        }
    }
    u32 rot = fl_rd_prop_u32(FL_RVA_PROP_DISP_ORIENT);
    return (rot == 1u || rot == 3u) ? 1u : 0u;
}

static inline u32 fl_cur_lang(void) {
    if (g_test_mode) return g_test_lang;
    if (!g_appfw_base) return 0u;
    return __atomic_load_n((const volatile u32 *)(g_appfw_base + FL_RVA_SETTING_LANG), __ATOMIC_ACQUIRE);
}

/* RT903 matches V2 standby_guards. Movie STOPPED=4 is not recording.
 * State 2 is also seen after still bursts. Unknown values stay blocked. */
static int fl_record_busy(void){
    u32 status=fl_rd_prop_u32(FL_RVA_PROP_MOVIE_REC_STAT);
    u32 state=fl_rd_prop_u32(FL_RVA_PROP_MOVIE_REC_ST);
    if(health.rec_stat!=status || health.rec_state!=state){
        if((status==4 || state==2) && (status==0 || status==4) && (state==0 || state==2))
            ++health.stopped;
        health.rec_stat=status;health.rec_state=state;g_fl_diag_dirty=1;
    }
    return (status!=0 && status!=4) || (state!=0 && state!=2);
}
static u32 fl_compute_flags(void) {
    if (g_test_mode) return g_test_busy_mask;
    u32 flags = 0u;
    if (__atomic_load_n(&g_fl_suspended, __ATOMIC_ACQUIRE)) flags |= FL_SLEEP;
    if (fl_rd_prop_u32(FL_RVA_PROP_SUSPENDING) != 0u ||
        fl_rd_prop_u32(FL_RVA_PROP_POWER_OFF)  != 0u) flags |= FL_SLEEP;
    u32 shoot_mode = fl_rd_prop_u32(FL_RVA_PROP_SHOOT_MODE);
    if (shoot_mode <= 2u) flags |= FL_AUTO;
    u32 pp = fl_rd_prop_u32(FL_RVA_PROP_PICT_PROFILE);
    if (pp != 0u && pp != 0xFFFFFFFFu) flags |= FL_PP;
    if (fl_rd_prop_u32(FL_RVA_PROP_STILL_SHOOT) != 0u) flags |= FL_BURST;
    if (uprecap_is_busy()) flags |= FL_PRECAP;
    if(fl_record_busy())flags|=FL_RECORDING;
    return flags;
}

/* ==================== CP Page 3 Owner (0x00114000..0x00117FFF) ==================== */

static int fl_cp_verify_already_installed(void) {
    u32 magic = 0u, pte = 0u;
    if (!ubus_read_cp_u32(FL_CONTROL, &magic) || magic != FL_MAGIC) return 0;
    if (!ubus_read_cp_u32(FL_CP_L2_PTE_VA, &pte) || pte != FL_CP_L2_PTE_EXEC) return 0;
    const FlPlan *p = fl_plan();
    if (!p || p->nsites == 0u) return 0;
    for (u32 i = 0; i < p->nsites; ++i) {
        u32 w = 0u;
        if (!ubus_read_cp_u32(p->sites[i].pc, &w) || w != p->sites[i].branch) return 0;
    }
    return 1;
}

static int fl_install_once(void) {
    if (__atomic_load_n(&g_fl_failed_closed, __ATOMIC_ACQUIRE)) { g_fl_cp_step = 1u; return 0; }
    if (__atomic_load_n(&g_fl_suspended,__ATOMIC_ACQUIRE)) return 0;
    if (!ubus_dma_is_ready()) { g_fl_cp_step = 2u; return 0; }

    g_bad_index=~0u;g_bad_reason=0;g_bad_nz=0;
    if(fl_cp_verify_already_installed()){
        if(g_fl_cp_installed && !g_wake_pending){g_fl_cp_step=100u;return 1;}
        return fl_retained_ok();
    }
    g_reuse=0;
    /* Preflight strictly checks Page 3 empty, L2 PTE == 0x0011441F, 8 sites == stock,
     * Bank 22..25 empty or exactly matched, and ILCE-1 4.00 guards. */
    const FlPlan *plan = fl_plan();
    if (!plan || !plan->data || !plan->sites || !plan->ndata || !plan->nsites) { g_fl_cp_step = 13u; return 0; }
    if(plan->ndata!=19u || plan->nsites!=8u)return 0;
    if(!fl_check_data(plan,0,0))return 0;
    if (!fl_preflight_mask(1u, 1u, 1u, g_reuse)) {
        /* Pinpoint which preflight sub-check failed for instant read-only diagnostics */
        u32 pte = 0u, nz = 99u, step = 12u;
        if (!ubus_read_cp_u32(FL_CP_L2_PTE_VA, &pte) || pte != FL_CP_L2_PTE_STOCK) {
            step = 10u;
        } else if (!ubus_count_nonzero_range(FL_CP_PAGE3_BASE, FL_CP_PAGE3_LEN, &nz) || nz != 0u) {
            step = 11u;
        } else {
            for (u32 k = 0u; k < plan->nsites && step == 12u; ++k) {
                u32 w = 0u;
                if (!ubus_read_cp_u32(plan->sites[k].pc, &w) || w != plan->sites[k].expected) step = 120u + k;
            }
            for (u32 k = 0u; k < plan->ndata && step == 12u; ++k) {
                if (plan->data[k].addr >= 0x00128000u && !(g_reuse&(1u<<k))) {
                    u32 bnz = 99u;
                    if (!ubus_count_nonzero_range(plan->data[k].addr, plan->data[k].size, &bnz) || bnz != 0u) {
                        step = 140u + k;
                    }
                }
            }
        }
        g_fl_cp_step = step;
        g_fl_diag_dirty = 1u;
        return 0;
    }

    u32 attempted=0;
    /* 1. Upload code page (0x00114000), Bank 22..25, and gamma tables/curves */
    for (u32 i = 0; i < plan->ndata; ++i) {
        const FlSpan *s = &plan->data[i];
        if(g_reuse&(1u<<i))continue;
        if (!s->bytes || !s->size) continue;
        if(i>=11 && !fl_bank_empty(s,i))goto rollback_data;
        attempted|=1u<<i;
        if (ubus_uipc_write_buf(s->addr, s->bytes, s->size) != 0) { g_fl_cp_step = 20u + i; goto rollback_data; }
    }

    /* 2. Initialize 8-byte FlWire control block { magic = FL_MAGIC, active = 0 } */
    {
        u8 wire[8];
        u32 m = FL_MAGIC;
        memcpy(wire, &m, 4u);
        memset(wire + 4u, 0, 4u);
        if (ubus_uipc_write_buf(FL_CONTROL, wire, 8u) != 0) { g_fl_cp_step = 40u; goto rollback_data; }
    }

    if(!fl_check_data(plan,1,1))goto rollback_data;
    {
        u32 magic=0,active=~0u;
        if(!ubus_read_cp_u32(FL_CONTROL,&magic) || magic!=FL_MAGIC ||
           !ubus_read_cp_u32(FL_CONTROL+4u,&active) || active){
            g_bad_reason=BK_WIRE;g_fl_cp_step=240;goto rollback_data;
        }
    }
    /* 3. Flip CP Page 3 L2 PTE 0x015E0050: 0x0011441F -> 0x0011463E (exec) */
    {
        u32 res = 99u;
        if (ubus_uipc_cas_u32(FL_CP_L2_PTE_VA, FL_CP_L2_PTE_STOCK, FL_CP_L2_PTE_EXEC, &res) != 0 ||
            res != 0u) {
            g_fl_cp_step = 41u;
            goto rollback_data;
        }
    }

    /* 4. Install all 8 4-byte Thumb-2 branch sites atomically */
    u32 installed = 0u;
    for (u32 i = 0; i < plan->nsites; ++i) {
        u32 res = 99u;
        if (ubus_uipc_cas_u32(plan->sites[i].pc, plan->sites[i].expected,
                              plan->sites[i].branch, &res) != 0 || res != 0u) {
            g_fl_cp_step = 50u + i;
            /* Ambiguous compare/exchange: never remove code behind a live site. */
            u32 observed=0;
            if(!ubus_read_cp_u32(plan->sites[i].pc,&observed) || observed!=plan->sites[i].expected)return 0;
            while (installed > 0u) {
                --installed;
                u32 r2 = 0u;
                if(ubus_uipc_cas_u32(plan->sites[installed].pc, plan->sites[installed].branch,
                                        plan->sites[installed].expected, &r2)!=0 || r2)return 0;
            }
            u32 r3 = 0u;
            (void)ubus_uipc_cas_u32(FL_CP_L2_PTE_VA, FL_CP_L2_PTE_EXEC, FL_CP_L2_PTE_STOCK, &r3);
            goto rollback_data;
        }
        ++installed;
    }

    __atomic_store_n(&g_fl_cp_installed, 1u, __ATOMIC_RELEASE);
    /* Reinstalled slots start as borrowed unless this same session
       owned them before suspension. Never convert a borrowed match to owned. */
    g_borrowed=g_reuse & ((g_fl_owned && g_wake_pending)?g_borrowed:~0u);
    g_fresh=1;g_fl_owned=1;
    g_fl_cp_step = 100u;
    g_fl_diag_dirty = 1u;
    return 1;

rollback_data:
    {
        u32 pte=0;
        if(!ubus_read_cp_u32(FL_CP_L2_PTE_VA,&pte) || pte!=FL_CP_L2_PTE_STOCK){
            g_cleanup_failed|=0x80000000u;return 0;
        }
        u32 chunks=0;
        if(ubus_uipc_zero_range(FL_CP_PAGE3_BASE,FL_CP_PAGE3_LEN,&chunks)!=0)
            g_cleanup_failed|=0x40000000u;
        for(u32 i=11;i<19;i++)fl_release_bank(plan,i,attempted);
    }
    return 0;
}
int ufl23_cp_ensure_installed(void){
    if(g_fl_suspended || g_fl_failed_closed)return 0;
    ++g_attempt_count;
    int ok=fl_install_once();
    if(!ok && !g_first_failure){
        g_first_failure=g_fl_cp_step;g_first_bank=g_bad_index;
        g_first_reason=g_bad_reason;g_first_nz=g_bad_nz;g_first_mask=g_seen_exact;
    }
    return ok;
}

void ufl23_cp_uninstall_clean(void) {
    g_fl_owned=0;
    if (!__atomic_load_n(&g_fl_cp_installed, __ATOMIC_ACQUIRE)) return;
    int opened_tmp = 0;
    if (!ubus_dma_is_ready()) {
        if (!ubus_dma_setup()) return;
        opened_tmp = 1;
    }

    const FlPlan *plan = fl_plan();
    if (plan && plan->sites && plan->ndata) {
        /* 1. Clear active commit word first so all CP hooks immediately pass through to stock */
        u32 cur_act = 0u, res = 0u;
        if (ubus_read_cp_u32(FL_CONTROL + 4u, &cur_act) && cur_act != 0u) {
            (void)ubus_uipc_cas_u32(FL_CONTROL + 4u, cur_act, 0u, &res);
        }
        /* 2. Reverse-restore all 8 hook sites */
        for (u32 i = plan->nsites; i > 0u; --i) {
            const FlSite *st = &plan->sites[i - 1u];
            (void)ubus_uipc_cas_u32(st->pc, st->branch, st->expected, &res);
        }
        /* Do not retire code or immutable tables while any site is still live. */
        for(u32 i=0;i<plan->nsites;i++){
            u32 seen=0;
            if(!ubus_read_cp_u32(plan->sites[i].pc,&seen) || seen!=plan->sites[i].expected){
                g_cleanup_failed|=0x80000000u;goto incomplete;
            }
        }
        /* 3. Restore Page 3 L2 PTE */
        (void)ubus_uipc_cas_u32(FL_CP_L2_PTE_VA, FL_CP_L2_PTE_EXEC, FL_CP_L2_PTE_STOCK, &res);
        u32 seen=0;
        if(!ubus_read_cp_u32(FL_CP_L2_PTE_VA,&seen) || seen!=FL_CP_L2_PTE_STOCK){
            g_cleanup_failed|=0x80000000u;goto incomplete;
        }
        /* 4. Release only our own intact external tables. */
        u32 chunks=0;
        if(ubus_uipc_zero_range(FL_CP_PAGE3_BASE,FL_CP_PAGE3_LEN,&chunks)!=0)
            g_cleanup_failed|=0x40000000u;
        for(u32 i=11;i<19;i++)fl_release_bank(plan,i,~g_borrowed);
    }

incomplete:
    __atomic_store_n(&g_fl_cp_installed, 0u, __ATOMIC_RELEASE);
    if (opened_tmp && !uai_needs_dma_bus()) {
        ubus_dma_teardown();
    }
}

/* ==================== FlBridge Implementation ==================== */

static int fl_read_cp_color_settings(u8 out9[9]) {
    u32 color_w = 0u;
    if (!ubus_read_cp_u32(FL_CP_SETTINGS_VA + 0x9ECu, &color_w)) return 0;
    out9[0] = (u8)(color_w & 0xFFu);
    u8 blk1[8], blk2[4];
    if (!ubus_read_cp_ro(FL_CP_SETTINGS_VA + 0x9F0u, blk1, 8u)) return 0;
    if (!ubus_read_cp_ro(FL_CP_SETTINGS_VA + 0xC7Au, blk2, 3u)) return 0;
    out9[1] = blk1[0]; /* 0x9f0 contrast */
    out9[2] = blk1[2]; /* 0x9f2 highlights */
    out9[3] = blk1[1]; /* 0x9f1 shadows */
    out9[4] = blk1[3]; /* 0x9f3 fade */
    out9[5] = blk1[4]; /* 0x9f4 saturation */
    out9[6] = blk2[0]; /* 0xc7a sharpness */
    out9[7] = blk2[1]; /* 0xc7b sharpness range */
    out9[8] = blk2[2]; /* 0xc7c clarity */
    return 1;
}

static int fl_bridge_fence(void *owner) {
    (void)owner;
    if (__atomic_load_n(&g_fl_suspended, __ATOMIC_ACQUIRE)) return 0;
    if (uprecap_is_busy()) return 0;
    if (!g_test_mode) {
        if (fl_rd_prop_u32(FL_RVA_PROP_STILL_SHOOT)    != 0u ||
            fl_record_busy() ||
            fl_rd_prop_u32(FL_RVA_PROP_WAIT_FIRST)     != 0u ||
            fl_rd_prop_u32(FL_RVA_PROP_WAIT_MODE_TR)   != 0u ||
            fl_rd_prop_u32(FL_RVA_PROP_MODE_TR_STAT)   != 0u ||
            fl_rd_prop_u32(FL_RVA_PROP_SUSPENDING)     != 0u ||
            fl_rd_prop_u32(FL_RVA_PROP_POWER_OFF)      != 0u) {
            return 0;
        }
    } else if (g_test_busy_mask != 0u) {
        return 0;
    }

    g_fence_opened_dma = 0u;
    if (!ubus_dma_is_ready()) {
        if (!ubus_dma_setup()) return 0;
        g_fence_opened_dma = 1u;
    }
    if (!__atomic_load_n(&g_fl_cp_installed, __ATOMIC_ACQUIRE)) {
        if (!ufl23_cp_ensure_installed()) {
            if (g_fence_opened_dma && !uai_needs_dma_bus()) {
                ubus_dma_teardown();
                g_fence_opened_dma = 0u;
            }
            return 0;
        }
    }
    g_saved_cp_valid = fl_read_cp_color_settings(g_saved_cp_color) ? 1u : 0u;
    g_fl_bridge.request_id = ++g_fl_req_id;
    if (g_fl_bridge.request_id == 0u) g_fl_bridge.request_id = ++g_fl_req_id;
    return 1;
}

static void fl_bridge_resume(void *owner) {
    (void)owner;
    if (g_fence_opened_dma) {
        g_fence_opened_dma = 0u;
        if (!uai_needs_dma_bus()) ubus_dma_teardown();
    }
}

static u32 fl_cb_get_stock(void);
static u32 fl_cb_locked(void);
static u32 fl_cb_fl_locked(void);
static int fade_current(const FlPacket *p,u32 ticket,u32 uid,u32 movie){
    const FlUi *a=&g_fl_ui;
    int k=fl_index(uid);
    if(k<1 || p->kind!=5 || p->key!=0x40f5 || p->token!=g_fl_bridge.request_id ||
       !a->ready || !a->opened || !ticket || a->ticket!=ticket || a->draft.selected!=uid ||
       p->value!=(u8)a->draft.look[k].p[3] || a->flags || !g_saved_cp_valid ||
       !g_fl_bridge.queue.closed || g_fl_bridge.queue.count || !g_fl_cp_installed ||
       g_fl_failed_closed || g_fl_suspended || (g_wake_pending && a->opened!=FL_RESTORE) || fl_compute_flags() ||
       fl_cur_movie()!=movie || fl_cb_get_stock()!=5 || fl_cb_locked() || fl_cb_fl_locked())return 0;
    return !fl_rd_prop_u32(FL_RVA_PROP_WAIT_FIRST) && !fl_rd_prop_u32(FL_RVA_PROP_WAIT_MODE_TR) &&
           !fl_rd_prop_u32(FL_RVA_PROP_MODE_TR_STAT);
}

static int fl_bridge_send9(void *owner, const FlPacket *packets, u32 movie) {
    (void)owner;
    if (!packets || movie > 1u) return 0;
    if (g_test_send9_cb) return g_test_send9_cb(packets, movie);

    u32 ticket=g_fl_ui.ticket,uid=g_fl_ui.draft.selected;
    for (u32 i = 0; i < 9u; ++i) {
        if (ubus_uipc_send_raw((const u8 *)&packets[i], (u32)sizeof(FlPacket)) != 0){
            health.last_phase=2;health.last_mismatch=1u<<i;return 0;
        }
    }
    /* Readback verify all 9 fields in CP SETTINGS (0x0117E6E0 + offset) */
    u32 mismatch=~0u,seen=~0u,streak=0,resent=0,matched=0;
    for (u32 tries = 0; tries < 30u; ++tries) {
        u8 rb[9];
        if (fl_read_cp_color_settings(rb)) {
            mismatch=0;seen=rb[4];
            for(u32 i=0;i<9;i++)if(rb[i]!=(u8)packets[i].value)mismatch|=1u<<i;
            if(!mismatch){
                if(!resent)return 1;
                if(!fade_current(&packets[4],ticket,uid,movie))break;
                if(++matched==2){++action.fade_ok;return 1;}
            }else matched=0;
            streak=mismatch==16u ? streak+1 : 0;
            /* A native FL write can leave only fade stale. Retry just that
             * key once within the original deadline, never on rollback. */
            if(!resent && streak==11 && tries<27 && fade_current(&packets[4],ticket,uid,movie)){
                FlPacket correction=packets[4];
                if(!(correction.token=++g_fl_req_id))correction.token=++g_fl_req_id;
                action.fade_request=correction.token;action.fade_value=correction.value;
                ++action.fade_sent;g_fl_diag_dirty=1;resent=1;
                if(ubus_uipc_send_raw((const u8 *)&correction,sizeof(correction))!=0){
                    ++action.fade_fail;health.last_phase=2;health.last_mismatch=16;return 0;
                }
            }
        }else {streak=0;matched=0;}
        ubus_sleep_us(1000u);
    }
    if(resent)++action.fade_fail;
    rotation.fade_expected=(u8)packets[4].value;rotation.fade_seen=seen;rotation.request=packets[4].token;
    rotation.rollback=packets[4].token!=g_fl_bridge.request_id;
    health.last_phase=3;health.last_mismatch=mismatch;
    return 0;
}

static int fl_bridge_restore_prev(void *owner) {
    (void)owner;
    if (!g_saved_cp_valid) return 1;
    static const u16 keys[9] = {
        0x402Fu, 0x4030u, 0x40F3u, 0x40F4u, 0x40F5u, 0x4031u, 0x4032u, 0x40F6u, 0x40F7u
    };
    FlPacket pkts[9];
    u32 tok = ++g_fl_req_id;
    if (!tok) tok = ++g_fl_req_id;
    for (u32 i = 0; i < 9u; ++i) {
        pkts[i] = (FlPacket){ 5u, keys[i], tok, (u32)g_saved_cp_color[i] };
    }
    return fl_bridge_send9(owner, pkts, fl_cur_movie());
}

static int fl_bridge_stock_dest(void *owner) {
    (void)owner;
    /* Leaving family or entering AUTO/PP/bypass: stock setter handles non-FL packets */
    return 1;
}

/* ==================== FlStorage (Dual-Slot SD Card Persistence) ==================== */

static u8 g_fl_card_drv = 0u;
static u32 readable_slots;
static u8 save_drive;
static int during_save;
static u32 settings_rev; /* odd while either writer is replacing a settings file */

static void fl_build_slot_path(char out[32], u8 drv, const char *name) {
    out[0] = (char)drv;
    out[1] = ':';
    out[2] = '/';
    u32 i = 0u;
    while (name[i] && i + 4u < 32u) { out[3u + i] = name[i]; ++i; }
    out[3u + i] = '\0';
}

static u8 fl_pick_card_drive(void) {
    fl_fsys_drives_fn fn_mask = (fl_fsys_drives_fn)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
    if (!fn_mask) return 0u;
    u32 mask = fn_mask();
    if (!mask) return 0u;
    if (g_fl_card_drv >= 'A' && g_fl_card_drv <= 'Z' && (mask & (1u << (u32)(g_fl_card_drv - 'A')))) {
        return g_fl_card_drv;
    }
    if (mask & (1u << (u32)('B' - 'A'))) { g_fl_card_drv = 'B'; return 'B'; }
    if (mask & (1u << (u32)('A' - 'A'))) { g_fl_card_drv = 'A'; return 'A'; }
    return 0u;
}

static const char *fl_slot_name(u32 slot) {
    return (slot == 0u) ? "A1FL23A.CFG" : "A1FL23B.CFG";
}

static int fl_storage_read(void *ctx, u32 slot, FlRecord *out) {
    (void)ctx;
    if (!out || slot > 1u) return -1;
    if (g_test_st_rd_cb) return g_test_st_rd_cb(slot, out);

    u8 drv = fl_pick_card_drive();
    if(!drv || (during_save && save_drive && drv!=save_drive)){io_failure(1,0);return -1;}
    if(during_save)save_drive=drv;
    fl_fsys_open_fn  fo = (fl_fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fl_fsys_read_fn  fr = (fl_fsys_read_fn)dlsym(RTLD_DEFAULT, "Fsys_Read");
    fl_fsys_close_fn fc = (fl_fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!fo || !fr || !fc) {io_failure(2,0);return -1;}

    char path[32];
    fl_build_slot_path(path, drv, fl_slot_name(slot));
    void *fh = 0;
    if (fo(path, &fh, FL_FSYS_READ_FLAG) != 0 || !fh) return 0;
    if(during_save)readable_slots|=1u<<slot;
    i32 n = fr(fh, out, (i32)sizeof(FlRecord));
    i32 close_rc=fc(fh);
    if(n<0 || close_rc){io_failure(8,n<0?n:close_rc);return -1;}
    return (n == (i32)sizeof(FlRecord)) ? 1 : 0;
}

static int fl_storage_replace_sync(void *ctx, u32 slot, const FlRecord *rec) {
    (void)ctx;
    if (!rec || slot > 1u) return 0;
    if (g_test_st_wr_cb) return g_test_st_wr_cb(slot, rec);

    u8 drv = fl_pick_card_drive();
    if (!drv || (during_save && save_drive!=drv)) return io_failure(1,0);
    fl_fsys_open_fn   fo  = (fl_fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fl_fsys_write_fn  fw  = (fl_fsys_write_fn)dlsym(RTLD_DEFAULT, "Fsys_Write");
    fl_fsys_flush_fn  ffl = (fl_fsys_flush_fn)dlsym(RTLD_DEFAULT, "Fsys_Flush");
    fl_fsys_close_fn  fc  = (fl_fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    fl_fsys_remove_fn frm = (fl_fsys_remove_fn)dlsym(RTLD_DEFAULT, "Fsys_Remove");
    fl_fsys_rename_fn frn = (fl_fsys_rename_fn)dlsym(RTLD_DEFAULT, "Fsys_Rename");
    if (!fo || !fw || !fc || !frm || !frn) return io_failure(2,0);

    char tmp_path[32], dst_path[32];
    fl_build_slot_path(tmp_path, drv, "A1FL23.TMP");
    fl_build_slot_path(dst_path, drv, fl_slot_name(slot));

    void *fh = 0;
    i32 rc=fo(tmp_path,&fh,FL_FSYS_WRITE_TRUNC_FLAG);
    if(rc || !fh)return io_failure(3,rc);
    i32 w = fw(fh, rec, (i32)sizeof(FlRecord));
    i32 flush_rc=ffl?ffl(fh):0;
    i32 close_rc=fc(fh);
    if(w!=(i32)sizeof(FlRecord) || flush_rc || close_rc){
        (void)frm(tmp_path);
        if(w!=(i32)sizeof(FlRecord))return io_failure(4,w);
        return flush_rc?io_failure(5,flush_rc):io_failure(6,close_rc);
    }
    /* Rename joins the source directory to arg2 internally. */
    if(readable_slots&(1u<<slot))(void)frm(dst_path);
    rc=frn(tmp_path,fl_slot_name(slot));
    if(rc){
        (void)frm(tmp_path);
        return io_failure(7,rc);
    }
    return 1;
}

static int fl_storage_replace(void *ctx, u32 slot, const FlRecord *rec) {
    __atomic_fetch_add(&settings_rev, 1u, __ATOMIC_ACQ_REL);
    int ok = fl_storage_replace_sync(ctx, slot, rec);
    __atomic_fetch_add(&settings_rev, 1u, __ATOMIC_ACQ_REL);
    return ok;
}

static const FlStorage g_fl_storage = {
    .ctx          = 0,
    .read         = fl_storage_read,
    .replace_sync = fl_storage_replace,
};

/* ==================== libObj.so UXC Bank Locator & FlRegistry ==================== */

#include "rotation.h"

static int fl_reg_seal(void *ctx, const void *ptr, size_t len) {
    (void)ctx;
    if (!ptr || len < fl_image_size() || ((uintptr_t)ptr & 4095u)) return 0;
    if (!g_no_mprotect) {
        size_t aligned = (len + 4095u) & ~(size_t)4095u;
        if(fl_sc6(FL_SYS_mprotect, (i64)ptr, (i64)aligned, FL_PROT_READ, 0, 0, 0))return 0;
        fl_image_sealed(ptr,ptr==portrait_buf);
    }
    return 1;
}

static u32 fl_display_get(void);
static u32 fl_menu_set(u32 uid);
static u32 fl_anchor_set(u32 uid);
static u32 fl_menu_select(u32 key);
static int fl_reg_replace(void *ctx, u32 kind, u32 key, uintptr_t old_v, uintptr_t new_v) {
    (void)ctx;
    if (kind == FL_UXC) {
        if(key!=FL_UXC_KEY || !pair_mgr)return 0;
        uintptr_t from=(uintptr_t)&g_fl_bindings.old,to=(uintptr_t)&g_fl_bindings.overlay;
        if(old_v==from && new_v==to)return image_change(1);
        if(old_v==to && new_v==from)return image_change(0);
        return 0;
    }
    if (kind == FL_OSD) {
        return fl_patch_data_ptr(&g_appfw_elf, g_appfw_base + (uintptr_t)key,
                                 old_v, new_v, g_no_mprotect);
    }
    if (kind == FL_SETTING) {
        if(new_v==(uintptr_t)&g_fl_view.parent || new_v==(uintptr_t)&g_fl_view.anchor) {
            uintptr_t ptr=(uintptr_t)fl_display_get;
            memcpy(&((FlParent *)new_v)->words[30],&ptr,sizeof(ptr));
            ptr=(uintptr_t)(new_v==(uintptr_t)&g_fl_view.anchor?fl_anchor_set:fl_menu_set);
            memcpy(&((FlParent *)new_v)->words[32],&ptr,sizeof(ptr));
            ptr=(uintptr_t)fl_menu_select;
            memcpy(&((FlParent *)new_v)->words[34],&ptr,sizeof(ptr));
        }
        return fl_rb_replace((FlStdMap *)(g_appfw_base + FL_RVA_DICT_SETTING), 0, key, old_v, new_v);
    }
    if (kind == FL_OPTION) {
        return fl_rb_replace((FlStdMap *)(g_appfw_base + FL_RVA_DICT_OPT), 0, key, old_v, new_v);
    }
    if (kind == FL_PARENT) {
        return fl_rb_replace((FlStdMap *)(g_appfw_base + FL_RVA_DICT_PARENT), 1, key, old_v, new_v);
    }
    return 0;
}

static const FlRegistry g_fl_registry = {
    .ctx     = 0,
    .seal    = fl_reg_seal,
    .replace = fl_reg_replace,
};

/* ==================== Scene 199 Detail Controller Vtable Interception ==================== */
/* Intercepts ALL detail edits for FL2 (17) / FL3 (18) BEFORE Sony's setting setters run.
 * NEVER touches B+0x0728b808 display columns, ordinary FL, or Custom 2! */

static fl_vtab_m0_fn g_orig_dt_up     = 0;
static fl_vtab_m0_fn g_orig_dt_down   = 0;
static fl_vtab_m0_fn g_orig_dt_right  = 0;
static fl_vtab_m0_fn g_orig_dt_left   = 0;
static fl_vtab_m0_fn g_orig_dt_enter  = 0;
static fl_vtab_m1_fn g_orig_dt_menu   = 0;
static fl_vtab_m0_fn g_orig_dt_step_p = 0;
static fl_vtab_m0_fn g_orig_dt_step_m = 0;
static fl_vtab_m0_fn g_orig_dt_reset  = 0;

#include "present.inc"
#include "self_view.inc"
static u32 fl_active_alias_uid(void) {
    u32 uid = fl_get();
    return (uid == 17u || uid == 18u) ? uid : 0u;
}

static u32 fl_ensure_open_ticket(u32 source) {
    if (g_fl_ui.opened && g_fl_ui.ticket) return g_fl_ui.ticket;
    u32 t = fl_show(source);
    if (t && (g_fl_ui.current.selected == 17u || g_fl_ui.current.selected == 18u)) {
        (void)fl_set(g_fl_ui.current.selected);
    }
    return g_fl_ui.opened ? g_fl_ui.ticket : 0u;
}

static u32 fl_detail_focused_field(void *self) {
    if (g_test_mode) return g_test_detail_field;
    if (!self || !g_appfw_base) return 0u;
    return ((fl_detail_field_fn)(g_appfw_base + FL_RVA_DETAIL_GET_FIELD))(self);
}

static int fl_detail_step(void *self, int delta) {
    u32 uid = fl_active_alias_uid();
    if (!uid) return 0; /* not FL2/FL3 -> pass through to Sony stock */
    u32 f = fl_detail_focused_field(self);
    if (f < 1u || f > 8u) return 0; /* field 0 is look selector -> pass through */
    u32 field = f - 1u;
    u32 t = fl_ensure_open_ticket(FL_MENU);
    if (!t) return 1; /* block stock write even if busy/locked! */
    restore_draft_levels();
    int32_t vals[8];
    u32 star = 0u;
    if (fl_detail_read(&g_fl_ui, uid, vals, &star)) {
        int value=(int)vals[field]+delta;
        int ok=fl_input(t,FL_DETAIL,field,value);
        if(ok)note_edit(t,uid,1u<<field);
        if(ok)capture_levels(uid,field);
        look_change(uid,field,value,ok);
        if(ok && !g_test_mode)(void)refresh_field(self);
        __atomic_fetch_add(&g_fl_detail_hits, 1u, __ATOMIC_RELAXED);
    }
    return 1; /* handled: suppress Sony stock 0x1e68864 / 0x223eb64! */
}

static u32 fl_hook_dt_up(void *self) {
    u32 orient_flag = self ? *(const u32 *)((const u8 *)self + 0x180u) : 0u;
    if (!orient_flag && fl_detail_step(self, +1)) return 1u;
    return g_orig_dt_up ? g_orig_dt_up(self) : 1u;
}

static u32 fl_hook_dt_down(void *self) {
    u32 orient_flag = self ? *(const u32 *)((const u8 *)self + 0x180u) : 0u;
    if (!orient_flag && fl_detail_step(self, -1)) return 1u;
    return g_orig_dt_down ? g_orig_dt_down(self) : 1u;
}

static u32 fl_hook_dt_right(void *self) {
    u32 orient_flag = self ? *(const u32 *)((const u8 *)self + 0x180u) : 0u;
    if (orient_flag && fl_detail_step(self, +1)) return 1u;
    return g_orig_dt_right ? g_orig_dt_right(self) : 1u;
}

static u32 fl_hook_dt_left(void *self) {
    u32 orient_flag = self ? *(const u32 *)((const u8 *)self + 0x180u) : 0u;
    if (orient_flag && fl_detail_step(self, -1)) return 1u;
    return g_orig_dt_left ? g_orig_dt_left(self) : 1u;
}

static u32 fl_hook_dt_step_p(void *self) {
    if (fl_detail_step(self, +1)) return 1u;
    return g_orig_dt_step_p ? g_orig_dt_step_p(self) : 1u;
}

static u32 fl_hook_dt_step_m(void *self) {
    if (fl_detail_step(self, -1)) return 1u;
    return g_orig_dt_step_m ? g_orig_dt_step_m(self) : 1u;
}

static u32 fl_hook_dt_reset(void *self) {
    if (fl_active_alias_uid()) {
        u32 t = fl_ensure_open_ticket(FL_MENU);
        if (t) {
            int ok=fl_input(t,FL_RESET,0,0);
            if(ok)note_edit(t,g_fl_ui.draft.selected,255);
            if(ok)capture_levels(g_fl_ui.draft.selected,255);
            look_change(g_fl_ui.draft.selected,255,0,ok);
            if(ok && !g_test_mode)(void)refresh_field(self);
            __atomic_fetch_add(&g_fl_detail_hits, 1u, __ATOMIC_RELAXED);
        }
        return 1u; /* suppress Sony 0x22e8334 reset of stock FL! */
    }
    return g_orig_dt_reset ? g_orig_dt_reset(self) : 1u;
}

static u32 fl_hook_dt_enter(void *self) {
    if (fl_active_alias_uid() && g_fl_ui.opened && g_fl_ui.ticket) {
        u32 dest=g_fl_ui.draft.selected;
        int rc = fl_input(g_fl_ui.ticket, FL_ACCEPT, fl_cur_movie(), 1);
        if (rc == FL_OK) {
            if(edit_ticket==g_fl_ui.ticket)changed|=edits;
            __atomic_fetch_add(&g_fl_commits_ok, 1u, __ATOMIC_RELAXED);
            __atomic_store_n(&g_fl_save_dirty, 1u, __ATOMIC_RELEASE);
        } else {
            fl_fault(1,rc,g_fl_native.get_stock(),dest);
            /* Owner handles ambiguous state only after returning to idle. */
        }
        look_sync();
        return 1u; /* suppress Sony stock confirm write to ordinary FL / Custom 2 */
    }
    return g_orig_dt_enter ? g_orig_dt_enter(self) : 1u;
}

static u32 fl_hook_dt_menu(void *self, void *arg1) {
    if (g_fl_ui.opened && g_fl_ui.ticket) {
        u32 id=g_fl_ui.draft.selected;
        if((id!=17 && id!=18) || !(__atomic_load_n(pending_levels+id-17,__ATOMIC_ACQUIRE)&255u))
            (void)fl_input(g_fl_ui.ticket, FL_BACK, 0u, 0);
    }
    look_sync();
    return g_orig_dt_menu ? g_orig_dt_menu(self, arg1) : 1u;
}

typedef struct { u32 vtab_rva; u32 orig_rva; uintptr_t hook_addr; } FlVtabSlot;

static int fl_install_detail_vtab_hooks(void) {
    if (__atomic_load_n(&g_fl_vtab_hooked, __ATOMIC_ACQUIRE)) return 1;
    const FlVtabSlot slots[9] = {
        { FL_RVA_VTAB_UP,     FL_RVA_FN_UP,     (uintptr_t)fl_hook_dt_up     },
        { FL_RVA_VTAB_DOWN,   FL_RVA_FN_DOWN,   (uintptr_t)fl_hook_dt_down   },
        { FL_RVA_VTAB_RIGHT,  FL_RVA_FN_RIGHT,  (uintptr_t)fl_hook_dt_right  },
        { FL_RVA_VTAB_LEFT,   FL_RVA_FN_LEFT,   (uintptr_t)fl_hook_dt_left   },
        { FL_RVA_VTAB_ENTER,  FL_RVA_FN_ENTER,  (uintptr_t)fl_hook_dt_enter  },
        { FL_RVA_VTAB_MENU,   FL_RVA_FN_MENU,   (uintptr_t)fl_hook_dt_menu   },
        { FL_RVA_VTAB_STEP_P, FL_RVA_FN_STEP_P, (uintptr_t)fl_hook_dt_step_p },
        { FL_RVA_VTAB_STEP_M, FL_RVA_FN_STEP_M, (uintptr_t)fl_hook_dt_step_m },
        { FL_RVA_VTAB_RESET,  FL_RVA_FN_RESET,  (uintptr_t)fl_hook_dt_reset  },
    };
    for (u32 i = 0; i < 9u; ++i) {
        uintptr_t cur = __atomic_load_n((const uintptr_t *)(g_appfw_base + slots[i].vtab_rva), __ATOMIC_ACQUIRE);
        if (cur != g_appfw_base + slots[i].orig_rva) return 0;
    }
    g_orig_dt_up     = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_UP);
    g_orig_dt_down   = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_DOWN);
    g_orig_dt_right  = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_RIGHT);
    g_orig_dt_left   = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_LEFT);
    g_orig_dt_enter  = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_ENTER);
    g_orig_dt_menu   = (fl_vtab_m1_fn)(g_appfw_base + FL_RVA_FN_MENU);
    g_orig_dt_step_p = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_STEP_P);
    g_orig_dt_step_m = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_STEP_M);
    g_orig_dt_reset  = (fl_vtab_m0_fn)(g_appfw_base + FL_RVA_FN_RESET);

    for (u32 i = 0; i < 9u; ++i) {
        if (!fl_patch_data_ptr(&g_appfw_elf, g_appfw_base + slots[i].vtab_rva,
                               g_appfw_base + slots[i].orig_rva, slots[i].hook_addr,
                               g_no_mprotect)) {
            while (i > 0u) {
                --i;
                (void)fl_patch_data_ptr(&g_appfw_elf, g_appfw_base + slots[i].vtab_rva,
                                        slots[i].hook_addr, g_appfw_base + slots[i].orig_rva,
                                        g_no_mprotect);
            }
            return 0;
        }
    }
    __atomic_store_n(&g_fl_vtab_hooked, 1u, __ATOMIC_RELEASE);
    return 1;
}

static void fl_uninstall_detail_vtab_hooks(void) {
    if (!__atomic_load_n(&g_fl_vtab_hooked, __ATOMIC_ACQUIRE)) return;
    const FlVtabSlot slots[9] = {
        { FL_RVA_VTAB_UP,     FL_RVA_FN_UP,     (uintptr_t)fl_hook_dt_up     },
        { FL_RVA_VTAB_DOWN,   FL_RVA_FN_DOWN,   (uintptr_t)fl_hook_dt_down   },
        { FL_RVA_VTAB_RIGHT,  FL_RVA_FN_RIGHT,  (uintptr_t)fl_hook_dt_right  },
        { FL_RVA_VTAB_LEFT,   FL_RVA_FN_LEFT,   (uintptr_t)fl_hook_dt_left   },
        { FL_RVA_VTAB_ENTER,  FL_RVA_FN_ENTER,  (uintptr_t)fl_hook_dt_enter  },
        { FL_RVA_VTAB_MENU,   FL_RVA_FN_MENU,   (uintptr_t)fl_hook_dt_menu   },
        { FL_RVA_VTAB_STEP_P, FL_RVA_FN_STEP_P, (uintptr_t)fl_hook_dt_step_p },
        { FL_RVA_VTAB_STEP_M, FL_RVA_FN_STEP_M, (uintptr_t)fl_hook_dt_step_m },
        { FL_RVA_VTAB_RESET,  FL_RVA_FN_RESET,  (uintptr_t)fl_hook_dt_reset  },
    };
    for (u32 i = 9u; i > 0u; --i) {
        (void)fl_patch_data_ptr(&g_appfw_elf, g_appfw_base + slots[i - 1u].vtab_rva,
                                slots[i - 1u].hook_addr, g_appfw_base + slots[i - 1u].orig_rva,
                                g_no_mprotect);
    }
    __atomic_store_n(&g_fl_vtab_hooked, 0u, __ATOMIC_RELEASE);
}

/* ==================== FlNative Callbacks ==================== */

static fl_get_u32_fn g_stock_cl_get       = 0;
static fl_set_u32_fn g_stock_cl_set       = 0;
static fl_set_u32_fn g_stock_cl_select    = 0;
static fl_get_u32_fn g_stock_cl_locked    = 0;
static fl_get_u32_fn g_stock_cl_fl_locked = 0;

static u32 fl_cb_get_stock(void)        { return g_stock_cl_get ? g_stock_cl_get() : 5u; }
static u32 fl_cb_set_stock(u32 v)       { return g_stock_cl_set ? g_stock_cl_set(v) : 0u; }
static u32 fl_cb_select_stock(u32 key)  { return g_stock_cl_select ? g_stock_cl_select(key) : 0u; }
static u32 fl_cb_locked(void)           { return g_stock_cl_locked ? g_stock_cl_locked() : 0u; }
static u32 fl_cb_fl_locked(void)        { return g_stock_cl_fl_locked ? g_stock_cl_fl_locked() : 0u; }

static u32 fl_cb_leave_family(u32 key, u32 by_id) {
    /* Resolve ST alias 5203 back to stock ST option key 1925 / uid 0 */
    if (by_id && key == FL_ST) key = 1925u;
    int rc = fl_bypass(&g_fl_ui, fl_compute_flags(), &g_fl_ops);
    if (rc != FL_OK) return 0u;
    u32 uid=by_id?fl_uid(key):key;
    if(uid>15u)return 0;
    if(fl_cb_get_stock()!=uid){
        if(by_id)fl_cb_select_stock(key);
        else fl_cb_set_stock(key);
    }
    return fl_cb_get_stock()==uid;
}

/* ==================== Publish / Unpublish Lifecycle ==================== */

static int fl_read_stock_fl_levels(FlLevels *out) {
    static const int8_t lo[8] = { -9, -9, -9, 0, -9, 0, 1, 0 };
    static const int8_t hi[8] = {  9,  9,  9, 9,  9, 9, 5, 9 };
    /* Pure read-only snapshot of ordinary FL (index 5) at init; NEVER writes B+0x0728b808! */
    const u8 *base = (const u8 *)(g_appfw_base + FL_RVA_CL_DETAIL_BASE);
    for (u32 j = 0; j < 8u; ++j) {
        int32_t v = *(const int32_t *)(base + (size_t)j * FL_RVA_CL_DETAIL_STRIDE + 5u * 4u);
        if (v < lo[j] || v > hi[j]) {
            *out = (FlLevels){{ 0, 0, 0, 0, 0, 4, 3, 1 }};
            return 1;
        }
        out->p[j] = (int8_t)v;
    }
    return 1;
}

static int fl_in_dial_scene(void){
    if(!g_appfw_base || g_fl_last_scene==~0u || g_fl_suspended || g_wake_pending || !g_fl_cp_installed)return 0;
    u32 scene=__atomic_load_n((const volatile u32 *)(g_appfw_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE);
    return scene!=699 && fl_is_standby_scene(scene);
}
#include "display.h"
#include "wake.h"
/* Express only local physical dial deltas in the expanded logical order.
 * Larger jumps, menu/Fn and transitions across scene boundaries stay absolute. */
static u32 fl_predict(u32 raw){
    if(!g_dial.valid || g_fl_ui.opened || !g_fl_ui.ready || g_fl_ui.flags ||
       !fl_is_standby_scene(g_fl_last_scene) || g_fl_last_scene==699 || !fl_in_dial_scene())return ~0u;
    u32 from=g_dial.last;
    if(from<4 || from>6 || raw<3 || raw>7 || raw==from)return ~0u;
    int delta=(int)raw-(int)from;
    if(delta>2 || delta< -2 || (from==4 && raw<4) || (from==6 && raw>6))return ~0u;
    if((delta==2 || delta== -2) && g_fl_last_scene!=*(volatile u32*)(g_appfw_base+FL_RVA_SCENE_ID))return ~0u;
    u32 uid=(g_fl_ui.active&3)?g_fl_ui.current.selected:5;
    int pos=from==4?0:from==6?4:uid==17?2:uid==18?3:1;
    static const u32 order[]={3,4,5,17,18,6,7};
    return order[1+pos+delta];
}
static __attribute__((noinline,used)) u32 fl_display_get(void){
    u32 v=fl_get();
    if(!g_fl_ui_published || g_fl_failed_closed || g_fl_suspended || !g_fl_ui.ready)return v;
    if(g_wake_pending)return wake_view(v);
    /* A lock can make fl_get return the shared physical cell. Keep an
       uncommitted preview strictly inside the originating menu. */
    u32 ticket=__atomic_load_n(&choice.ticket,__ATOMIC_ACQUIRE);
    if(ticket && g_fl_ui.opened && g_fl_ui.ticket==ticket && !g_fl_ui.flags &&
       g_fl_ui.draft.selected==choice.uid && choice.mode==fl_cur_movie() &&
       !fl_is_standby_scene(action.scene) && !choice.at_idle &&
       (fn_scene()==action.scene || (fn_page(action.scene) && fn_page(fn_scene()))) &&
       fl_cb_get_stock()==choice.raw)return choice.uid;
    if(!g_fl_ui.flags && v==5 && (g_fl_ui.active&3u) && (g_fl_ui.active&8u) &&
       fl_valid(g_fl_ui.active) && g_fl_ui.movie==fl_cur_movie() &&
       fl_index(g_fl_ui.current.selected)==(int)(g_fl_ui.active&3u) &&
       fl_cb_get_stock()==5 && (fl_cb_locked() || fl_cb_fl_locked()))return g_fl_ui.current.selected;
    /* Capture locks editing only. Show the confirmed variant while recording. */
    if(g_fl_ui.flags && !(g_fl_ui.flags&~(FL_RECORDING|FL_BURST|FL_PRECAP|FL_DEVELOP)) &&
       (g_fl_ui.active&8u) && fl_valid(g_fl_ui.active) && g_fl_ui.movie==fl_cur_movie() &&
       fl_cb_get_stock()==5)return g_fl_ui.current.selected;
    if(g_fl_ui.opened || !g_dial.valid || g_fl_ui.flags)return v;
    u32 raw=fl_cb_get_stock();
    if(raw==g_dial.last || fl_cb_locked() || fl_cb_fl_locked())return v;
    u32 dest=fl_predict(raw);
    return dest==~0u?v:dest;
}
static int fl_poll_edge(u32 raw){
    u32 prev=g_dial.last, dest=fl_predict(raw);
    if(dest==~0u || !(prev+2==raw || raw+2==prev))
        return fl_dial_poll(&g_dial,raw,fl_cur_movie(),1);
    if(fl_cb_locked() || fl_cb_fl_locked())return FL_BUSY;
    ++evt.double_steps;
    if(fl_index(dest)<0){
        if(!fl_cb_leave_family(dest,0))return FL_REJECT;
        fl_forget_preview();fl_dial_sync(&g_dial,dest);return FL_OK;
    }
    /* 17/18 are absolute even during standby. An explicit FL destination is
       also absolute from the physical carrier, or may be the reverse step. */
    if(!fl_set(dest))return FL_REJECT;
    int rc=fl_input(g_fl_ui.ticket,FL_ACCEPT,fl_cur_movie(),1);
    if(rc!=FL_OK){
        if(g_fl_ui.opened)fl_forget_preview();
        if(fl_cb_get_stock()!=prev)fl_cb_set_stock(prev);
        if(fl_cb_get_stock()!=prev)return FL_UNKNOWN;
    }
    fl_dial_sync(&g_dial,fl_cb_get_stock());
    return rc;
}
static int fl_try_publish_ui(void) {
    if (__atomic_load_n(&g_fl_ui_published, __ATOMIC_ACQUIRE)) return 1;
    if (__atomic_load_n(&g_fl_failed_closed, __ATOMIC_ACQUIRE)) { g_fl_ui_step = 1u; return 0; }
    if (!g_appfw_base || !g_libobj_base) { g_fl_ui_step = 2u; return 0; }

    if (!g_rb_ins_fn) {
        g_rb_ins_fn = (rb_ins_rebal_fn)dlsym(
            RTLD_DEFAULT, "_ZSt29_Rb_tree_insert_and_rebalancebPSt18_Rb_tree_node_baseS0_RS_");
    }
    if (!g_rb_erase_fn) {
        g_rb_erase_fn = (rb_erase_rebal_fn)dlsym(
            RTLD_DEFAULT, "_ZSt28_Rb_tree_rebalance_for_erasePSt18_Rb_tree_node_baseRS_");
    }
    if (!g_rb_ins_fn || !g_rb_erase_fn) { g_fl_ui_step = 3u; return 0; }

    if (!fl_parse_elf(g_appfw_base, &g_appfw_elf)) {
        g_fl_ui_step = 4u;
        __atomic_store_n(&g_fl_failed_closed, 1u, __ATOMIC_RELEASE);
        return 0;
    }

    /* 1. Verify dictionary counts strictly match post-RT842 (1351 / 5253 / 5253) */
    FlStdMap *m_set = (FlStdMap *)(g_appfw_base + FL_RVA_DICT_SETTING);
    FlStdMap *m_opt = (FlStdMap *)(g_appfw_base + FL_RVA_DICT_OPT);
    FlStdMap *m_par = (FlStdMap *)(g_appfw_base + FL_RVA_DICT_PARENT);
    if (m_set->count != 1351u || m_opt->count != 5253u || m_par->count != 5253u) { g_fl_ui_step = 5u; return 0; }

    /* 2. Verify private keys 1481 / 5201 / 5202 / 5203 are free */
    if (fl_rb_find(m_set, FL_OWNER) || fl_rb_find(m_opt, FL_X2) ||
        fl_rb_find(m_opt, FL_X3)    || fl_rb_find(m_opt, FL_ST) ||
        fl_rb_find(m_par, FL_X2)    || fl_rb_find(m_par, FL_X3) ||
        fl_rb_find(m_par, FL_ST)) {
        g_fl_ui_step = 6u;
        return 0;
    }

    /* 3. Only the 34 verified ILCE-1 language settings */
    u32 lang = fl_cur_lang();
    if (lang >= 34u) { g_fl_ui_step = 7u; return 0; }

    /* Delay native references until all local prerequisites pass. */
    /* 6. Wire bridge + FlUi + FlNative */
    FlLevels stock_fl;
    (void)fl_read_stock_fl_levels(&stock_fl);
    if (!fl_init(&g_fl_ui, &stock_fl, 1u)) { g_fl_ui_step = 61u; return 0; }
    fl23_at_publish=g_fl_ui.current;changed=edit_ticket=edits=0;

    memset(&g_fl_bridge, 0, sizeof(g_fl_bridge));
    g_fl_bridge.ui                = &g_fl_ui;
    g_fl_bridge.owner             = 0;
    g_fl_bridge.fence             = fl_bridge_fence;
    g_fl_bridge.resume            = fl_bridge_resume;
    g_fl_bridge.send9             = fl_bridge_send9;
    g_fl_bridge.request_id        = ++g_fl_req_id;
    g_fl_bridge.restore_previous  = fl_bridge_restore_prev;
    g_fl_bridge.stock_destination = fl_bridge_stock_dest;
    if (!fl_bridge(&g_fl_bridge, &g_fl_ops)) { g_fl_ui_step = 62u; return 0; }

    g_stock_cl_get       = (fl_get_u32_fn)(g_appfw_base + FL_RVA_CL_GET_STOCK);
    g_stock_cl_set       = (fl_set_u32_fn)(g_appfw_base + FL_RVA_CL_SET_STOCK);
    g_stock_cl_select    = (fl_set_u32_fn)(g_appfw_base + FL_RVA_CL_SELECT_STOCK);
    g_stock_cl_locked    = (fl_get_u32_fn)(g_appfw_base + FL_RVA_CL_LOCKED);
    g_stock_cl_fl_locked = (fl_get_u32_fn)(g_appfw_base + FL_RVA_CL_FL_LOCKED);

    g_fl_native = (FlNative){
        .ui           = &g_fl_ui,
        .view         = &g_fl_view,
        .ops          = &g_fl_ops,
        .get_stock    = fl_cb_get_stock,
        .set_stock    = fl_cb_set_stock,
        .select_stock = fl_cb_select_stock,
        .locked       = fl_cb_locked,
        .fl_locked    = fl_cb_fl_locked,
        .leave_family = fl_cb_leave_family,
        .source       = 0u,
        .picked       = 0u,
    };

    if (!acquire_pair()) {rotation.rejects++;return 0;}
    /* 7. Intercept Scene 199 detail controller vtable FIRST (mandatory per INTEGRATION.md #4) */
    if (!fl_install_detail_vtab_hooks()) { g_fl_ui_step = 63u; image_release(); return 0; }

    /* 8. Publish complete 14-step reversible FlBindings (UXC + 4 OSD + dictionaries) */
    FlMount m = {
        .settings = 1351u,
        .options  = 5253u,
        .parents  = 5253u,
        .verified = 1u,
        .language = lang,
        .portrait = fl_cur_portrait(),
        .parent   = (const FlParent *)(g_appfw_base + FL_RVA_CL_PARENT_ROW),
        .rows     = (const FlOption *)(g_appfw_base + FL_RVA_CL_OPTION_ROWS),
        .icons    = {
            (const u32 *)(g_appfw_base + 0x030DCDF8u),
            (const u32 *)(g_appfw_base + 0x030DCF30u),
            (const u32 *)(g_appfw_base + 0x030DD068u),
            (const u32 *)(g_appfw_base + 0x030DD1A0u),
        },
        .base     = g_appfw_base,
    };

    memset(&g_fl_bindings, 0, sizeof(g_fl_bindings));
    int rc = fl_publish(&g_fl_bindings, &g_fl_native, &m, &g_fl_registry,
                        image_pair[0].base, FL_UXC_OLD_SIZE, g_uxc_ram, g_uxc_ram_cap);
    if (rc != FL_OK) {
        g_fl_ui_step = (rc == FL_UNKNOWN) ? 65u : 64u;
        fl_uninstall_detail_vtab_hooks();
        image_release();
        if (rc == FL_UNKNOWN) {
            __atomic_store_n(&g_fl_failed_closed, 1u, __ATOMIC_RELEASE);
        }
        return 0;
    }

    fl_dial_bind(&g_dial,fl_in_dial_scene);
    __atomic_store_n(&g_fl_ui_published, 1u, __ATOMIC_RELEASE);
    if(!g_test_mode){(void)look_install();(void)self_install();(void)pb_install();}
    g_fl_ui_step = 100u;
    g_fl_diag_dirty = 1u;
    return 1;
}

static void fl_try_unpublish_ui(void) {
    if (!__atomic_load_n(&g_fl_ui_published, __ATOMIC_ACQUIRE)) return;
    self_drop();
    look_drop();
    pb_drop();
    int rc = fl_unpublish(&g_fl_bindings, &g_fl_registry);
    if(rc==FL_OK)image_release();
    fl_uninstall_detail_vtab_hooks();
    __atomic_store_n(&g_fl_ui_published, 0u, __ATOMIC_RELEASE);
    if (rc == FL_UNKNOWN) {
        __atomic_store_n(&g_fl_failed_closed, 1u, __ATOMIC_RELEASE);
    }
}

/* ==================== Public V2 Lifecycle Entrypoints ==================== */

void ufl23_boot_init(u64 appfw_base, u64 libobj_base, int card_mode, int test_mode) {
    g_appfw_base  = (uintptr_t)appfw_base;
    g_libobj_base = (uintptr_t)libobj_base;
    g_card_mode   = card_mode ? 1 : 0;
    g_test_mode   = test_mode ? 1 : 0;
    g_fl_cp_retry_cnt = 0u;
    g_fl_cp_next_ns   = 0ull;
    g_fl_ui_retry_cnt = 0u;
    g_fl_ui_next_ns   = 0ull;
    __atomic_store_n(&g_fl_suspended, 0u, __ATOMIC_RELEASE);
}

void ufl23_reset(void) {
    __atomic_store_n(&g_fl_suspended, 0u, __ATOMIC_RELEASE);
    g_fl_last_scene = 0xFFFFFFFFu;
}

void ufl23_detach(void) {
    __atomic_store_n(&g_fl_suspended, 1u, __ATOMIC_RELEASE);
    if (__atomic_load_n(&g_fl_ui_published, __ATOMIC_ACQUIRE)) {
        fl_status(&g_fl_ui, FL_SLEEP);
    }
}

/* No UIPC at the power/USB boundary. Rejoin from the idle owner only. */
void ufl23_pause_for_suspend(void) {
    __atomic_store_n(&g_fl_suspended,1u,__ATOMIC_RELEASE);
    wake_clear(1);
    if(choice.ticket){choice.ticket=0;++action.dropped;action.reason=10;}
    if(g_fl_ui_published){
        fl_forget_preview();
        fl_status(&g_fl_ui,FL_SLEEP);
        fl_icon_state(&g_fl_view,5);
    }
    retry.uid=0;mode_tries=0;mode_due=0;
    g_dial.valid=0;
    g_wake_pending=1;
    __atomic_store_n(&g_fl_cp_installed,0u,__ATOMIC_RELEASE);
}
void ufl23_resume_from_suspend(void) {
    /* The pre-capture state is still ST_SUSPENDED here. Never begin a
       transaction in this call or carry its PRECAP flag into a new session. */
    g_fl_cp_retry_cnt=0;g_fl_cp_next_ns=0;
    g_restore_attempts=0;g_restore_after=0;g_wake_pending=1;next_check=0;
    g_fl_last_scene=~0u;
    g_fl_diag_dirty=1;
    __atomic_store_n(&g_fl_suspended,0u,__ATOMIC_RELEASE);
}
static void fl_quarantine(void){
    __atomic_store_n(&g_fl_failed_closed,1u,__ATOMIC_RELEASE);
    g_fl_diag_dirty=1;
    if(g_fl_ui_published){
        fl_forget_preview();
        fl_status(&g_fl_ui,FL_LOCK);
        fl_icon_state(&g_fl_view,5);
        /* Called only at a verified idle standby boundary. */
        fl_try_unpublish_ui();
    }
}
static int fl_rejoin(u32 flags,u32 dest){
    FlUi *ui=&g_fl_ui;
    if(!g_fl_ui_published){g_wake_pending=0;return FL_OK;}
    if(flags || uprecap_is_busy())return FL_BUSY;
    if(!ui->ready || g_fl_bridge.queue.count || g_fl_bridge.queue.closed)return FL_UNKNOWN;
    /* If a cold install reset the CP word, only the confirmed selection and
       private levels survive. No pre-sleep transaction can be outstanding. */
    u32 expected=ui->active;
    int restore=(expected&8u)!=0;
    if(restore && (!fl_valid(expected) || fl_index(ui->current.selected)!=(int)(expected&3u)))
        return FL_UNKNOWN;
    u32 old_raw=fl_cb_get_stock();
    int adopt=fl_index(dest)>=0;
    fl_status(ui,0);
    int rc=FL_OK;
    if(restore || adopt){
        u32 t=fl_begin(ui,FL_RESTORE);
        if(!t)rc=FL_REJECT;
        else if(fl_cb_get_stock()!=5 && (fl_cb_set_stock(5),fl_cb_get_stock()!=5))rc=FL_REJECT;
        else {
            u32 epoch=ui->epoch;
            if(adopt)ui->draft.selected=dest;
            if(g_fresh){ui->active=0;ui->epoch=0;}
            rc=fl_commit(ui,t,fl_cur_movie(),1,&g_fl_ops);
            if(rc!=FL_OK && g_fresh){ui->active=expected;ui->epoch=epoch;}
        }
    }else if(g_fresh){
        ui->active=0;ui->epoch=0;
    }
    if(rc!=FL_OK){
        if(adopt && rc!=FL_UNKNOWN && old_raw<16 && old_raw!=5 && fl_cb_get_stock()==5)
            fl_cb_set_stock(old_raw);
        fl_cancel(ui);
        fl_status(ui,FL_SLEEP);
        fl_icon_state(&g_fl_view,5);
        return rc;
    }
    fl_forget_preview();
    fl_dial_sync(&g_dial,fl_cb_get_stock());
    ++health.wakes;
    g_wake_pending=0;g_fresh=0;g_fl_diag_dirty=1;
    return FL_OK;
}
#include "restore.h"
/* RT907, adapter for the published parent and its aliases. This owns no
 * alternate settings. The ordinary UI ticket remains the cancellation key. */
static u32 menu_locks(void){
    return (fl_cb_locked()!=0) | ((u32)(fl_cb_fl_locked()!=0)<<1);
}
static void clear_choice(u32 why){
    if(!choice.ticket)return;
    choice.ticket=0;
    if(why){++action.dropped;action.reason=why;}
    g_fl_diag_dirty=1;
}
static void note_wait(u32 locks,u32 flags){
    if(!choice.waiting){
        choice.waiting=1;choice.since=elapsed_ms;
        ++action.held;g_fl_diag_dirty=1;
    }
    action.locks|=locks;action.flags|=flags;
}
static u32 menu_route(u32 uid,u32 key,u32 by_id){
    FlUi *a=&g_fl_ui;
    if(!g_fl_ui_published || g_fl_suspended || g_fl_failed_closed ||
       !a->ready || (!g_wake_pending && !g_fl_cp_installed) || g_fl_bridge.queue.closed ||
       __atomic_exchange_n(&routing,1u,__ATOMIC_ACQUIRE))return 0;
    if(fn_page(fn_scene())){
        if(uid==5)++resume_log.ordinary;
        if(uid==17 || uid==18){
            if(by_id)++resume_log.by_key;else ++resume_log.by_value;
        }
        resume_log.last_key=key;g_fl_diag_dirty=1;
    }
    if(g_wake_pending){
        u32 queued=wake_queue(uid);
        __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
        return queued;
    }
    u32 result=0;
    clear_choice(1);
    retry.uid=0;
    if(uid!=17 && uid!=18){
        result=by_id?fl_select(key):fl_set(uid);
        goto done;
    }
    u32 mode=fl_cur_movie(),flags=fl_compute_flags(),raw=fl_cb_get_stock();
    u32 locks=menu_locks();
    ++action.calls;action.uid=uid;action.ticket=0;action.reason=0;
    action.scene=__atomic_load_n((const volatile u32 *)(g_appfw_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE);
    action.flags=flags|a->flags;action.locks=locks;g_fl_diag_dirty=1;
    if(raw>=16 || a->flags || (flags&~FL_BURST) || a->opened==FL_RESTORE)goto done;
    u32 wait=locks || flags;
    if(wait){
        /* No physical change, UIPC or card operation while locked. fl_input
         * can still cancel this ticket on back, half, mode or abort. */
        if(!a->opened && !fl_begin(a,FL_FN))goto done;
        if(!fl_pick(a,a->ticket,uid))goto done;
        g_fl_native.picked=a->ticket;
        fl_icon_state(&g_fl_view,uid);
    }else if(!(by_id?fl_select(key):fl_set(uid)))goto done;
    if(!a->opened || a->draft.selected!=uid)goto done;
    choice.uid=uid;choice.mode=mode;choice.epoch=a->epoch;choice.raw=wait?raw:5;
    choice.waiting=choice.at_idle=0;choice.unbound=wait;
    action.ticket=a->ticket;
    if(wait)note_wait(locks,flags);
    __atomic_store_n(&choice.ticket,a->ticket,__ATOMIC_RELEASE);
    result=1;
done:
    if(result){restore_draft_levels();look_sync();}
    if(!result && (uid==17 || uid==18)){
        ++action.dropped;action.reason=2;
        if(a->opened && !a->flags)fl_discard_preview();
    }
    __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
    return result;
}
static u32 fl_menu_select(u32 key){return menu_route(fl_uid(key),key,1);}
static u32 fl_menu_set(u32 uid){return menu_route(uid,uid,0);}
/* Only the hidden owner (1481) reduces both film rows to 5. A scalar echo
 * here cannot override an explicit logical pick on this same Fn ticket.
 * Real FL (451/1930) and a new ticket always keep their normal semantics. */
static u32 fl_anchor_set(u32 uid){
    FlUi *a=&g_fl_ui;
    if(uid==5 && g_fl_ui_published && !g_fl_suspended && !g_fl_failed_closed &&
       a->ready && a->opened && fn_page(fn_scene()) &&
       (a->draft.selected==17 || a->draft.selected==18)){
        u32 t=__atomic_load_n(&choice.ticket,__ATOMIC_ACQUIRE);
        if(g_wake_pending?wake_matches():
           (t && t==a->ticket && choice.uid==a->draft.selected && fn_page(action.scene) &&
            !choice.at_idle && a->epoch==choice.epoch && fl_cur_movie()==choice.mode &&
            fl_cb_get_stock()==choice.raw)){
            ++resume_log.alias_echo;g_fl_diag_dirty=1;return 1;
        }
    }
    return fl_menu_set(uid);
}

/* Called on the normal owner, before fl_status can discard a valid draft.
 * An explicit cancellation clears opened. Never recreate a cancelled ticket.
 * A transient capture flag may suspend confirmation but cannot enable it. */
static int prepare_choice(u32 scene,u32 flags,u32 mode){
    FlUi *a=&g_fl_ui;
    u32 token=__atomic_load_n(&choice.ticket,__ATOMIC_ACQUIRE);
    if(!token)return 0;
    if(!a->opened || a->ticket!=token || a->draft.selected!=choice.uid ||
       a->epoch!=choice.epoch || !a->ready){clear_choice(3);return 0;}
    u32 raw=fl_cb_get_stock(),standby=fl_is_standby_scene(scene);
    if(raw!=choice.raw){
        clear_choice(4);
        /* The existing cancellation path also handles leaving the family. */
        if(raw!=5 && standby && !flags){deferred_ticket=token;return 0;}
        fl_forget_preview();g_dial.valid=0;return 0;
    }
    if(mode!=choice.mode || flags&~FL_BURST ||
       (!standby && (choice.at_idle || (choice.waiting && action.scene!=scene &&
                         !(fn_page(action.scene) && fn_page(scene))))) ||
       (choice.waiting && (u32)(elapsed_ms-choice.since)>=500u)){
        clear_choice(mode!=choice.mode?5:flags&~FL_BURST?6:!standby?7:8);
        fl_discard_preview();g_dial.valid=0;
        return 0;
    }
    if(standby)choice.at_idle=1;
    /* Preserve only this draft across the rising AND falling edge. Other
       status changes still go through the original cancellation logic. */
    if(!(a->flags&~FL_BURST))a->flags=flags;
    u32 locks=menu_locks();
    if(flags || locks || (standby && !idle_boundary())){
        note_wait(locks,flags);
        g_dial.valid=0;
        return 1;
    }
    if(!standby)return 0;
    if(choice.unbound){
        if(!fl_select(choice.uid==17?FL_X2:FL_X3) || fl_cb_get_stock()!=5){
            clear_choice(9);fl_discard_preview();return 1;
        }
        choice.unbound=0;choice.raw=5;
    }
    if(choice.waiting){++action.resumed;choice.waiting=0;}
    deferred_ticket=token;
    return 0;
}

#include "fn_save.inc"
#include "persist.h"
/* Fold one new family selection into the wake transaction, without first
 * staging the old bank. The UI callback itself never restores CP. */
static int resume_choice(u32 flags){
    if(flags || uprecap_is_busy())return FL_BUSY;
    if(!wake_registry())return FL_UNKNOWN;
    u32 uid=~0u;
    if(early.ticket){
        if(!wake_matches())wake_clear(3);
        else if(menu_locks() || fl_rd_prop_u32(FL_RVA_PROP_WAIT_FIRST) ||
                fl_rd_prop_u32(FL_RVA_PROP_WAIT_MODE_TR) || fl_rd_prop_u32(FL_RVA_PROP_MODE_TR_STAT)){
            if(!early.idle){early.since=elapsed_ms;early.idle=1;}
            if((u32)(elapsed_ms-early.since)<500)return FL_BUSY;
            wake_clear(4);
        }else uid=early.uid;
    }
    int rc=fl_rejoin(flags,uid);
    if(uid!=~0u){
        if(rc==FL_BUSY && !g_fl_suspended && g_fl_ui.ready && g_fl_ui.flags==FL_SLEEP &&
           g_fl_ui.epoch==early.epoch && early.mode==fl_cur_movie() && fl_cb_get_stock()==early.raw){
            /* A temporarily busy drain did not publish a CP state. Re-arm
               only the still-current request, bounded from first idle. */
            if(!early.idle){early.idle=1;early.since=elapsed_ms;}
            if((u32)(elapsed_ms-early.since)<500){
                ++resume_log.wake_busy;
                g_fl_ui.opened=FL_FN;g_fl_ui.draft=g_fl_ui.current;g_fl_ui.draft.selected=uid;
                g_fl_native.picked=g_fl_ui.ticket;
                __atomic_store_n(&early.ticket,g_fl_ui.ticket,__ATOMIC_RELEASE);
                return FL_BUSY;
            }
        }
        if(rc!=FL_OK){wake_clear(5);return rc;}
        if(fl_index(uid)>=0){
            ++g_fl_commits_ok;
            __atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
        }else{
            /* Absolute IN, VV2 etc., never interpreted as a dial delta. */
            g_fl_last_scene=~0u;
            if(!fl_set(uid)){wake_clear(6);return FL_OK;}
            fl_dial_sync(&g_dial,fl_cb_get_stock());
        }
        ++resume_log.adopted;g_last_pick=fl_get();g_last_raw=fl_cb_get_stock();
        wake_clear(0);
    }
    return rc;
}
static void fl_tick_choice(u32 scene,u32 flags,u64 now) {
    FlUi *ui=&g_fl_ui;
    if(!fl_is_standby_scene(scene) || flags || !ui->ready){
        g_dial.valid=0;
        return;
    }
    if(!ui->opened)deferred_ticket=0;
    if(!ui->opened && g_dial.valid && g_fl_last_scene==scene &&
       __atomic_load_n((const volatile u32 *)(g_appfw_base+FL_RVA_CL_RAW_VAL),__ATOMIC_ACQUIRE)==g_dial.last)return;
    u32 raw=fl_cb_get_stock();
    int rc=FL_NO_EDGE;
    u32 target=ui->opened?ui->draft.selected:fl_predict(raw);
    if(target==~0u)target=raw;
    u32 src=ui->opened?2:4;
    FlState attempted=ui->opened?ui->draft:ui->current;
    attempted.selected=target;
    /* Registered menu callbacks may arrive even without a screen change.
       Always resolve a real draft first, before observing raw Sony changes. */
    if(ui->opened && ui->ticket){
        if(g_fl_last_scene!=scene || ui->opened==FL_DIAL || ui->opened==FL_RESTORE ||
           deferred_ticket==ui->ticket){
            if(raw!=5){
                /* A later physical choice already superseded this draft. Do
                   not restore its stale previous selection over the new one. */
                fl_forget_preview();
                fl_fault(3,FL_REJECT,raw,target);
                g_dial.valid=0;
                if(ui->active&8u){
                    int leave=fl_bypass(ui,0,&g_fl_ops);
                    if(leave!=FL_OK){
                        fl_fault(4,leave,raw,raw);
                        if(leave==FL_UNKNOWN || !ui->ready)fl_quarantine();
                        return;
                    }
                }
                fl_dial_sync(&g_dial,raw);
                return;
            }
            rc=fl_input(ui->ticket,FL_ACCEPT,fl_cur_movie(),1);
            if(rc==FL_OK && edit_ticket==ui->ticket)changed|=edits;
            if(choice.ticket && choice.ticket==ui->ticket && rc!=FL_BUSY){
                if(rc==FL_OK)++action.accepted;
                clear_choice(rc==FL_OK?0:11);
            }
            if(rc==FL_BUSY){
                if(deferred_ticket!=ui->ticket)fl_fault(src,rc,raw,target);
                deferred_ticket=ui->ticket;
                return;
            }
            deferred_ticket=0;
            fl_dial_sync(&g_dial,fl_cb_get_stock());
        }
    }else if(fl_is_standby_scene(g_fl_last_scene) && g_fl_last_scene!=699u && scene!=699u){
        rc=fl_poll_edge(raw);
        if(rc==FL_OK)++g_dial_count;
    }else{
        fl_dial_sync(&g_dial,raw);
    }
    if(rc==FL_NO_EDGE)return;
    g_last_raw=raw;g_last_pick=fl_get();g_fl_diag_dirty=1;
    if(rc==FL_OK){
        __atomic_fetch_add(&g_fl_commits_ok,1u,__ATOMIC_RELAXED);
        if(fl_cb_get_stock()==5u)__atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
    }else{
        fl_fault(src,rc,raw,target);
        if(rc==FL_UNKNOWN || !ui->ready)fl_quarantine();
        else if(rc==FL_REJECT && (target==17 || target==18) && raw==5)
            queue_edge(scene,fl_cb_get_stock(),&attempted,now);
    }
}

static void fl_idle_save(u64 now,u32 flags,u32 scene){
    if(!__atomic_load_n(&g_fl_save_dirty,__ATOMIC_ACQUIRE))return;
    u32 generation=g_fl_ui.generation;
    if(!armed || evt.pending_gen!=generation){
        armed=1;evt.pending_gen=generation;evt.tries=0;
        save_due=now+400000000ull;
    }
    if(evt.tries>=3 || now<save_due || now<save_floor || flags || !fl_is_standby_scene(scene) ||
       g_fl_ui.opened || !g_fl_ui.ready || uprecap_is_busy() || g_fl_suspended || g_wake_pending)return;
    if(g_fl_ui.generation!=generation || !idle_boundary() || menu_locks() ||
       __atomic_load_n(&routing,__ATOMIC_ACQUIRE))return;
    evt.stage=9;evt.io_rc=0;++evt.writes;++evt.tries;
    readable_slots=0;save_drive=0;during_save=1;
    int ok=import_base(generation);
    FlUi committed=g_fl_ui;
    generation=evt.pending_gen=committed.generation;
    int saved=ok && !committed.opened && !committed.flags && committed.ready &&
        idle_boundary() && fl_is_standby_scene(fn_scene()) &&
        fl_save(&committed,&g_fl_storage);
    during_save=0;
    if(saved){
        resume_log.write_gen=committed.first+generation;
        evt.stage=0;armed=0;save_floor=0;
        __atomic_fetch_add(&g_fl_sd_saves,1u,__ATOMIC_RELAXED);
        __atomic_store_n(&g_fl_save_dirty,0u,__ATOMIC_RELEASE);
        if(g_fl_ui.generation!=generation)__atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
    }else{
        ++evt.failures;
        save_floor=now+(evt.tries==1?1000000000ull:4000000000ull);
    }
    g_fl_diag_dirty=1;
}
void ufl23_owner_tick(u64 now_ns, int nr_installed, int test_mode) {
    if (test_mode) return;
    if(!first_ns)first_ns=now_ns;
    elapsed_ms=(u32)((now_ns-first_ns)/1000000ull);
    if(nr_installed==1 && !evt.boot_menu_ms)evt.boot_menu_ms=elapsed_ms+1;
    if(g_fl_ui_published && !evt.boot_ui_ms){evt.boot_ui_ms=elapsed_ms+1;g_fl_diag_dirty=1;}
    if (__atomic_load_n(&g_fl_suspended, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&g_fl_failed_closed, __ATOMIC_ACQUIRE)) return;

    u32 scene = g_appfw_base ? __atomic_load_n((const volatile u32 *)(g_appfw_base + FL_RVA_SCENE_ID), __ATOMIC_ACQUIRE) : 0xFFFFFFFFu;
    if (nr_installed != 1) {
        if (g_fl_ui_step == 0u) {
            g_fl_ui_step = 90u;
            fl_flush_diag_snap(scene);
        }
        return;
    }

    if(g_wake_pending && early.ticket && !__atomic_load_n(&routing,__ATOMIC_ACQUIRE) &&
       (!wake_matches() || fl_compute_flags() || uprecap_is_busy() ||
        (!fl_is_standby_scene(scene) && (!fn_page(scene) || early.idle)))){
        wake_clear(3);fl_forget_preview();
    }
    if(g_wake_pending && (!fl_is_standby_scene(scene) || uprecap_is_busy() ||
         (fl_compute_flags()&(FL_SLEEP|FL_RECORDING|FL_BURST|FL_PRECAP))))return;
    /* Bounded, idle-only CP Page 3 install retry (max 3 tries, >=2 s backoff, then fail-closed).
     * NEVER scans CP DMA during S1/pre-capture/shooting or on every 10 ms owner poll! */
    if (!__atomic_load_n(&g_fl_cp_installed, __ATOMIC_ACQUIRE)) {
        if (fl_is_standby_scene(scene) && !uprecap_is_busy() &&
            fl_rd_prop_u32(FL_RVA_PROP_STILL_SHOOT) == 0u &&
            g_fl_cp_retry_cnt < 3u && (g_fl_cp_next_ns == 0ull || now_ns >= g_fl_cp_next_ns)) {
            int opened_tmp = 0;
            if (!ubus_dma_is_ready()) {
                if (ubus_dma_setup()) opened_tmp = 1;
            }
            int ok = ubus_dma_is_ready() ? ufl23_cp_ensure_installed() : 0;
            if (opened_tmp && !uai_needs_dma_bus()) {
                ubus_dma_teardown();
            }
            if (!ok) {
                ++g_fl_cp_retry_cnt;
                g_fl_cp_next_ns = now_ns + 2000000000ull; /* 2 s backoff */
                if (g_fl_cp_retry_cnt >= 3u)fl_quarantine();
            }
            fl_flush_diag_snap(scene);
        }
        if (!__atomic_load_n(&g_fl_cp_installed, __ATOMIC_ACQUIRE)) {
            g_fl_last_scene = scene;
            return;
        }
    }

    if(g_wake_pending){
        if(now_ns<g_restore_after)return;
        u32 wakeflags=fl_compute_flags();
        if(__atomic_exchange_n(&routing,1u,__ATOMIC_ACQUIRE))return;
        int rc=resume_choice(wakeflags);
        __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
        g_restore_rc=(u32)rc;
        if(rc!=FL_OK){
            if(rc!=FL_BUSY && (++g_restore_attempts>=3u || rc==FL_UNKNOWN))
                fl_quarantine();
            g_restore_after=now_ns+(rc==FL_BUSY?100000000ull:2000000000ull);
            fl_flush_diag_snap(scene);
            return;
        }
        g_fl_last_scene=scene;
    }
    /* Publish UI only at a quiescent live-view standby boundary (real camera: 0/1/2/8/9/0xA; QEMU: 699).
     * Bounded retry (max 5 tries, >=2 s backoff) so failure never stalls the 10 ms owner loop. */
    if (!__atomic_load_n(&g_fl_ui_published, __ATOMIC_ACQUIRE)) {
        if (fl_is_standby_scene(scene)) {
            if (g_fl_ui_retry_cnt < 5u && (g_fl_ui_next_ns == 0ull || now_ns >= g_fl_ui_next_ns)) {
                int ok = fl_try_publish_ui();
                if (!ok) {
                    ++g_fl_ui_retry_cnt;
                    g_fl_ui_next_ns = now_ns+(g_fl_ui_step>=40 && g_fl_ui_step<=46?
                        (100000000ull<<(g_fl_ui_retry_cnt-1)):2000000000ull);
                    if (g_fl_ui_retry_cnt >= 5u) {
                        __atomic_store_n(&g_fl_failed_closed, 1u, __ATOMIC_RELEASE);
                    }
                }
                fl_flush_diag_snap(scene);
            }
        } else if (g_fl_ui_step == 0u || g_fl_ui_step == 90u) {
            g_fl_ui_step = 91u;
            fl_flush_diag_snap(scene);
        }
        g_fl_last_scene = scene;
        return;
    }

    image_watch(now_ns);
    if(__atomic_load_n(&routing,__ATOMIC_ACQUIRE))return;
    /* Update status gate (AUTO / PP / BURST / PRECAP / RECORDING / SLEEP) */
    u32 flags = fl_compute_flags();
    u32 current_mode=fl_cur_movie();
    if(health.mode!=current_mode){health.mode=current_mode;g_fl_diag_dirty=1;}
    int held=prepare_choice(scene,flags,current_mode);
    if (flags != g_fl_ui.flags) {
        if(g_fl_ui.opened)fl_discard_preview();
        if ((flags & (FL_AUTO | FL_PP)) && (g_fl_ui.active & 8u)) {
            if(fl_bypass(&g_fl_ui,flags,&g_fl_ops)==FL_OK)shelved=1;
        } else {
            fl_status(&g_fl_ui, flags);
        }
        g_fl_diag_dirty = 1u;
    }

    /* Never decide that a temporarily busy or unmounted card has been loaded. */
    int consumed=held || replay_edge(scene,flags,now_ns);
    if(!consumed && !flags && fl_is_standby_scene(scene) && !g_fl_ui.opened)
        consumed=card_restore(now_ns) || sync_mode(now_ns);
    if(!flags && !g_fl_ui.ready && fl_is_standby_scene(scene) && !uprecap_is_busy()){
        fl_quarantine();fl_flush_diag_snap(scene);return;
    }
    if(!consumed){restore_draft_levels();fl_tick_choice(scene,flags,now_ns);}
    if(!flags && !consumed && !retry.uid && !g_fl_failed_closed && fl_is_standby_scene(scene) &&
       !g_fl_ui.opened && !shelved && g_fl_ui.current.selected!=5 && !(g_fl_ui.active&8u) &&
       fl_cb_get_stock()!=5)remember_exit();
    if(g_fl_failed_closed){fl_flush_diag_snap(scene);return;}

    if(!consumed){preview_levels(scene,flags,now_ns);finish_levels(scene,flags,now_ns);}
    look_sync();
    fl_idle_save(now_ns,flags,scene);

    /* Zero steady-state filesystem/DMA overhead: flush diag snap ONLY on state transitions */
    if (__atomic_exchange_n(&g_fl_diag_dirty, 0u, __ATOMIC_ACQ_REL)) {
        fl_flush_diag_snap(scene);
    }
    g_fl_last_scene = scene;
}

const char *ufl23_short_fallback(u32 rid) {
    if (rid != 0x0200A754u && rid != 0x0200A7B9u) return 0;
    if (!__atomic_load_n(&g_fl_ui_published, __ATOMIC_ACQUIRE)) return 0;
    /* Only Japanese has nonempty native portrait labels */
    u32 lang = fl_cur_lang();
    if (!fl_cur_portrait() || lang >= 34u || lang == 1u) return 0;
    if (lang == 22u || lang == 23u)
        return rid == 0x0200A754u ? "\xe2\x80\xaa" "FL2" "\xe2\x80\xac" : "\xe2\x80\xaa" "FL3" "\xe2\x80\xac";
    return fl_short(rid, "");
}

u32 ufl23_get_status_word(void) {
    return ((__atomic_load_n(&g_fl_cp_installed,  __ATOMIC_ACQUIRE) ? 1u : 0u) << 31) |
           ((__atomic_load_n(&g_fl_ui_published,  __ATOMIC_ACQUIRE) ? 1u : 0u) << 30) |
           ((__atomic_load_n(&g_fl_vtab_hooked,   __ATOMIC_ACQUIRE) ? 1u : 0u) << 29) |
           ((__atomic_load_n(&g_fl_failed_closed, __ATOMIC_ACQUIRE) ? 1u : 0u) << 28) |
           ((g_fl_ui.current.selected & 0x1Fu) << 20) |
           ((__atomic_load_n(&g_fl_commits_ok,    __ATOMIC_ACQUIRE) & 0x3FFu) << 10) |
           (__atomic_load_n(&g_fl_detail_hits,    __ATOMIC_ACQUIRE) & 0x3FFu);
}

/* ==================== Exported Offline Verification Hooks (Suite 5) ==================== */

__attribute__((visibility("default")))
void unified_test_fl23_configure(u64 appfw_base, u64 libobj_base,
                                 void *uxc_ram_buf, size_t uxc_ram_cap,
                                 void *rb_ins_fn, void *rb_erase_fn,
                                 void *send9_cb, void *st_rd_cb, void *st_wr_cb) {
    memset(&g_fl_ui, 0, sizeof(g_fl_ui));
    memset(&action,0,sizeof(action));
    memset(&choice,0,sizeof(choice));
    routing=0;
    memset(&g_fl_bindings, 0, sizeof(g_fl_bindings));
    memset(g_fl_rb_used, 0, sizeof(g_fl_rb_used));
    g_appfw_base   = (uintptr_t)appfw_base;
    g_libobj_base  = (uintptr_t)libobj_base;
    g_uxc_ram      = (u8 *)uxc_ram_buf;
    g_uxc_ram_cap  = uxc_ram_cap;
    g_rb_ins_fn    = (rb_ins_rebal_fn)rb_ins_fn;
    g_rb_erase_fn  = (rb_erase_rebal_fn)rb_erase_fn;
    g_test_send9_cb = (fl_test_send9_fn)send9_cb;
    g_test_st_rd_cb = (fl_test_storage_rd_fn)st_rd_cb;
    g_test_st_wr_cb = (fl_test_storage_wr_fn)st_wr_cb;
    g_test_mode    = 1;
    g_no_mprotect  = 1;
    g_test_busy_mask = 0u;
    g_test_movie     = 0u;
    g_test_lang      = 25u;
    g_test_portrait  = 0u;
    g_test_detail_field = 1u;
    g_fl_cp_installed  = 0u;
    g_fl_ui_published  = 0u;
    g_fl_vtab_hooked   = 0u;
    g_fl_suspended     = 0u;
    g_fl_failed_closed = 0u;
    g_borrowed=g_attempt_count=g_first_failure=g_first_bank=g_first_reason=g_first_nz=0;
    g_first_mask=g_cleanup_failed=g_seen_exact=g_seen_zero=g_seen_other=g_seen_io=0;
    retry.uid=0;deferred_ticket=0;mode_tries=0;mode_due=0;card_tries=0;card_due=0;shelved=0;
    memset(&resume_log,0,sizeof(resume_log));memset(&early,0,sizeof(early));
    g_dial=(FlDial){0};g_wake_pending=0;g_fresh=0;g_fl_owned=0;g_reuse=0;
    g_fl_last_scene=~0u;g_fl_loaded_sd=0;g_fl_save_dirty=0;g_fl_sd_saves=0;
    g_fl_commits_ok    = 0u;
    g_fl_commits_err   = 0u;
    g_fl_detail_hits   = 0u;
}

__attribute__((visibility("default")))
int unified_test_fl23_cp_install(void) {
    return ufl23_cp_ensure_installed();
}

__attribute__((visibility("default")))
void unified_test_fl23_cp_uninstall(void) {
    ufl23_cp_uninstall_clean();
}

__attribute__((visibility("default")))
int unified_test_fl23_publish(void) {
    return fl_try_publish_ui();
}

__attribute__((visibility("default")))
void unified_test_fl23_unpublish(void) {
    fl_try_unpublish_ui();
}

__attribute__((visibility("default")))
void unified_test_fl23_set_env(u32 busy_mask, u32 movie, u32 lang, u32 portrait, u32 detail_field) {
    g_test_busy_mask    = busy_mask;
    g_test_movie        = movie;
    g_test_lang         = lang;
    g_test_portrait     = portrait;
    g_test_detail_field = detail_field;
}

__attribute__((visibility("default")))
u32 unified_test_fl23_pick_and_commit(u32 uid, u32 movie, u32 do_save) {
    u32 t = fl_show(FL_MENU);
    if (!t) return 0u;
    if (!fl_set(uid)) return 10u;
    int rc = fl_input(t, FL_ACCEPT, movie, 1);
    if (rc != FL_OK) return (u32)(100 + rc);
    if (do_save && !fl_save(&g_fl_ui, &g_fl_storage)) return 200u;
    return 1u;
}

__attribute__((visibility("default")))
int unified_test_fl23_detail_read_cur(u32 uid, int32_t out_vals[8], u32 *out_star) {
    return fl_detail_read(&g_fl_ui, uid, out_vals, out_star);
}

__attribute__((visibility("default")))
int unified_test_fl23_restore_from_storage(void) {
    g_fl_ui.opened = 0u;
    g_fl_ui.epoch = 0u;
    g_fl_ui.generation = 0u;
    g_fl_ui.first = 0u;
    if (!fl_load(&g_fl_ui, &g_fl_storage)) return 0;
    return (int)g_fl_ui.draft.selected;
}

__attribute__((visibility("default")))
u32 unified_test_fl23_status(void) {
    return ufl23_get_status_word();
}

#include "card.inc"
