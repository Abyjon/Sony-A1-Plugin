/*
 * ILCE-1 (gen-1) Official 4.00 — Track A + Track B Full Integration:
 *   Step 3 Active AF + 7-Class A1MOD2 + Stage-2 L0 96x96 Eye Refiner + Conflict-Free C3 Menu
 * AP Single Resident Module (a1-p1-step3-resident.so).
 *
 * Linked with -Wl,-z,now -Wl,-z,nodelete -Wl,-Bsymbolic (NO DT_SONAME, 0 RWX,
 * DT_NEEDED=["libdl.so.2"], imports <= {"dlsym", "dladdr"}, 0 sdot/udot).
 * ZERO OSPI NOR writes; ZERO /dev/nflasha5 writes; ZERO NVRAM/menu writes.
 *
 * Architecture:
 *   1. CP 6-hook Active AF engine (H1 H_MONI, H2 0x0074AAC4 widened 32-frame guidance,
 *      H3/H4 Virtual Ring2 Bird/Animal/Custom Active AF, H5/H6 Virtual HumanRing Active AF).
 *      Zero mutation of real KeypointRing2 / HumanRing; instant 0-tick yield on stock eye lock.
 *   2. Track B A1MOD2 7-class Stage-1 (41.79M MACs, real boxes) + 3-class Stage-2 L0 96x96
 *      local high-res eye refiner (7.49M MACs, ~0.6 ms PCIe strip DMA), with A1MOD1 fallback.
 *      Zero-handle-leak CFA card hot-swap via libfsys.so (B:/A1MODELS/ -> A:/A1MODELS/ -> /tmp_wbshd/).
 *   3. Conflict-free C3 Visual Overlay Selector Menu (libObj.so AAA_LAYER Sprite, <= 96 rects):
 *      - Uses unassigned C-key (C3 -> C1 -> C2 -> C4 == 0x506 Not Set), ZERO D-pad/dial collision.
 *      - Short release toggles pre-capture. A long hold toggles once at 700 ms.
 *      - Settings are only in Sony's native menu. C never opens an overlay.
 *      - The C key has no AI switching or target reset action.
 *      - Smart Sony menu conflict resolution: AUTO mirrors Sony Subject Detection (Human/Animal/Bird);
 *        when in a manual subject override (e.g. INSC), changing Sony's native Subject Detection
 *        automatically yields back to AUTO so Sony's native switch never fights the plugin!
 */

#include <stdint.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif
#include "p1_step3_abi.h"
#include "h10_proto.h"
#include "build/unified_blobs.h"
#include "detector_adapter.h"
extern void p1_det_set_area_roi(int active, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t cx, uint16_t cy);
#include "unified_shared.h"
#include "unified_ptp_turbo.h"
#include "orient_rot.h"

_Static_assert(P1S3_CODE_VA == 0x0010B000u, "Unified AI CP code MUST live on Page 1 (0x0010B000)");
_Static_assert(P1S3_HDR_VA == 0x00112000u, "Unified AI CP data MUST live at 0x00112000 (after Pre-Capture)");
_Static_assert(P1S3_L2_PTE_VA == 0x015E002Cu, "Unified AI L2 PTE MUST be PTE1 (0x015E002C)");
_Static_assert(H10_CODE_VA == 0x00113000u, "H10 CP code MUST live on Page 2 (0x00113000)");
_Static_assert(H10_L2_PTE_VA == 0x015E004Cu, "H10 L2 PTE MUST be PTE2 (0x015E004C)");
_Static_assert(H10_CTRL_VA == 0x00112C40u, "H10Ctrl MUST live at 0x00112C40 inside AI RW data page");
_Static_assert(FTDMF_CTRL_VA == 0x00112CC0u, "FtdmfCtrl MUST live at 0x00112CC0 inside AI RW data page");

#define RTLD_DEFAULT ((void *)0)
extern void *dlsym(void *handle, const char *symbol);
extern void *memset(void *dst, int c, unsigned long n);
extern void *memcpy(void *dst, const void *src, unsigned long n);

enum {
    SYS_unlinkat    = 35,
    SYS_renameat    = 38,
    SYS_fstatfs     = 44,
    SYS_openat      = 56,
    SYS_close       = 57,
    SYS_read        = 63,
    SYS_write       = 64,
    SYS_futex       = 98,
    SYS_nanosleep   = 101,
    SYS_clock_get   = 113,
    SYS_setpriority = 140,
    SYS_munmap      = 215,
    SYS_mmap        = 222,
    AT_FDCWD        = -100,
    O_RDONLY        = 0,
    O_WRONLY        = 1,
    O_CREAT         = 0100,
    O_TRUNC         = 01000,
    A64_O_DIR       = 0x4000,
    A64_O_RDWR_SYNC = 0x101002,
    CLOCK_MONOTONIC = 1,
    FUTEX_WAIT_PRIV = 128,
    FUTEX_WAKE_PRIV = 129,
    FSYS_READ_FLAG  = 1u,
};

/* Verified ILCE-1 4.00 CP identity page FNV-1a-64 digests */
#define P1S3_ID_FNV0 0xA68749C8F596278Full
#define P1S3_ID_FNV1 0x4CC378400B453B96ull
#define P1S3_ID_FNV2 0xA37A80FE8195951Bull
#define P1S3_ID_FNV3 0x8D948E293C21ECE9ull

/* Verified ILCE-1 4.00 appFw.so & libObj.so RVAs (live-proven V1.63, 7.519, 7.527) */
enum {
    APPFW_ANCHOR_RVA           = 0x014FDBE4u, /* Application_System_Init */
    APPFW_GOT_DRAW_FB_RVA      = 0x050A02D0u, /* .got.plt GraphicsEngine::drawFramebuffer */

    PROP_STILL_SHOOT_STAT_RVA  = 0x02437C48u,
    PROP_PLAYBACK_STAT_RVA     = 0x02438874u,
    PROP_SYSTEM_MODE_RVA       = 0x02438C0Cu,
    PROP_SUSPENDING_RVA        = 0x02439B30u,
    PROP_EE_STATUS_RVA         = 0x0243BF48u,
    PROP_DISP_ORIENT_RVA       = 0x0243C150u, /* 0x030D display_orientation_information (0=0, 1=90CW, 2=180, 3=270CW) */
    PROP_USB_JACK_RVA          = 0x0243C560u, /* 0=cable plugged in, !=0=physically unplugged */
    PROP_POWER_OFF_RVA         = 0x0243E4F0u,
    PROP_FACE_PRIO_RVA         = 0x02443270u, /* 0=ON, 1=OFF, 2=INVALID */
    PROP_SUBJ_DET_RVA          = 0x02443298u, /* 0=HUMAN, 2=ANIMAL, 3=BIRD */
    PROP_C1_ASSIGN_RVA         = 0x02444F58u,
    PROP_C2_ASSIGN_RVA         = 0x02444F80u,
    PROP_C3_ASSIGN_RVA         = 0x02444FA8u,
    PROP_C4_ASSIGN_RVA         = 0x02444FD0u,
    PROP_USB_ACTIVE_FN_RVA     = 0x0246D270u,
    /* Verified ILCE-1 4.00 appFw.so AF-lock & Native Real-Time Tracking getters (Codex 7.552/7.555) */
    PROP_AF_LOCK_STATUS_RVA    = 0x0243A3A0u, /* 0=CLEAR, 1=CMP, 2=ALERT, 3=UNFOCUSING, 4=FOCUSING */
    PROP_AF_WINDOW_TYPE_RVA    = 0x0243A3C8u, /* 2=DISABLE */
    PROP_AF_FOCUSING_STAT_RVA  = 0x0243A3F0u, /* 0=NONE, 1=ONESHOT, 2=CONTINUOUS */
    PROP_TRACK_EXEC_STAT_RVA   = 0x0243B610u, /* 0=NOT_TRACKING, 1/3=NATIVE_TRACKING_ACTIVE */
    PROP_FOCUS_MODE_DIAL_RVA   = 0x02442E88u, /* 0=AF_S, 1=AF_A, 2=AF_C, 3=PF, 4=DMF, 6=MF */
    /* Verified ILCE-1 4.00 appFw.so logical AF-ON getters (1=ON, 0=OFF; custom-key / grip / Tracking+AF-ON / Eye AF aware) */
    PROP_TRACK_PLUS_AF_ON_RVA     = 0x02437748u, /* 0x00ED PRM_tracking_on_plus_af_on_state */
    PROP_TRACK_PLUS_AF_ON_CTR_RVA = 0x02437770u, /* 0x00EE PRM_tracking_on_plus_af_on_center_state */
    PROP_AF_TRIG_AF_ON_RVA        = 0x02450844u, /* 0x0D9E PRM_af_trigger_af_on_state */
    PROP_AF_TRIG_EYE_PRIO_RVA     = 0x024508E4u, /* 0x0DA2 PRM_af_trigger_eye_priority_state */
    PROP_AF_TRIG_PARENT_AF_ON_RVA = 0x0245095Cu, /* 0x0DA5 PRM_af_trigger_parent_af_on_state */
    PROP_AF_TRIG_USER_AF_RVA      = 0x02450984u, /* 0x0DA6 PRM_af_trigger_user_af_state */

    AP_C3_NOT_SET_VAL          = 0x0506u,
    AP_C3_LONG_MS              = 700u,
    MENU_COMMIT_MS             = 1500u,
    TOAST_SHOW_MS              = 1400u,

    KEY_CODE_S1                = 0x01F1u,
    KEY_CODE_S2                = 0x00A7u,
    KEY_CODE_C1                = 0x0066u,
    KEY_CODE_C2                = 0x70E7u,
    KEY_CODE_C3                = 0x70ECu,
    KEY_CODE_C4                = 0x01F8u,

    LIBOBJ_INFRA_SINGLETON_RVA = 0x002D0EB0u, /* InfraInput::s_instance ptr in libObj.so */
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

    HUD_SPRITE_CAP             = 96u,
    HUD_MODE_HIDDEN            = 0u,
    HUD_MODE_ARMED             = 1u,
    HUD_MODE_AF_HEAD           = 2u,
    HUD_MODE_AF_BODY           = 3u,
    HUD_MODE_AF_L0_EYE         = 4u,
    HUD_MODE_EYE_LOCKED        = 5u,
    HUD_MODE_MENU              = 6u,
    HUD_MODE_TOAST             = 7u,

    /* 11 legacy selector IDs (0..8 subjects + 9 FAST/NORM 12Hz toggle + 10 RT tracking toggle!) */
    MENU_ALL                   = 0u,
    MENU_AUTO                  = 1u,
    MENU_BIRD                  = 2u,
    MENU_HUMAN                 = 3u,
    MENU_ANIMAL                = 4u,
    MENU_INSECT                = 5u,
    MENU_PLANE                 = 6u,
    MENU_CAR                   = 7u,
    MENU_TRAIN                 = 8u,
    MENU_TOGGLE_FAST           = 9u,
    MENU_TOGGLE_RT             = 10u,
    MENU_ITEM_COUNT            = 11u,
};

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

static inline void sys_sleep_ms(u32 ms) {
    struct { i64 sec; i64 nsec; } ts;
    ts.sec = (i64)(ms / 1000u);
    ts.nsec = (i64)((ms % 1000u) * 1000000u);
    (void)sc6(SYS_nanosleep, (i64)&ts, 0, 0, 0, 0, 0);
}

static inline u64 clock_ns(int clk) {
    struct { i64 sec; i64 nsec; } ts = {0, 0};
    if (sc6(SYS_clock_get, clk, (i64)&ts, 0, 0, 0, 0) != 0) return 0ull;
    return (u64)ts.sec * 1000000000ull + (u64)ts.nsec;
}

static inline void futex_wait(volatile u32 *addr, u32 expected) {
    (void)sc6(SYS_futex, (i64)addr, FUTEX_WAIT_PRIV, (i64)expected, 0, 0, 0);
}

static inline void futex_wake_all(volatile u32 *addr) {
    (void)sc6(SYS_futex, (i64)addr, FUTEX_WAKE_PRIV, 0x7FFFFFFF, 0, 0, 0);
}

static inline void lower_worker_prio(int test_mode) {
    if (!test_mode) {
        /* PRIO_PROCESS=0, who=0 (calling NPTL thread), nice=+10 -> prevents 3T YOLO from starving Sony UI & 60 Hz tracker */
        (void)sc6(SYS_setpriority, 0, 0, 10, 0, 0, 0);
    }
}

/* Dynamic runtime function types (exact live-verified ILCE-1 4.00 ABIs from 7.527) */
typedef u64   (*dmm_alloc_fn)(u32, u32 *);
typedef void  (*dmm_free_fn)(u32);
typedef u32   (*sen_dma_fn)(u32, u64, u64, u32);
typedef int   (*osal_valloc_fn)(u32, void **, u32, int);
typedef void  (*osal_set_src_fn)(void *, u32);
typedef int   (*osal_snd_fn)(u32, void *);
typedef int   (*osal_free_fn)(u32, void *);
typedef u32   (*fsys_get_mount_drives_fn)(void);
typedef i32   (*fsys_open_fn)(const char *, void **, u32);
typedef i32   (*fsys_read_fn)(void *, void *, i32);
typedef i32   (*fsys_close_fn)(void *);
typedef int   (*pthread_create_fn)(u64 *, const void *, void *(*)(void *), void *);
typedef int   (*pthread_detach_fn)(u64);
typedef int   (*pthread_join_fn)(u64, void **);
typedef const void *(*prop_getter_fn)(void);

struct hud_v2     { float x; float y; };
struct hud_color4 { u8 r, g, b, a; };
typedef void  (*obj_draw_fb_fn)(void *);
typedef void *(*obj_singleton_fn)(void);
typedef void *(*obj_get_layer_fn)(void *, u32 *);
typedef void *(*obj_root_of_fn)(void *);
typedef void  (*obj_sprite_c1_fn)(void *);
typedef void  (*obj_sprite_init_par_fn)(void *, u16, void *);
typedef void  (*obj_sprite_set_cnt_fn)(void *, u16);
typedef void  (*obj_sprite_set_pos_fn)(void *, u16, const struct hud_v2 *);
typedef void  (*obj_sprite_set_size_fn)(void *, u16, float, float);
typedef void  (*obj_sprite_set_col_fn)(void *, u16, const struct hud_color4 *);
typedef void  (*obj_elem_visible_fn)(void *, u32);
typedef void  (*obj_elem_detach_fn)(void *);
typedef void  (*obj_sprite_d1_fn)(void *);
typedef void  (*obj_gfx_invalidate_fn)(void);
typedef u16   (*obj_gfx_dim_fn)(void *);

/* Unified AI Runtime State (shared bus + single HUD owned by unified_bus.c) */
static int             g_test_mode = 0;
static int             g_card_mode = 0;
static int             g_test_force_l0_crop = 0;
static u64             g_appfw_base  = 0ull;
static u64             g_libobj_base = 0ull;

/* InfraInput hardware key cache (used read-only for S1 AF-C focus diagnostics) */
static const volatile u8 *g_key_cache = 0;
static u32 g_key_count = 0u;
static i32 g_idx_s1 = -1, g_idx_s2 = -1;
static i32 g_idx_c[4] = {-1, -1, -1, -1};

/* AI Subject Mode & Track A-v9 State (controlled by unified_bus.c Single-C-Key Menu!) */
static _Atomic(u32) g_ai_enabled = 1u;
static _Atomic(u32) g_ai_models_present = 0u;
static _Atomic(u32) g_menu_mode = MENU_AUTO;
static u32 g_fast_mode;
static u32 requested_profile, requested_interp, active_interp, active_large;
u32 next_job_rt;
u32 next_job_large; /* immutable while the worker owns a dispatched job */
#include "interp_core.h"
static Track photo;
static u64 nc_origin;
static u32 nc_id,nc_epoch,nc_ok,nc_trace;
static _Atomic(u32) g_rt_enabled = 1u;
static u32 g_cur_rt_engaged    = 0u;
static u32 g_native_ui;
static u32 g_cur_af_in_focus   = 0u;
static u32 g_override_base_subj = 0xFFFFFFFFu;
static u32 g_last_auto_subj    = 0xFFFFFFFFu;
static _Atomic(u32) g_avail_class_mask = 0u;
static u32 g_ai_booted         = 0u;
static u32 g_ai_thread_running = 0u;
static u64 g_ai_coord_tid      = 0ull;
static volatile u32 g_ai_pause_req   = 0u;
static volatile u32 g_ai_paused_ack  = 0u;
static volatile u32 g_ai_stop_req    = 0u;
static volatile u32 g_ai_reprobe_req = 0u;
static u32 g_c3_press_local          = 0u;

/* Static buffers (ZERO runtime malloc!) */
__attribute__((aligned(64))) static u8 g_page[4096];
__attribute__((aligned(64))) static u8 g_zero512[512];
__attribute__((aligned(64))) static u8 g_model_buf[2800u * 1024u];       /* Resident ALL 6-class A1YOLO2 or A1MOD2 fallback */
__attribute__((aligned(64))) static u8 g_fast_all_buf[1100u * 1024u];    /* Resident Track B-v7 Fast ~12Hz ALL_160.BIN (1.06 MB) */
__attribute__((aligned(64))) static u8 g_spec_body_buf[2500u * 1024u];   /* Active A1SPEC6 Stage-1 specialist (V6 or Fast 160) */
__attribute__((aligned(64))) static u8 g_spec_local_buf[400u * 1024u];   /* Active Track B-v6 A1SPEC6 Stage-2 L0 96x96 refiner */
__attribute__((aligned(64))) static u8 g_refiner_buf[128u * 1024u];      /* Legacy A1MOD2 EYE_*_V2 refiner */
__attribute__((aligned(64))) static u8 g_yc_cur[240u * 1024u * 2u];
__attribute__((aligned(64))) static u8 g_infer_yc[240u * 1024u * 2u];
__attribute__((aligned(64))) static u8 g_infer_rot_yc[320u * 213u * 2u];  /* upright pre-rotated L1 / L0-tele scratch */
__attribute__((aligned(64))) static u8 g_infer_l1_snap[320u * 213u * 2u]; /* exact full-frame L1 UYVY at kf_seq */
__attribute__((aligned(64))) static u8 g_l0_crop_buf[P1_L0_CROP_BYTES];
__attribute__((aligned(64))) static u8 g_infer_l0_crop[P1_L0_CROP_BYTES]; /* async Stage-2 L0 96x96 local eye boost buffer */
__attribute__((aligned(64))) static u8 g_rot_l0_crop[P1_L0_CROP_BYTES];   /* upright pre-rotated 96x96 L0 scratch */
__attribute__((aligned(64))) static u8 g_best_yc[240u * 1024u * 2u];
__attribute__((aligned(64))) static u8 g_peak_yc[240u * 1024u * 2u];
/* L1 Y+U+V planes + 32x20 coarse thumbnails for <0.7 ms global pan, YUV color tracker & FB anti-drift check */
__attribute__((aligned(64))) static u8 y_bank[2][320u*213u];
static u8 *g_cur_y=y_bank[0], *g_prev_y=y_bank[1];
__attribute__((aligned(64))) static u8 g_cur_u[160u * 213u];
__attribute__((aligned(64))) static u8 g_cur_v[160u * 213u];

__attribute__((aligned(16))) static u8 g_cur_thumb[32u * 20u];
__attribute__((aligned(16))) static u8 g_prev_thumb[32u * 20u];
static u32 g_prev_y_valid = 0u, g_prev_y_w = 0u, g_prev_y_h = 0u;

static P1S3StatusHeader g_st;
static P1S3Header       g_cp_snap;
static u32              g_last_inferred_seq = 0u;
static u32 g_prop_commit, g_prop_uncertain; /* single AP publisher */
static i32              g_peak_init = 0;
static u64              g_last_detect_ns = 0ull;
static u32              g_cp_installed_mask = 0u;
static u32              g_cp_l2_flipped = 0u;
/* H10 (CP VA 0x0073F5C8) + Full-Time DMF (FD1..FD5) Page 2 (0x00113000) state */
static u32              g_cp_h10_installed = 0u;
static u32              g_cp_h10_l2_flipped = 0u;
static i32              g_cp_h10_install_rc = 0;
static u32              g_cp_h10_hook_restored = 0u;
static u32              g_cp_h10_l2_restored = 0u;
static u32              g_cp_h10_code_zero = 0u;
static u32              g_ftdmf_enabled = 1u; /* Cold-boot default: Full-Time DMF ON */
static u32              g_cp_ftdmf_hooks_mask = 0u;
static u32              g_cp_ftdmf_hooks_restored = 0u;
static u32              g_h10_req_seq = 0u;
static u32              g_h10_ap_reqs = 0u;
static u32              g_h10_ap_disarms = 0u;
static u32              g_h10_armed_on_cp = 0u;
static H10Ctrl          g_h10_telem_snap;
static u32              g_usb_seen_unplugged = 0u;
static u64              g_usb_unplug_ns = 0ull;
static u32              g_prop_active_on_cp = 0u;
static u32              g_loaded_model_class = P1S3_CLS_NONE;
static u32              g_loaded_model_len = 0u;
static u32              g_deferred_card_load = 0u;
static u8               g_card_drive_letter = 0u;
/* Track A-v8 dual-residency state (resident ALL YOLO11n + hot-swapped A1SPEC6 specialist pair!) */
static _Atomic(u32) g_all_loaded = 0u;
static u32              g_all_len = 0u;
static u32              g_all_src = 0u;
static _Atomic(u32) g_fast_all_loaded = 0u;
static u32              g_fast_all_len = 0u;
static u32              g_fast_all_src = 0u;
static _Atomic(u32) g_fast_avail_mask = 0u; /* b0=ALL_160, b1..b7=class i *_160.BIN */
static _Atomic(u32) g_spec_avail_mask = 0u;
static u32              g_spec_loaded_cls = P1S3_CLS_NONE;
static u32              g_spec_loaded_fast = 0u; /* 0=V6 HQ, 1=Fast 160 */
static u32              g_spec_body_len = 0u;
static u32              g_spec_local_len = 0u;
static u32              g_spec_local_loaded = 0u;
static u32              g_spec_src = 0u;
static const u8        *g_active_model_ptr = g_model_buf;
static u32              g_post_unplug_card_probed = 0u;
static u32              g_spec_local_burst_cnt = 0u;
#define SPEC_LOCAL_BURST_MAX 4u
static volatile u32     g_hud_aux_draws = 0u;

/* Persistent futex-parked 3T worker pool + async background YOLO dispatcher (0% idle CPU!) */
static volatile u32    g_pool_gen      = 0u;
static volatile u32    g_pool_stop     = 0u;
static volatile u32    g_pool_done_cnt = 0u;
static volatile u32    g_async_gen     = 0u;
static volatile u32    g_async_state   = 0u; /* 0=IDLE, 1=RUNNING, 2=DONE */
static u32             g_pool_active   = 0u;
static u32             g_infer_active  = 0u;
static u64             g_infer_tid     = 0ull;
static u64             g_worker_tid[2] = {0ull, 0ull};
static pthread_join_fn g_pjoin         = 0;

/* Async keyframe job handoff (coord writes only when g_async_state==0; infer_thread reads during ==1) */
static u32         g_infer_req_bytes = 0u;
static u32         g_infer_w = 0u, g_infer_h = 0u, g_infer_stride = 0u;
static u32         g_infer_cls = 0u, g_infer_mask = 0u, g_infer_seq = 0u, g_infer_epoch = 0u;
static u32         g_cam_orient = 0u;   /* live body orientation (0=0, 1=90CW, 2=180, 3=270CW) */
static u32         g_infer_orient = 0u; /* orientation captured for in-flight async job */
static u32         g_infer_rot_wx0 = 0u; /* vertical 1:1 sliding window sensor-X origin for rot in {1,3} */
static u32         g_rot_scan_cnt = 0u;  /* Center/Top/Bottom idle portrait scan counter */
static int         g_test_force_orient = -1; /* <0 = read appFw.so 0x0243C150; 0..3 = test override */
static u32         g_infer_is_l0_tele = 0u;
static u32         g_infer_roi_subject; /* zero for unseeded search */
static u32         g_infer_is_spec_local = 0u; /* 1 = fast ~10.5 ms Stage-2 L0 96x96 local eye boost! */
static u32         g_infer_local_ox = 0u, g_infer_local_oy = 0u;
static u32         g_infer_local_refined = 0u;
static u32         g_infer_tele_ox = 0u, g_infer_tele_oy = 0u;
static u32         g_infer_tele_l0_w = 640u, g_infer_tele_l0_h = 426u;
static u32         g_infer_l1_bytes = 0u, g_infer_l1_stride = 320u;
static u32         g_tele_dispatch_cnt = 0u;
static u64         g_infer_cap_tick = 0ull;
static int         g_infer_has_prev = 0;
static u32         g_infer_prev_cls = P1S3_CLS_NONE;
static u16         g_infer_prev_cx = 0u, g_infer_prev_cy = 0u;
static int         g_infer_area_roi_on = 0;
static u16         g_infer_area_roi_x0 = 0u, g_infer_area_roi_y0 = 0u;
static u16         g_infer_area_roi_x1 = 0u, g_infer_area_roi_y1 = 0u;
static u16         g_infer_area_roi_cx = 0u, g_infer_area_roi_cy = 0u;
static P1DetResult g_infer_res;

/* ILCE-1 4.00 CP AF Area Settings at M=0x0117E6E0 (+0x740..+0x81B, 220 B, verified on cpapp-b.bin 0x007D1C98 / 0x0018EEAC):
 *   +0x00 (u16): spotX (0..640)    +0x02 (u16): spotY (0..480)
 *   +0x1C (u32): af_area (0=Wide, 1=Center, 3=Spot, 5=ExpandSpot, 11=Zone, 12=Local/Touch, 13=Custom)
 *   +0x26 (u16): semimulti_num (1..9 Zone 9-grid)
 *   +0xC8 (u32): spot_size (0=S, 1=M, 2=L, 3=XS, 4=XL)
 *   +0xCC (u16): custom frame_w    +0xCE (u16): custom frame_h
 *   +0xD8 (u32): focus_area_tracking_mode (0=Wide/Zone/Spot, 1=Tracking:*) */
#define CP_AF_AREA_BASE_VA  0x0117EE20u
#define CP_AF_AREA_READ_LEN 220u

typedef struct {
    u32 valid;
    u32 active;       /* 1 = Spot/Zone ROI + L0 2x Spot crop active (0 in Wide or once rt_active==1!) */
    u32 af_area;
    u32 spot_size;
    u32 zone_num;
    u32 track_mode;
    u16 cx_l0, cy_l0;
    u16 x0_l0, y0_l0, x1_l0, y1_l0;
    u64 last_read_ns;
} CpAfAreaRoi;

static CpAfAreaRoi g_area_roi;
static u32         g_area_roi_prev_rt_active = 0u;
static u32         g_infer_us = 0u;
static int         g_test_force_track_only = 0;
static volatile int g_test_async_sim_mode   = 0; /* 0=sync, 1=stage_delayed_kf, 2=deliver_delayed_kf */
static int         g_test_delayed_ready    = 0;
static int         g_test_force_l0_tele    = 0; /* 0=auto, 1=force_l1, 2=force_l0_tele */

/* 64-frame (~533 ms @ 120 Hz / ~1066 ms @ 60 Hz) trajectory & motion history ring for delayed YOLO propagation */
#define HIST_RING_LEN 64u
typedef struct {
    u32 seq;
    u32 epoch;
    i16 gx, gy;         /* global camera pan (L1 px) prev -> this frame */
    i16 obj_dx, obj_dy; /* verified tracked subject shift (L1 px) prev -> this frame */
    u8  obj_ok;         /* 1 if local tracker had FB-verified lock on this step */
    u8  valid;
} HistMotionSlot;

static HistMotionSlot g_hist_ring[HIST_RING_LEN];
static u32            g_hist_head   = 0u;
static u32            g_track_epoch = 1u;

/* Lightweight <0.7 ms L1 Y+U+V color inter-frame tracker with global pan + FB consistency + short-miss coasting */
typedef struct {
    u32 active;
    u32 trk_id;          /* unique monotonic subject ID for RT tracking identity binding */
    u32 kf_hits;         /* consecutive agreeing YOLO/specialist keyframes on this subject */
    u32 class_id;
    u32 af_kind;
    i32 score;
    u32 l1_w, l1_h;
    u16 box[4];          /* current L1 [x0, y0, x1, y1] */
    i16 vx, vy;          /* smoothed object-relative L1 velocity (px/step, clamped -12..+12) */
    u32 guide_valid;
    i16 guide_off_x;     /* H2 eye-search hint offset from box center */
    i16 guide_off_y;
    /* Track A-v8: tracked auxiliary part offset (L1) & refined eye offset (L0) */
    u32 part_aux_valid;
    i32 part_aux_score;
    i16 part_off_x;
    i16 part_off_y;
    u32 eye_valid;
    i32 eye_score;
    i16 eye_off_l0_x;
    i16 eye_off_l0_y;
    u32 inter_frames;    /* inter-frames tracked since last YOLO keyframe */
    u32 miss_keyframes;  /* consecutive missed YOLO keyframes coasted via strong FB-verified match */
    u32 miss_streak;     /* consecutive transient inter-frame misses coasted (bounded by coast_limit) */
    u32 tpl_valid;
    u16 tpl_w, tpl_h;    /* inner-70% template dimensions in L1 pixels */
    i16 tpl[256];        /* 16x16 mean-subtracted Y template */
    i16 tpl_u[64];       /* 8x8 mean-subtracted U chroma template */
    i16 tpl_v[64];       /* 8x8 mean-subtracted V chroma template */
    u32 tpl_contrast;    /* mean |tpl[i]| for flat-sky anti-drift guard */
    u32 tpl_uv_contrast; /* mean (|tpl_u|+|tpl_v|)/2 for color subject discrimination */
} L1Tracker;

static L1Tracker g_trk;
typedef struct { u8 f[16],cu[16],cv[16]; int y,u,v,texture; } SubjectLook;
static struct {
    u32 id,last,cls,gap,passive,doubt,competition;
    u64 anchor,seen;
    int x,y,w,h;
    SubjectLook ref;
} hold;
enum { LOCK_REJECT=1, LOCK_BACK=2, LOCK_BRIDGE=4, LOCK_TIMEOUT=8,
       LOCK_NCC_FB=16, LOCK_BLANK=32, LOCK_LOST=64, LOCK_LATE=128 };
static u32 lock_event, conflict_info;
static u32       g_next_trk_id = 1u;

/* One target binding per native tracking generation. */
typedef struct {
    u32 down;
    u32 press;
    u32 gen;
    u32 subject;
    u32 cls;
    u32 hits;
    u32 last_seq;
    u16 last_cx, last_cy, last_w, last_h;
    u32 native_id;
    u16 stock_x, stock_y;
    u32 bound_subject, bound_class, bound_native, bound_seq;
    u32 s1_generation, retired;
    u32 losses, reacquire_class;
} P1S3RtPolicy;

static P1S3RtPolicy g_rt_pol;
enum { R_IDLE,R_INACTIVE,R_GEN,R_NO_TARGET,R_SCORE,R_MISS,R_BOX,R_ID,R_BIND,
       R_OFFSET,R_MOTION,R_WAIT,R_NEAR,R_PRIORITY,R_STOCK,R_IO,R_COUNT };
#include "wide_owner.h"
static u32 rt_reason, rt_anchor_id;
static u64 rt_anchor_tick;
static int rt_recent_anchor(void);
static u32 rt_match_seq,rt_match_id; /* one observed position, never a predicted/coasted frame */
static u32 rt_diag,bind_detail;
static u32 g_rt_phase_breaks,g_rt_phase_hold,g_rt_phase_gen,g_rt_phase_bseq;
static u64 g_rt_bound_tick,g_rt_last_tick;
static u32 g_rt_tick_gen,g_rt_tick_bseq,g_rt_tick_lseq,g_rt_bound_type,g_rt_last_type;
static u32 g_rt_sw_gen,g_rt_sw_sub,g_rt_sw_seq,g_rt_sw_hits;
enum { B_CLASS=1,B_PHASE,B_WEAK,B_TIME,B_DISTANCE,B_REPEAT };
static int rt_consistent(u32 seq,u32 tag);
static int rt_quality_good(const P1S3Header *h) {
    return (h->quality_1516 & 0x00ffff00u)==0x00010100u && !h->quality_48;
}
static u64 rt_cur_tick(u32 seq);
static u32 rt_vd_delta(u64 t0, u64 t1) {
    return (u32)(((t1 - t0 + 8342ull) * 257441ull) >> 32);
}
static u32 rt_eff_type(u32 tag) {
    if (g_cp_snap.rt_stock_type==1u || g_cp_snap.rt_stock_type==2u) return g_cp_snap.rt_stock_type;
    return !(tag&0xffff00feu) ? 1u : 0u;
}
static int rt_gap_candidate(u32 seq,u32 tag) {
    u32 gap=seq-g_rt_pol.last_seq;
    u32 ty=rt_eff_type(tag);
    int tok_ok=(ty==2u)?!(tag&0xffff0000u):(ty==1u && !(tag&0xffff00feu));
    return gap>=5 && gap<=10 && g_rt_pol.hits>=2 && g_rt_pol.bound_subject==g_trk.trk_id &&
        g_trk.active && g_trk.score>=600 && g_trk.kf_hits>=2 &&
        g_rt_pol.native_id!=tag && tok_ok &&
        rt_consistent(seq,tag);
}
static i32 lead_x,lead_y;

/* Observed O+84 sample tag on the 119.88 Hz (120000/1001) sensor VD clock:
 * type 1: split 9-bit counter (hi pairs, lo parity).
 * type 2: linear 119.88 Hz S2 burst / PreCap counter.
 * Legacy unknown tokens (type 0) still require exact equality. */
static int rt_follows_ex(u32 type,u32 prev,u32 next,u32 delta) {
    if (!prev || !next || prev==0xffffffffu || next==0xffffffffu) return 0;
    if (type==2u) {
        if ((prev|next)&0xffff0000u) return 0;
        return (next-prev)==delta;
    }
    if ((prev|next)&0xffff00feu) return prev==next;
    return (((next>>7)+(next&1)-(prev>>7)-(prev&1)-delta)&511u)==0;
}
/* A single phase reference per native generation, clocked on CNTPCT -> 119.88 Hz VD ticks
 * so H_MONI switching across 59.94 / 89.9 / 119.88 Hz never breaks phase.
 * 2 = one-edge skew on a previously bound, live and matching subject. */
static int rt_consistent(u32 seq,u32 tag) {
    u32 anchor=g_rt_pol.bound_native ? g_rt_pol.bound_native : g_rt_pol.native_id;
    u32 start=g_rt_pol.bound_native ? g_rt_pol.bound_seq : g_rt_pol.last_seq;
    if (!anchor || !tag || seq<start) return 0;
    u32 cur_ty=rt_eff_type(tag);
    u32 ref_ty=g_rt_pol.bound_native
        ? ((g_rt_tick_gen==g_rt_pol.gen && g_rt_tick_bseq==g_rt_pol.bound_seq && g_rt_bound_type) ? g_rt_bound_type : (!(anchor&0xffff00feu)?1u:0u))
        : ((g_rt_tick_gen==g_rt_pol.gen && g_rt_tick_lseq==g_rt_pol.last_seq && g_rt_last_type) ? g_rt_last_type : (!(anchor&0xffff00feu)?1u:0u));
    if (cur_ty!=ref_ty) return 0;
    u64 cur_t=rt_cur_tick(seq);
    u64 ref_t=0ull;
    if (g_rt_pol.bound_native) {
        if (g_rt_tick_gen==g_rt_pol.gen && g_rt_tick_bseq==g_rt_pol.bound_seq) ref_t=g_rt_bound_tick;
    } else {
        if (g_rt_tick_gen==g_rt_pol.gen && g_rt_tick_lseq==g_rt_pol.last_seq) ref_t=g_rt_last_tick;
    }
    u32 delta=(cur_t && ref_t && cur_t>=ref_t) ? rt_vd_delta(ref_t,cur_t) : (seq-start);
    if (cur_ty==0u) return rt_follows_ex(0u,anchor,tag,delta);
    if (seq!=g_rt_pol.last_seq && tag==g_rt_pol.native_id) return 0;
    if (rt_follows_ex(cur_ty,anchor,tag,delta)) return 1;
    u32 err=(cur_ty==2u) ? ((tag-anchor)-delta)
                         : (((tag>>7)+(tag&1)-(anchor>>7)-(anchor&1)-delta)&511u);
    int skew1=(cur_ty==2u) ? (err==1u || err==0xffffffffu) : (err==1u || err==511u);
    if (!skew1) return 0;
    if (!g_rt_pol.bound_native) return (delta>=2u && seq>g_rt_pol.last_seq) ? 1 : 0;
    if (!g_trk.active ||
        g_trk.trk_id!=g_rt_pol.bound_subject || g_trk.class_id!=g_rt_pol.bound_class ||
        g_trk.score<(g_trk.kf_hits>=2u?260:500) || g_trk.miss_streak ||
        (g_trk.miss_keyframes && !(g_trk.miss_keyframes==1 && rt_match_id==g_trk.trk_id && rt_match_seq==seq))) return 0;
    return 2;
}
__attribute__((used,noinline)) static int rt_pair_ok(u32 tag,u32 seq) {
    u32 gap=seq-g_rt_pol.last_seq;
    return gap<=4 && rt_consistent(seq,tag);
}

/* Geometry eligibility is independent of AF permit. A distant target may
 * request correction, but its display tag must still pass the strict test. */
__attribute__((used,noinline)) static int rt_pair_spatial(const P1S3Proposal *p) {
    return p->af_kind==P1S3_TGT_BODY && g_trk.kf_hits>=2 &&
        g_rt_pol.stock_x>=p->af_x0 && g_rt_pol.stock_x<p->af_x1 &&
        g_rt_pol.stock_y>=p->af_y0 && g_rt_pol.stock_y<p->af_y1;
}

__attribute__((used,noinline)) static int rt_prepolicy_keep_nid0(const P1S3Header *h, u32 cur_seq) {
    return h && !h->rt.rt_stock_id && rt_quality_good(h) &&
           g_rt_pol.bound_native && g_rt_pol.hits >= 2u &&
           g_rt_pol.subject == g_trk.trk_id &&
           cur_seq > g_rt_pol.last_seq && cur_seq - g_rt_pol.last_seq <= 3u;
}

static void rt_policy_reset(void) {
    rt_match_id=rt_match_seq=0;
    g_rt_pol.losses=g_rt_pol.reacquire_class=0;
    g_rt_pol.down = 0u;
    g_rt_pol.gen = 0u;
    g_rt_pol.subject = 0u;
    g_rt_pol.cls = 0u;
    g_rt_pol.hits = 0u;
    g_rt_pol.native_id = g_rt_pol.bound_native = g_rt_pol.bound_subject = g_rt_pol.bound_class = 0;
    g_rt_pol.last_seq = 0u;
    g_cur_rt_engaged = 0u;
    g_rt_phase_breaks = g_rt_phase_hold = g_rt_phase_gen = g_rt_phase_bseq = 0u;
    g_rt_bound_tick = g_rt_last_tick = 0ull;
    g_rt_tick_gen = g_rt_tick_bseq = g_rt_tick_lseq = g_rt_bound_type = g_rt_last_type = 0u;
    g_rt_sw_gen = g_rt_sw_sub = g_rt_sw_seq = g_rt_sw_hits = 0u;
}

static void rt_retire_binding(void) {
    g_rt_pol.reacquire_class = g_rt_pol.bound_class;
    g_rt_pol.bound_native = g_rt_pol.bound_subject = g_rt_pol.bound_class = 0u;
    g_rt_pol.bound_seq = g_rt_pol.native_id = g_rt_pol.last_seq = 0u;
    g_rt_pol.losses = 0u;
    g_rt_phase_breaks = g_rt_phase_hold = g_rt_phase_gen = g_rt_phase_bseq = 0u;
    g_rt_bound_tick = g_rt_last_tick = 0ull;
    g_rt_tick_gen = g_rt_tick_bseq = g_rt_tick_lseq = g_rt_bound_type = g_rt_last_type = 0u;
    g_rt_sw_gen = g_rt_sw_sub = g_rt_sw_seq = g_rt_sw_hits = 0u;
}

static int rt_note_subject_switch(u32 cur_seq, u32 act_cls, u32 ntag) {
    u32 cur_ty = rt_eff_type(ntag);
    int valid_counter = (cur_ty == 1u) || (cur_ty == 2u && !(ntag & 0xffff0000u));
    if (!g_rt_pol.bound_native || !valid_counter || act_cls != g_rt_pol.bound_class ||
        !g_trk.trk_id || g_trk.trk_id == g_rt_pol.bound_subject ||
        g_trk.kf_hits < 2u || g_trk.score < 650) {
        g_rt_sw_hits = 0u;
        return 0;
    }
    if (g_rt_sw_gen == g_rt_pol.gen && g_rt_sw_sub == g_trk.trk_id) {
        if (cur_seq != g_rt_sw_seq) { g_rt_sw_seq = cur_seq; ++g_rt_sw_hits; }
    } else {
        g_rt_sw_gen = g_rt_pol.gen; g_rt_sw_sub = g_trk.trk_id;
        g_rt_sw_seq = cur_seq; g_rt_sw_hits = 1u;
    }
    if (g_rt_sw_hits >= 3u) {
        u32 keep_gen = g_rt_pol.gen, keep_sub = g_trk.trk_id;
        rt_retire_binding();
        /* Preserve 1 pre-confirmed hit for this exact subject so the next frame in
         * reacquire_class immediately enters 2-frame pair confirmation without extra lag. */
        g_rt_sw_gen = keep_gen; g_rt_sw_sub = keep_sub;
        g_rt_sw_seq = cur_seq;  g_rt_sw_hits = 1u;
        return 1;
    }
    return 0;
}

static u32 u32_diff(u32 a, u32 b) { return (a > b) ? (a - b) : (b - a); }

__attribute__((used,noinline)) static int rt_policy_step(const P1S3RtState *rt, u32 cur_seq, int have_target,
                          u32 act_cls, const P1AfSelection *sel,
                          u32 l0_w, u32 l0_h, P1S3RtExt *out_ext) {
    memset(out_ext, 0, sizeof(*out_ext));
    rt_diag=bind_detail=0;
    rt_reason=R_INACTIVE;
    if (!g_rt_enabled || !rt || !rt->rt_area_mode || !rt->rt_active || rt->cp_generation == 0u) {
        rt_policy_reset();
        return 0;
    }
    /* Live calls always pass the coherent header snapshot. O+0x48 means
     * retained geometry even when the two tracking lanes have failed. */
    if (!rt_quality_good(&g_cp_snap)) {
        rt_reason=R_ID; rt_diag|=1; goto lost;
    }
    u32 g=rt->cp_generation;
    if (!g_rt_pol.down || g_rt_pol.gen!=g) {
        rt_policy_reset();
        g_rt_pol.gen=g;
        g_rt_pol.down=1;
        if (!++g_rt_pol.press) g_rt_pol.press=1;
    }
    rt_reason=R_GEN;
    if (g==g_rt_pol.retired || cur_seq<g) goto lost;
    rt_reason=R_NO_TARGET;
    if (!have_target || !sel || !g_trk.active || !g_trk.trk_id) goto lost;
    rt_reason=R_MISS;
    int bound_confirmed=g_rt_pol.bound_subject==g_trk.trk_id && g_rt_pol.bound_class==act_cls &&
        g_trk.kf_hits>=2u;
    int coast1_ok=bound_confirmed && g_rt_pol.hits>=2u && g_trk.miss_streak==1u &&
        !g_trk.miss_keyframes && g_trk.score>=350;
    int measured=bound_confirmed && rt_match_seq==cur_seq && rt_match_id==g_trk.trk_id &&
        g_trk.score>=260;
    if ((g_trk.miss_streak && !coast1_ok) ||
        (g_trk.miss_keyframes && !(measured && g_trk.miss_keyframes==1u)) ||
        g_trk.class_id!=act_cls || !rt_recent_anchor()) goto lost;
    rt_reason=R_SCORE;
    u32 min_af_score=(bound_confirmed && g_rt_pol.hits>=2u)?260u:350u;
    if (sel->af_score<min_af_score || sel->af_score>1000u) goto lost;
    rt_reason=R_BOX;
    if (l0_w!=640u || l0_h!=426u || act_cls-1u>6u || sel->af_kind-1u>2u) goto lost;
    u32 x0 = sel->af_x0, y0 = sel->af_y0;
    u32 x1 = (sel->af_x1 >= 640u) ? 639u : sel->af_x1;
    u32 y1 = (sel->af_y1 >= 426u) ? 425u : sel->af_y1;
    if (x1 <= x0 + 2u || y1 <= y0 + 2u) goto lost;
    u32 cx = (x0 + x1) >> 1;
    u32 cy = (y0 + y1) >> 1;
    u32 bw = x1 - x0;
    u32 bh = y1 - y0;

    /* Never infer identity from an unconfirmed frame-filling body; allow confirmed
     * multi-keyframe close subjects (up to ~97% frame) so close people still pull back. */
    if (sel->af_kind==P1S3_TGT_BODY && bw>=576 && bh>=384 &&
        ((bw>=624 && bh>=412) || g_trk.kf_hits<2u || g_trk.score<600) &&
        (!g_rt_pol.bound_subject || g_rt_pol.bound_subject!=g_trk.trk_id)) goto lost;
    /* The native sample tag and AP track identity are separate.
     * A second identity requires continuity or explicit loss recovery. */
    u32 nx=rt->raw_x, ny=rt->raw_y, nw=rt->raw_w, nh=rt->raw_h;
    u32 tx=cx, ty=cy, tw=bw, th=bh;
    if (g_trk.l1_w==320 && g_trk.l1_h==213 && g_trk.box[2]>g_trk.box[0] && g_trk.box[3]>g_trk.box[1]) {
        tx=g_trk.box[0]+g_trk.box[2]; ty=g_trk.box[1]+g_trk.box[3];
        tw=2u*(g_trk.box[2]-g_trk.box[0]); th=2u*(g_trk.box[3]-g_trk.box[1]);
    }
    rt_reason=R_ID;
    if (!rt->rt_stock_id || rt->rt_stock_id==0xffffffffu) {
        /* 1-frame transient rt_stock_id==0 glitch at S2 edge (e.g. P#08 s=3846, P#11 s=5626):
         * still yield cleanly (return 0), but preserve hits/subject for <=3 seq so an immediate
         * in-phase recovery on the next frame does not pay an extra wait_second blink. */
        if (!rt->rt_stock_id && g_rt_pol.bound_native && g_rt_pol.hits>=2u &&
            g_rt_pol.subject==g_trk.trk_id && cur_seq>g_rt_pol.last_seq &&
            cur_seq-g_rt_pol.last_seq<=3u) {
            return 0;
        }
        goto lost;
    }
    rt_reason=R_BOX;
    if (nx>=640 || ny>=426 || (!nx && !ny) || (!nw != !nh) || nw>640 || nh>426 ||
        (nw && (nx<nw/2 || ny<nh/2 || nx+(nw+1)/2>640 || ny+(nh+1)/2>426))) goto lost;
    u32 dx=u32_diff(tx,nx),dy=u32_diff(ty,ny);
    /* Same subject can fill the frame while the stock point sits at its edge.
     * A contained, quality-checked point can survive a short scheduler gap. */
    int inside=nw && nh && sel->af_kind==P1S3_TGT_BODY && nx>=x0 && nx<x1 && ny>=y0 && ny<y1 &&
        g_trk.score>=500 && g_trk.kf_hits>=2 && nw<=bw && nh<=bh;
    int near=dx<=tw/(nw?2:4)+2 && dy<=th/(nw?2:4)+2 && dx<=80 && dy<=60 &&
        (!nw || (nw<=tw*4 && nh<=th*4 && tw<=nw*6 && th<=nh*6));
    /* A verified detector track can displace a generic background anchor.
     * A CP identity is still mandatory and checked AGAIN by each CP consumer. */
    int strong=g_trk.kf_hits &&
        g_trk.score>=500 && (g_trk.kf_hits>=2 || g_trk.score>=650);
    rt_reason=R_BIND;
    g_rt_pol.losses=0;
    if (g_rt_pol.reacquire_class) {
        /* Loss retired the old identity. Allow recovery via spatial continuity,
         * stock ROI overlap (inside||near), or a clear high-confidence same-class
         * subject (displacing a background STAPLE lock via two consistent observations). */
        int continuity=g_trk.kf_hits>=2 && g_trk.score>=650 &&
            g_trk.class_id==act_cls && g_trk.trk_id && g_rt_pol.last_w && g_rt_pol.last_h &&
            tw*2>=g_rt_pol.last_w && tw<=g_rt_pol.last_w*2u && th*2>=g_rt_pol.last_h && th<=g_rt_pol.last_h*2u &&
            u32_diff(tx,g_rt_pol.last_cx)<=tw/3+8 && u32_diff(ty,g_rt_pol.last_cy)<=th/3+8;
        int clear_reacq = 0;
        if (!continuity && !inside && !near &&
            act_cls == g_rt_pol.reacquire_class &&
            g_trk.kf_hits >= 2 && g_trk.score >= 650 && g_trk.class_id == act_cls && g_trk.trk_id) {
            /* Displacing a background STAPLE lock (!inside && !near && !continuity) requires
             * >=2 distinct frames of the same clear high-confidence subject before entering
             * 2-frame pair confirmation, preventing 1-frame transient pull-offs. */
            if (g_rt_sw_gen == g_rt_pol.gen && g_rt_sw_sub == g_trk.trk_id) {
                if (cur_seq != g_rt_sw_seq) { g_rt_sw_seq = cur_seq; ++g_rt_sw_hits; }
            } else {
                g_rt_sw_gen = g_rt_pol.gen; g_rt_sw_sub = g_trk.trk_id;
                g_rt_sw_seq = cur_seq; g_rt_sw_hits = 1u;
            }
            if (g_rt_sw_hits >= 2u) clear_reacq = 1;
        } else {
            g_rt_sw_hits = 0u;
        }
        u32 reacq_min = (inside || near) ? 450u : 600u;
        int reacq_strong = strong || ((inside || near) && g_trk.kf_hits >= 2 && g_trk.score >= 450);
        if (act_cls!=g_rt_pol.reacquire_class || !reacq_strong ||
            g_trk.kf_hits<2 || g_trk.score<(i32)reacq_min ||
            (!continuity && !inside && !near && !clear_reacq) ||
            (g_rt_pol.hits && (u32_diff(tx,g_rt_pol.last_cx)>tw/4+4 ||
             u32_diff(ty,g_rt_pol.last_cy)>th/4+4 ||
             u32_diff(tw,g_rt_pol.last_w)>tw/3 || u32_diff(th,g_rt_pol.last_h)>th/3))) {
            bind_detail=B_WEAK; goto lost;
        }
    }
    if (g_rt_pol.bound_native) {
        if (g_rt_pol.bound_class!=act_cls) { bind_detail=B_CLASS; goto lost; }
        if (g_rt_phase_gen!=g_rt_pol.gen || g_rt_phase_bseq!=g_rt_pol.bound_seq) {
            g_rt_phase_gen=g_rt_pol.gen; g_rt_phase_bseq=g_rt_pol.bound_seq;
            g_rt_phase_breaks=g_rt_phase_hold=0u;
        }
        int phase=rt_consistent(cur_seq,rt->rt_stock_id);
        if (!phase) {
            u32 ntag=rt->rt_stock_id;
            u32 cur_ty=rt_eff_type(ntag);
            int valid_counter=(cur_ty==1u) || (cur_ty==2u && !(ntag&0xffff0000u));
            int same_subj=g_trk.trk_id==g_rt_pol.bound_subject && strong &&
                u32_diff(tx,g_rt_pol.last_cx)<=g_rt_pol.last_w/2+24u &&
                u32_diff(ty,g_rt_pol.last_cy)<=g_rt_pol.last_h/2+24u;
            if (!valid_counter) {
                /* Native entered unknown non-split hold token (legacy type==0).
                 * Yield while held and remember so a clean return can re-anchor. */
                if (same_subj) g_rt_phase_hold=1u;
                bind_detail=(ntag==g_rt_pol.native_id)?B_REPEAT:B_PHASE;
                goto lost;
            }
            if (ntag==g_rt_pol.native_id && cur_ty==g_rt_bound_type) {
                bind_detail=B_REPEAT; goto lost;
            }
            /* Re-anchor immediately on clean type=1 <-> type=2 switch (S2 burst / PreCap),
             * after linear-hold exit, or after >=3 consecutive B_PHASE frames (>=6 seq) on same subject. */
            int type_switch=(g_rt_bound_type==1u && cur_ty==2u) || (g_rt_bound_type==2u && cur_ty==1u);
            if (same_subj && (type_switch || g_rt_phase_hold || (g_rt_phase_breaks>=2u && cur_seq>=g_rt_pol.last_seq+6u))) {
                u64 ct=rt_cur_tick(cur_seq);
                g_rt_pol.bound_native=ntag; g_rt_pol.bound_seq=cur_seq;
                g_rt_pol.native_id=ntag;
                g_rt_pol.stock_x=(u16)nx; g_rt_pol.stock_y=(u16)ny;
                g_rt_pol.last_seq=cur_seq;
                g_rt_pol.last_cx=(u16)tx; g_rt_pol.last_cy=(u16)ty;
                g_rt_pol.last_w=(u16)tw;  g_rt_pol.last_h=(u16)th;
                g_rt_pol.hits=1u; g_rt_pol.subject=g_trk.trk_id; g_rt_pol.cls=act_cls;
                if (!++g_rt_pol.press) g_rt_pol.press=1u;
                g_rt_phase_gen=g_rt_pol.gen; g_rt_phase_bseq=cur_seq;
                g_rt_phase_breaks=g_rt_phase_hold=0u;
                g_rt_bound_tick=ct; g_rt_last_tick=ct;
                g_rt_tick_gen=g_rt_pol.gen; g_rt_tick_bseq=cur_seq; g_rt_tick_lseq=cur_seq;
                g_rt_bound_type=cur_ty; g_rt_last_type=cur_ty;
                rt_reason=R_WAIT;
                return 0;
            }
            if (same_subj) ++g_rt_phase_breaks;
            else (void)rt_note_subject_switch(cur_seq, act_cls, ntag);
            bind_detail=B_PHASE; goto lost;
        }
        g_rt_phase_breaks=g_rt_phase_hold=0u;
        if (phase==2) {
            if (rt_match_seq!=cur_seq || rt_match_id!=g_trk.trk_id ||
                u32_diff(tx,g_rt_pol.last_cx)>g_rt_pol.last_w/4+8 ||
                u32_diff(ty,g_rt_pol.last_cy)>g_rt_pol.last_h/4+8) { bind_detail=B_WEAK; goto lost; }
            rt_diag|=8;
        }
        if (g_rt_pol.bound_subject!=g_trk.trk_id) {
            /* Detector reacquisition after loss: local continuity, two new observations.
             * If a clear high-confidence same-class subject persists for >=3 distinct frames
             * while the old bound_subject is gone, retire the stale binding instead of deadlocking. */
            if (!strong) { g_rt_sw_hits=0u; bind_detail=B_WEAK; goto lost; }
            u32 elapsed=cur_seq-g_rt_pol.last_seq;
            if (elapsed>30 && !(elapsed<=60 && g_trk.score>=550 && nw && nh &&
                (tw>=48 || th>=64) && tw>=24 && th>=40 &&
                tw*2>=g_rt_pol.last_w && th*2>=g_rt_pol.last_h &&
                tw*2<=3*g_rt_pol.last_w && th*2<=3*g_rt_pol.last_h &&
                dx<=tw/2 && dy<=th/2)) {
                (void)rt_note_subject_switch(cur_seq, act_cls, rt->rt_stock_id);
                bind_detail=B_TIME; goto lost;
            }
            if (u32_diff(tx,g_rt_pol.last_cx)>g_rt_pol.last_w/2+12 ||
                u32_diff(ty,g_rt_pol.last_cy)>g_rt_pol.last_h/2+12) {
                (void)rt_note_subject_switch(cur_seq, act_cls, rt->rt_stock_id);
                bind_detail=B_DISTANCE; goto lost;
            }
        }
        g_rt_sw_hits=0u;
    }
    rt_reason=R_OFFSET;
    if (!near && !strong) goto lost;
    if (g_trk.miss_streak && !near && !inside) goto lost;
    rt_reason=R_MOTION;
    if (!strong && g_rt_pol.hits && rt_pair_ok(rt->rt_stock_id,cur_seq) && cur_seq!=g_rt_pol.last_seq) {
        i32 ax=(i32)tx-g_rt_pol.last_cx, ay=(i32)ty-g_rt_pol.last_cy;
        i32 sx=(i32)nx-g_rt_pol.stock_x, sy=(i32)ny-g_rt_pol.stock_y;
        if (ax*sx+ay*sy < -36 || u32_diff((u32)(ax+640),(u32)(sx+640))>tw/3+8 ||
            u32_diff((u32)(ay+426),(u32)(sy+426))>th/3+8) goto lost;
    }
    cx=tx; cy=ty; bw=tw; bh=th;
    /* A new verified observation may rejoin an existing association after
     * scheduler jitter. Never extend an old CP lease or bridge a missing target. */
    int rejoin=rt_gap_candidate(cur_seq,rt->rt_stock_id) && rt_match_seq==cur_seq &&
        rt_match_id==g_trk.trk_id && g_rt_pol.cls==act_cls && (near || inside || measured) &&
        u32_diff(cx,g_rt_pol.last_cx)<=g_rt_pol.last_w/4+6 &&
        u32_diff(cy,g_rt_pol.last_cy)<=g_rt_pol.last_h/4+6 &&
        (measured || (u32_diff(nx,g_rt_pol.stock_x)<=nw/2+6 && u32_diff(ny,g_rt_pol.stock_y)<=nh/2+6));
    if (rejoin) rt_diag|=2;
    int broken = g_rt_pol.subject && ((!rt_pair_ok(rt->rt_stock_id,cur_seq) && !rejoin) || g_rt_pol.subject!=g_trk.trk_id ||
        g_rt_pol.cls!=act_cls ||
        u32_diff(cx,g_rt_pol.last_cx)>g_rt_pol.last_w+48u ||
        u32_diff(cy,g_rt_pol.last_cy)>g_rt_pol.last_h+48u);
    if (!g_rt_pol.subject || broken) {
        /* No pre-lock shortcut: require two distinct native observations. */
        if (broken && !++g_rt_pol.press) g_rt_pol.press=1;
        g_rt_pol.hits=1u;
        g_rt_pol.subject=g_trk.trk_id;
        g_rt_pol.cls=act_cls;
    } else if (cur_seq!=g_rt_pol.last_seq && g_rt_pol.hits<4u) ++g_rt_pol.hits;
    /* Bound motion to at most 1/4 of the measured body over 12 ticks.
     * Only stable, observed large RT bodies qualify for scheduler slack.
     * No time renewal, no extension on coasts, eyes or tiny targets. */
    u32 gap=cur_seq-g_rt_pol.last_seq;
    if (!broken && g_rt_pol.hits>=3 && (near || inside || measured) && strong && g_trk.score>=550 &&
        rt_match_seq==cur_seq && rt_match_id==g_trk.trk_id && gap && gap<=10 &&
        sel->af_kind==P1S3_TGT_BODY && bw>=64 && bh>=36 && tw>=64 && th>=36 && nw &&
        u32_diff(tw,g_rt_pol.last_w)<=tw/5 && u32_diff(th,g_rt_pol.last_h)<=th/5 &&
        u32_diff(cx,g_rt_pol.last_cx)*24<=tw*gap &&
        u32_diff(cy,g_rt_pol.last_cy)*24<=th*gap)
        rt_diag|=4;
    g_rt_pol.native_id=rt->rt_stock_id;
    g_rt_pol.stock_x=(u16)nx; g_rt_pol.stock_y=(u16)ny;
    g_rt_pol.last_seq = cur_seq;
    g_rt_pol.last_cx  = (u16)cx;
    g_rt_pol.last_cy  = (u16)cy;
    g_rt_pol.last_w   = (u16)bw;
    g_rt_pol.last_h   = (u16)bh;
    {
        u64 ct=rt_cur_tick(cur_seq);
        u32 ty=rt_eff_type(rt->rt_stock_id);
        g_rt_last_tick=ct; g_rt_tick_gen=g_rt_pol.gen; g_rt_tick_lseq=cur_seq; g_rt_last_type=ty;
        if (g_rt_pol.hits < 2u) { rt_reason=R_WAIT; return 0; }
        rt_reason=(near || inside)?R_NEAR:R_PRIORITY;
        /* Do not preserve a small in-body native AF box under a full AI display box. */
        if (!g_rt_pol.bound_native) {
            g_rt_pol.bound_native=rt->rt_stock_id;
            g_rt_pol.bound_seq=cur_seq;
            g_rt_bound_tick=ct; g_rt_tick_bseq=cur_seq; g_rt_bound_type=ty;
        }
    }
    g_rt_pol.reacquire_class=0;
    g_rt_sw_hits=0u;
    g_rt_pol.bound_subject=g_trk.trk_id;
    g_rt_pol.bound_class=act_cls;
    out_ext->cp_generation = g;
    out_ext->press         = g_rt_pol.press;
    out_ext->subject       = g_rt_pol.subject;
    out_ext->permit        = 1u;
    out_ext->seal          = P1S3_RT_SEAL;
    return 1;
lost:
    /* Only a sustained absence retires the binding. A phase mismatch,
     * stock priority, a different car or a scheduling gap alone cannot. */
    if (g_rt_pol.bound_native && (rt_reason==R_NO_TARGET || rt_reason==R_MISS)) {
        if (++g_rt_pol.losses>=3 && cur_seq>g_rt_pol.last_seq && cur_seq-g_rt_pol.last_seq>18u) {
            rt_retire_binding();
        }
    } else g_rt_pol.losses=0;
    if (g_rt_pol.subject && !++g_rt_pol.press) g_rt_pol.press=1;
    g_rt_pol.hits=g_rt_pol.subject=0;
    return 0;
}

static u32 load_le32(const void *p) {
    const u8 *b = (const u8 *)p;
    return (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
}

static u64 load_le64(const void *p) {
    const u8 *b = (const u8 *)p;
    return (u64)load_le32(b) | ((u64)load_le32(b + 4) << 32);
}

static void put_le32(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xffu);
    p[1] = (u8)((v >> 8) & 0xffu);
    p[2] = (u8)((v >> 16) & 0xffu);
    p[3] = (u8)((v >> 24) & 0xffu);
}

static u64 fnv1a_64(const u8 *b, u32 n) {
    u64 h = 14695981039346656037ull;
    for (u32 i = 0; i < n; ++i) { h ^= (u64)b[i]; h *= 1099511628211ull; }
    return h;
}

static u32 fnv1a_32(const u8 *b, u32 n) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; ++i) { h ^= (u32)b[i]; h *= 16777619u; }
    return h;
}

static int write_all_fd(int fd, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 off = 0u;
    while (off < len) {
        i64 w = sc6(SYS_write, fd, (i64)(p + off), (i64)(len - off), 0, 0, 0);
        if (w <= 0) return -1;
        off += (u32)w;
    }
    return 0;
}

static int file_exists_and_unlink(const char *path) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0;
    (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    (void)sc6(SYS_unlinkat, AT_FDCWD, (i64)path, 0, 0, 0, 0);
    return 1;
}

static int read_posix_file(const char *path, u8 *dst, u32 max_len, u32 *out_len) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_RDONLY, 0, 0, 0);
    if (fd < 0) return -1;
    u32 total = 0u;
    while (total < max_len) {
        u32 req = max_len - total;
        if (req > 65536u) req = 65536u;
        i64 n = sc6(SYS_read, fd, (i64)(dst + total), (i64)req, 0, 0, 0);
        if (n < 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -2; }
        if (n == 0) break;
        total += (u32)n;
    }
    (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    *out_len = total;
    return (total >= 128u) ? 0 : -3;
}

/* ==================== Shared Bus Shims (unified_bus.c) ==================== */
static inline int  read_cp_ro(u32 cp_va, u8 *dst, u32 len) { return ubus_read_cp_ro(cp_va, dst, len); }
static inline int  read_cp_u32(u32 cp_va, u32 *out) { return ubus_read_cp_u32(cp_va, out); }
static inline int  uipc_send_v4(u32 dst_va, const u8 *data, u32 size, u32 *out_res) { return ubus_uipc_send_v4(dst_va, data, size, out_res); }
static inline int  uipc_cas_u32(u32 dst_va, u32 old_val, u32 new_val, u32 *out_res) { return ubus_uipc_cas_u32(dst_va, old_val, new_val, out_res); }
static inline int  uipc_write_buf(u32 dst_va, const u8 *src, u32 len) { return ubus_uipc_write_buf(dst_va, src, len); }
static inline int  uipc_zero_range(u32 base_va, u32 total_len) { return ubus_uipc_zero_range(base_va, total_len, 0); }
static inline int  count_nonzero_range(u32 base_va, u32 total_len, u32 *out_nz) { return ubus_count_nonzero_range(base_va, total_len, out_nz); }
static inline int  verify_cp_identity_and_stage1(void) { return ubus_verify_cp_identity_and_stage1(0, 0, 0); }

/* ==================== CP 6-Hook Install & Reverse Stock Teardown ==================== */

typedef struct {
    u32 va;
    u32 orig_u32;
    u32 patch_u32;
} CpHookSite;

static void get_hook_sites(CpHookSite sites[9]) {
    sites[0].va = P1S3_SITE_H1_VA; sites[0].orig_u32 = P1S3_SITE_H1_ORIG_U32; sites[0].patch_u32 = P1S3_SITE_H1_PATCH_U32;
    sites[1].va = P1S3_SITE_H2_VA; sites[1].orig_u32 = P1S3_SITE_H2_ORIG_U32; sites[1].patch_u32 = P1S3_SITE_H2_PATCH_U32;
    sites[2].va = P1S3_SITE_H3_VA; sites[2].orig_u32 = P1S3_SITE_H3_ORIG_U32; sites[2].patch_u32 = P1S3_SITE_H3_PATCH_U32;
    sites[3].va = P1S3_SITE_H4_VA; sites[3].orig_u32 = P1S3_SITE_H4_ORIG_U32; sites[3].patch_u32 = P1S3_SITE_H4_PATCH_U32;
    sites[4].va = P1S3_SITE_H5_VA; sites[4].orig_u32 = P1S3_SITE_H5_ORIG_U32; sites[4].patch_u32 = P1S3_SITE_H5_PATCH_U32;
    sites[5].va = P1S3_SITE_H6_VA; sites[5].orig_u32 = P1S3_SITE_H6_ORIG_U32; sites[5].patch_u32 = P1S3_SITE_H6_PATCH_U32;
    sites[6].va = P1S3_SITE_H7_VA; sites[6].orig_u32 = P1S3_SITE_H7_ORIG_U32; sites[6].patch_u32 = P1S3_SITE_H7_PATCH_U32;
    sites[7].va = P1S3_SITE_H8_VA; sites[7].orig_u32 = P1S3_SITE_H8_ORIG_U32; sites[7].patch_u32 = P1S3_SITE_H8_PATCH_U32;
    sites[8].va = P1S3_SITE_H9_VA; sites[8].orig_u32 = P1S3_SITE_H9_ORIG_U32; sites[8].patch_u32 = P1S3_SITE_H9_PATCH_U32;
}

static void h10_read_telem_snap(void) {
    if (!ubus_dma_is_ready() || !g_cp_h10_installed) return;
    (void)read_cp_ro(H10_CTRL_VA + 48u, ((u8 *)&g_h10_telem_snap) + 48u, 80u);
    g_h10_telem_snap.magic = H10_MAGIC;
}

static void h10_disarm_cp(void) {
    if (!g_cp_h10_installed || !g_h10_armed_on_cp || !ubus_dma_is_ready()) {
        g_h10_armed_on_cp = 0u;
        return;
    }
    H10Ctrl z;
    memset(&z, 0, 48u);
    z.magic = H10_MAGIC;
    (void)uipc_write_buf(H10_CTRL_VA, (const u8 *)&z, 48u);
    g_h10_armed_on_cp = 0u;
    ++g_h10_ap_disarms;
}

static void h10_pack_status_tail(P1S3Header *snap) {
    if (!snap) return;
    H10StatusTail t;
    memset(&t, 0, sizeof(t));
    t.magic = H10_MAGIC;
    u32 err_abs = (g_cp_h10_install_rc < 0) ? (u32)(-g_cp_h10_install_rc) : 0u;
    if (err_abs > 255u) err_abs = 255u;
    u32 ap_reqs_c = (g_h10_ap_reqs > 65535u) ? 65535u : g_h10_ap_reqs;
    t.status_flags = (g_cp_h10_installed ? 1u : 0u) |
                     (g_cp_h10_l2_restored ? 2u : 0u) |
                     (g_cp_h10_hook_restored ? 4u : 0u) |
                     (g_cp_h10_code_zero ? 8u : 0u) |
                     ((err_abs & 0xFFu) << 8) |
                     ((ap_reqs_c & 0xFFFFu) << 16);
    t.calls             = g_h10_telem_snap.calls;
    t.submitted         = g_h10_telem_snap.submitted;
    t.sa_busy           = g_h10_telem_snap.sa_busy;
    t.yield_native      = g_h10_telem_snap.yield_native;
    t.skip_in_box       = g_h10_telem_snap.skip_in_box;
    t.skip_cooldown     = g_h10_telem_snap.skip_cooldown;
    t.skip_other        = g_h10_telem_snap.skip_other;
    t.last_reason       = g_h10_telem_snap.last_reason;
    t.last_written_xh   = g_h10_telem_snap.last_written_xh;
    t.last_written_yh   = g_h10_telem_snap.last_written_yh;
    t.last_mode_flags   = g_h10_telem_snap.last_mode_flags;
    t.last_d_state_pre   = g_h10_telem_snap.last_d_state_pre;
    t.last_d_state_post  = g_h10_telem_snap.last_d_state_post;
    t.last_submit_gen    = g_h10_telem_snap.last_submit_gen;
    t.ap_disarms         = g_h10_ap_disarms;
    t.reason_mask        = g_h10_telem_snap.reason_mask;
    t.last_active_reason = g_h10_telem_snap.last_active_reason;
    t.last_l0_wh         = g_h10_telem_snap.last_l0_wh;
    t.last_raw_xy        = g_h10_telem_snap.last_raw_xy;
    memcpy(snap->pad_tail, &t, sizeof(t));
}

/* 6 hardware-verified ILCE-1 4.00 Full-Time DMF hook sites sharing CP Page 2 (0x00113000) */
#include "focus.h"
#define FTDMF_HOOK_COUNT  7u
#define FTDMF_HOOK_MASK   0x7Fu

static void get_ftdmf_hook_sites(CpHookSite sites[FTDMF_HOOK_COUNT]) {
    sites[0].va = FTDMF_H1_SITE_VA; sites[0].orig_u32 = FTDMF_H1_ORIG_U32; sites[0].patch_u32 = P1S3_SITE_FD1_PATCH_U32;
    sites[1].va = FTDMF_H2_SITE_VA; sites[1].orig_u32 = FTDMF_H2_ORIG_U32; sites[1].patch_u32 = P1S3_SITE_FD2_PATCH_U32;
    sites[2].va = FTDMF_H3_SITE_VA; sites[2].orig_u32 = FTDMF_H3_ORIG_U32; sites[2].patch_u32 = P1S3_SITE_FD3_PATCH_U32;
    sites[3].va = FTDMF_H4_SITE_VA; sites[3].orig_u32 = FTDMF_H4_ORIG_U32; sites[3].patch_u32 = P1S3_SITE_FD4_PATCH_U32;
    sites[4].va = FTDMF_H5_SITE_VA; sites[4].orig_u32 = FTDMF_H5_ORIG_U32; sites[4].patch_u32 = P1S3_SITE_FD5_PATCH_U32;
    sites[6].va=A1_FOCUS_SITE;sites[6].orig_u32=A1_FOCUS_ORIG;sites[6].patch_u32=A1_FOCUS_PATCH;
    sites[5].va = FTDMF_H6_SITE_VA; sites[5].orig_u32 = FTDMF_H6_ORIG_U32; sites[5].patch_u32 = P1S3_SITE_FD6_PATCH_U32;
}

static void ftdmf_sync_to_cp(void) {
    if (!g_cp_h10_installed || g_cp_ftdmf_hooks_mask != FTDMF_HOOK_MASK) return;
    u32 val = __atomic_load_n(&g_ftdmf_enabled, __ATOMIC_ACQUIRE) ? 1u : 0u;
    int temp_dma = 0;
    if (!ubus_dma_is_ready()) {
        if (g_test_mode) return;
        if (ubus_dma_setup() != 0) return;
        temp_dma = 1;
    }
    (void)uipc_write_buf(FTDMF_CTRL_VA + 4u, (const u8 *)&val, 4u);
    if (temp_dma) {
        ubus_dma_teardown();
    }
}

/* Fail-soft Page 2 (0x00113000) + H10 (0x0073F5C8) + Full-Time DMF (FD1..FD5) installer.
 * Never blocks H1..H9 on mismatch. */
static int cp_install_h10_page2(void) {
    g_cp_h10_installed = 0u;
    g_cp_h10_l2_flipped = 0u;
    g_cp_h10_hook_restored = 0u;
    g_cp_h10_l2_restored = 0u;
    g_cp_h10_code_zero = 0u;
    g_cp_ftdmf_hooks_mask = 0u;
    g_cp_ftdmf_hooks_restored = 0u;
    g_h10_armed_on_cp = 0u;

    CpHookSite fd_sites[FTDMF_HOOK_COUNT];
    get_ftdmf_hook_sites(fd_sites);

    u32 l2_cur = 0u, c_nz = 99u, site_cur = 0u;
    if (!read_cp_u32(H10_L2_PTE_VA, &l2_cur)) { g_cp_h10_install_rc = -1; return -1; }
    if (!count_nonzero_range(H10_CODE_VA, H10_CODE_SIZE, &c_nz)) { g_cp_h10_install_rc = -2; return -2; }
    if (l2_cur != H10_L2_PTE_STOCK || c_nz != 0u) { g_cp_h10_install_rc = -3; return -3; }
    if (!read_cp_u32(H10_SITE_VA, &site_cur) || site_cur != H10_SITE_ORIG_U32) {
        g_cp_h10_install_rc = -4; return -4;
    }
    for (u32 i = 0u; i < FTDMF_HOOK_COUNT; ++i) {
        if (!read_cp_u32(fd_sites[i].va, &site_cur) || site_cur != fd_sites[i].orig_u32) {
            g_cp_h10_install_rc = -11 - (i32)i; return g_cp_h10_install_rc;
        }
    }
    if (P1S3_H10_BIN_LEN == 0u || A1_H10_LEN > H10_CODE_SIZE) {
        g_cp_h10_install_rc = -5; return -5;
    }
    if (uipc_write_buf(H10_CODE_VA, p1s3_h10_bin, P1S3_H10_BIN_LEN) != 0 ||
        uipc_write_buf(H10_CODE_VA+3612u,focus_code,sizeof focus_code)!=0) {
        g_cp_h10_install_rc = -6; return -6;
    }
    if (!read_cp_ro(H10_CODE_VA, g_page, A1_H10_LEN) ||
        fnv1a_64(g_page, A1_H10_LEN) != A1_H10_HASH) {
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        g_cp_h10_install_rc = -7; return -7;
    }

    H10Ctrl init_ctrl;
    memset(&init_ctrl, 0, sizeof(init_ctrl));
    init_ctrl.magic = H10_MAGIC;
    if (uipc_write_buf(H10_CTRL_VA, (const u8 *)&init_ctrl, sizeof(init_ctrl)) != 0) {
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        g_cp_h10_install_rc = -8; return -8;
    }

    FtdmfCtrl fd_ctrl;
    memset(&fd_ctrl, 0, sizeof(fd_ctrl));
    fd_ctrl.magic = FTDMF_MAGIC;
    fd_ctrl.enable = __atomic_load_n(&g_ftdmf_enabled, __ATOMIC_ACQUIRE) ? 1u : 0u;
    if (uipc_write_buf(FTDMF_CTRL_VA, (const u8 *)&fd_ctrl, sizeof(fd_ctrl)) != 0) {
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        g_cp_h10_install_rc = -16; return -16;
    }

    u32 res = 99u;
    if (uipc_cas_u32(H10_L2_PTE_VA, H10_L2_PTE_STOCK, H10_L2_PTE_EXEC, &res) != 0 || res != 0u) {
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        g_cp_h10_install_rc = -9; return -9;
    }
    g_cp_h10_l2_flipped = 1u;

    res = 99u;
    if (uipc_cas_u32(H10_SITE_VA, H10_SITE_ORIG_U32, P1S3_SITE_H10_PATCH_U32, &res) != 0 || res != 0u) {
        u32 r2 = 99u;
        (void)uipc_cas_u32(H10_L2_PTE_VA, H10_L2_PTE_EXEC, H10_L2_PTE_STOCK, &r2);
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        g_cp_h10_l2_flipped = 0u;
        g_cp_h10_install_rc = -10; return -10;
    }

    for (u32 i = 0u; i < FTDMF_HOOK_COUNT; ++i) {
        res = 99u;
        if (uipc_cas_u32(fd_sites[i].va, fd_sites[i].orig_u32, fd_sites[i].patch_u32, &res) != 0 || res != 0u) {
            u32 r2 = 99u;
            u32 after=0;
            for (int j = (int)i; j >= 0; --j) {
                (void)uipc_cas_u32(fd_sites[j].va, fd_sites[j].patch_u32, fd_sites[j].orig_u32, &r2);
                if (!read_cp_u32(fd_sites[j].va,&after) || after!=fd_sites[j].orig_u32) {
                    g_cp_h10_install_rc=-30; return -30;
                }
            }
            (void)uipc_cas_u32(H10_SITE_VA, P1S3_SITE_H10_PATCH_U32, H10_SITE_ORIG_U32, &r2);
            if(!read_cp_u32(H10_SITE_VA,&after)||after!=H10_SITE_ORIG_U32){g_cp_h10_install_rc=-31;return -31;}
            sys_sleep_ms(20u);
            (void)uipc_cas_u32(H10_L2_PTE_VA, H10_L2_PTE_EXEC, H10_L2_PTE_STOCK, &r2);
            (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
            g_cp_ftdmf_hooks_mask = 0u;
            g_cp_h10_l2_flipped = 0u;
            g_cp_h10_install_rc = -17 - (i32)i; return g_cp_h10_install_rc;
        }
        g_cp_ftdmf_hooks_mask |= (1u << i);
    }

    g_cp_h10_installed = 1u;
    g_cp_h10_install_rc = 0;
    return 0;
}

static void cp_uninstall_clean(void) {
    (void)read_cp_ro(P1S3_HDR_VA, (u8 *)&g_cp_snap, P1S3_HDR_SIZE);
    h10_read_telem_snap();

    if (g_cp_h10_installed) {
        h10_disarm_cp();
        u32 z_en = 0u;
        (void)uipc_write_buf(FTDMF_CTRL_VA + 4u, (const u8 *)&z_en, 4u);
    }
    if (g_cp_installed_mask) {
        u32 stop=0;
        (void)uipc_write_buf(P1S3_PUB_VA,(const u8 *)&stop,4);
        /* Remain unreadable until the hooks are detached and the page is wiped. */
    }

    /* Detach Full-Time DMF (FD6..FD1) and H10 before H9..H1 and before the 20 ms quiescent drain */
    if (g_cp_h10_installed || g_cp_h10_l2_flipped || g_cp_ftdmf_hooks_mask) {
        CpHookSite fd_sites[FTDMF_HOOK_COUNT];
        get_ftdmf_hook_sites(fd_sites);
        u32 fd_rest = 0u;
        for (int i = (int)FTDMF_HOOK_COUNT - 1; i >= 0; --i) {
            u32 cur = 0u, res = 99u;
            if (read_cp_u32(fd_sites[i].va, &cur)) {
                if (cur == fd_sites[i].patch_u32) {
                    (void)uipc_cas_u32(fd_sites[i].va, fd_sites[i].patch_u32, fd_sites[i].orig_u32, &res);
                    (void)read_cp_u32(fd_sites[i].va, &cur);
                }
                if (cur == fd_sites[i].orig_u32) fd_rest |= (1u << (u32)i);
            }
        }
        g_cp_ftdmf_hooks_restored = fd_rest;
        g_cp_ftdmf_hooks_mask = 0u;

        u32 cur = 0u, res = 99u;
        if (read_cp_u32(H10_SITE_VA, &cur)) {
            if (cur == P1S3_SITE_H10_PATCH_U32) {
                (void)uipc_cas_u32(H10_SITE_VA, P1S3_SITE_H10_PATCH_U32, H10_SITE_ORIG_U32, &res);
                (void)read_cp_u32(H10_SITE_VA, &cur);
            }
            g_cp_h10_hook_restored = (cur == H10_SITE_ORIG_U32) ? 1u : 0u;
        }
    }

    CpHookSite sites[9];
    get_hook_sites(sites);
    u32 restored_mask = 0u;

    for (int i = 8; i >= 0; --i) {
        u32 cur = 0u, res = 99u;
        if (read_cp_u32(sites[i].va, &cur)) {
            if (cur == sites[i].patch_u32) {
                (void)uipc_cas_u32(sites[i].va, sites[i].patch_u32, sites[i].orig_u32, &res);
                (void)read_cp_u32(sites[i].va, &cur);
            }
            if (cur == sites[i].orig_u32) restored_mask |= (1u << (u32)i);
        }
    }
    g_st.cp_hooks_restored_mask = restored_mask;

    sys_sleep_ms(20u);

    /* Restore H10 Page 2 L2 PTE (0x015E004C) and zero Page 2 (0x00113000) */
    if ((g_cp_h10_installed || g_cp_h10_l2_flipped) &&
        g_cp_ftdmf_hooks_restored==FTDMF_HOOK_MASK && g_cp_h10_hook_restored) {
        u32 l2_h10 = 0u, l2_res = 99u;
        if (read_cp_u32(H10_L2_PTE_VA, &l2_h10)) {
            if (l2_h10 == H10_L2_PTE_EXEC) {
                (void)uipc_cas_u32(H10_L2_PTE_VA, H10_L2_PTE_EXEC, H10_L2_PTE_STOCK, &l2_res);
                (void)read_cp_u32(H10_L2_PTE_VA, &l2_h10);
            }
            g_cp_h10_l2_restored = (l2_h10 == H10_L2_PTE_STOCK) ? 1u : 0u;
        }
        (void)uipc_zero_range(H10_CODE_VA, H10_CODE_SIZE);
        u32 h10_nz = 999u;
        (void)count_nonzero_range(H10_CODE_VA, H10_CODE_SIZE, &h10_nz);
        g_cp_h10_code_zero = (h10_nz == 0u) ? 1u : 0u;
        g_cp_h10_installed = 0u;
        g_cp_h10_l2_flipped = 0u;
    }

    u32 l2 = 0u, l2_res = 99u;
    if (read_cp_u32(P1S3_L2_PTE_VA, &l2)) {
        if (l2 == P1S3_L2_PTE_EXEC) {
            (void)uipc_cas_u32(P1S3_L2_PTE_VA, P1S3_L2_PTE_EXEC, P1S3_L2_PTE_STOCK, &l2_res);
            (void)read_cp_u32(P1S3_L2_PTE_VA, &l2);
        }
        g_st.cp_l2_restored = (l2 == P1S3_L2_PTE_STOCK) ? 1u : 0u;
    }

    (void)uipc_zero_range(P1S3_CODE_VA, P1S3_CODE_SIZE);
    (void)uipc_zero_range(P1S3_HDR_VA, P1S3_DATA_SIZE);
    u32 c_nz = 999u, d_nz = 999u;
    (void)count_nonzero_range(P1S3_CODE_VA, P1S3_CODE_SIZE, &c_nz);
    (void)count_nonzero_range(P1S3_HDR_VA, P1S3_DATA_SIZE, &d_nz);
    g_st.cp_code_nz = c_nz;
    g_st.cp_data_nz = d_nz;

    if (restored_mask == 0x1FFu && g_st.cp_l2_restored && c_nz == 0u && d_nz == 0u) {
        g_st.flags |= (1u << 3);
    }
    g_cp_installed_mask = 0u;
    g_cp_l2_flipped = 0u;
}

static int cp_install_six_hooks(void) {
    if (verify_cp_identity_and_stage1() != 0) return -10;
    u32 ping_res = 99u;
    if (uipc_send_v4(0u, 0, 0u, &ping_res) != 0 || ping_res != 7u) return -11;

    CpHookSite sites[9];
    get_hook_sites(sites);

    u32 l2_cur = 0u, c_nz = 99u, d_nz = 99u;
    if (!read_cp_u32(P1S3_L2_PTE_VA, &l2_cur)) return -12;
    if (!count_nonzero_range(P1S3_CODE_VA, P1S3_CODE_SIZE, &c_nz) ||
        !count_nonzero_range(P1S3_HDR_VA, P1S3_DATA_SIZE, &d_nz)) return -13;
    if (l2_cur != P1S3_L2_PTE_STOCK || c_nz != 0u || d_nz != 0u) return -14;

    for (u32 i = 0; i < 9u; ++i) {
        u32 cur = 0u;
        if (!read_cp_u32(sites[i].va, &cur)) return -15;
        if (cur != sites[i].orig_u32) return -16 - (int)i;
    }

    if (P1S3_CP_BIN_LEN == 0u || P1S3_CP_BIN_LEN > P1S3_CODE_SIZE) return -25;
    if (uipc_write_buf(P1S3_CODE_VA, p1s3_cp_bin, P1S3_CP_BIN_LEN) != 0) return -26;
    if (!read_cp_ro(P1S3_CODE_VA, g_page, P1S3_CP_BIN_LEN) ||
        fnv1a_64(g_page, P1S3_CP_BIN_LEN) != P1S3_CP_BIN_FNV64) return -27;

    P1S3Header init_hdr;
    memset(&init_hdr, 0, sizeof(init_hdr));
    init_hdr.magic = P1S3_MAGIC;
    init_hdr.version = P1S3_VERSION;
    init_hdr.diag_ext_magic=0x32445452u;
    if (uipc_write_buf(P1S3_HDR_VA, (const u8 *)&init_hdr, sizeof(init_hdr)) != 0) return -28;
    u8 zprop[2*P1S3_PROP_SIZE];
    memset(zprop, 0, sizeof(zprop));
    put_le32(zprop + P1S3_PROP_SIZE, 2u); /* slot 1 empty proposal with seq_guard=2 */
    u32 init_pub = 3u;                    /* pub = seq_guard(2) | slot(1) -> zero cold-boot D_TORN */
    if (sizeof(P1S3Proposal)!=P1S3_PROP_SIZE ||
        uipc_write_buf(P1S3_PROP_VA,zprop,sizeof(zprop)) ||
        uipc_write_buf(P1S3_PUB_VA,(const u8 *)&init_pub,4u)) return -29;
    g_prop_commit=init_pub;
    g_prop_uncertain=0;
    g_rt_pol.s1_generation=g_rt_pol.retired=0;

    u32 res = 99u;
    if (uipc_cas_u32(P1S3_L2_PTE_VA, P1S3_L2_PTE_STOCK, P1S3_L2_PTE_EXEC, &res) != 0 || res != 0u)
        return -30;
    g_cp_l2_flipped = 1u;

    for (u32 i = 0; i < 9u; ++i) {
        res = 99u;
        if (uipc_cas_u32(sites[i].va, sites[i].orig_u32, sites[i].patch_u32, &res) != 0 || res != 0u) {
            cp_uninstall_clean();
            return -31 - (int)i;
        }
        g_cp_installed_mask |= (1u << i);
    }

    /* Fail-soft install H10 Page 2 (0x00113000) for synchronous native STAPLE re-anchoring */
    (void)cp_install_h10_page2();

    g_st.flags |= 1u;
    return 0;
}

/* Unified Suspend/Wake-safe Page-1 (0x0010B000) + Page-2 H10 (0x00113000) CP installer:
 *   - Case A (DRAM retained across suspend): verifies L2 PTE1 == 0x0010B63E, all 9 hooks patched,
 *     and P1S3_MAGIC at 0x00112000; also verifies/re-ensures H10 Page 2 (0x015E004C == 0x0011363E).
 *   - Case B (Cold boot or NOR cold-reload after power-off): installs fresh Page 1 + Page 2! */
int uai_cp_ensure_installed(void) {
    if (!ubus_dma_is_ready()) return -1;
    CpHookSite sites[9];
    get_hook_sites(sites);
    u32 l2 = 0u, mag = 0u;
    int all_patched = 1;
    if (read_cp_u32(P1S3_L2_PTE_VA, &l2) && l2 == P1S3_L2_PTE_EXEC &&
        read_cp_u32(P1S3_HDR_VA, &mag) && mag == P1S3_MAGIC) {
        for (u32 i = 0u; i < 9u; ++i) {
            u32 cur = 0u;
            if (!read_cp_u32(sites[i].va, &cur) || cur != sites[i].patch_u32) {
                all_patched = 0;
                break;
            }
        }
        if (all_patched) {
            g_cp_l2_flipped = 1u;
            g_cp_installed_mask = 0x1FFu;
            u32 l2_h10 = 0u, h10_site = 0u, h10_mag = 0u, fd_mag = 0u;
            CpHookSite fd_sites[FTDMF_HOOK_COUNT];
            get_ftdmf_hook_sites(fd_sites);
            int fd_ok = (read_cp_u32(FTDMF_CTRL_VA, &fd_mag) && fd_mag == FTDMF_MAGIC) ? 1 : 0;
            for (u32 i = 0u; fd_ok && i < FTDMF_HOOK_COUNT; ++i) {
                u32 cur = 0u;
                if (!read_cp_u32(fd_sites[i].va, &cur) || cur != fd_sites[i].patch_u32) fd_ok = 0;
            }
            if (read_cp_u32(H10_L2_PTE_VA, &l2_h10) && l2_h10 == H10_L2_PTE_EXEC &&
                read_cp_u32(H10_SITE_VA, &h10_site) && h10_site == P1S3_SITE_H10_PATCH_U32 &&
                read_cp_u32(H10_CTRL_VA, &h10_mag) && h10_mag == H10_MAGIC && fd_ok) {
                g_cp_h10_l2_flipped = 1u;
                g_cp_h10_installed = 1u;
                g_cp_ftdmf_hooks_mask = FTDMF_HOOK_MASK;
                ftdmf_sync_to_cp();
            } else {
                (void)cp_install_h10_page2();
            }
            g_st.flags |= 1u;
            return 0;
        }
    }
    g_cp_installed_mask = 0u;
    g_cp_l2_flipped = 0u;
    g_cp_h10_installed = 0u;
    g_cp_h10_l2_flipped = 0u;
    g_cp_ftdmf_hooks_mask = 0u;
    return cp_install_six_hooks();
}

/* Event-driven AP -> CP H10 STAPLE re-anchor publisher:
 *   rt_ok==1: active RT drift re-anchor
 *   rt_ok==2: trk_exec==4 lost-state rescue (D+0x379==1 && D+0x37A==0)
 *   rt_ok==3: post-timeout green-dot revive (D+0x379<=1 && D+0x37A==0, only after RT was active in this S1 press) */
__attribute__((used,noinline)) static int h10_rt_reanchor_step(int rt_ok, u32 prop_flags,
                                const P1S3RtState *rt, u32 cur_seq, u64 cap_tick,
                                const P1AfSelection *sel, u32 l0_w, u32 l0_h) {
    (void)cur_seq;
    int rescue = (rt_ok == 2 || rt_ok == 3) ? rt_ok : 0;
    if (!g_cp_h10_installed || !g_rt_enabled || !rt || !rt->rt_area_mode ||
        !sel || !g_trk.active || !g_trk.trk_id || l0_w != 640u || l0_h != 426u) {
        h10_disarm_cp();
        return 0;
    }
    if (rescue) {
        if (rt->rt_active) {
            h10_disarm_cp();
            return 0;
        }
    } else {
        if (!rt->rt_active || !rt->cp_generation) {
            h10_disarm_cp();
            return 0;
        }
        /* Preserve an in-flight armed H10 request across a single transient inter-frame coast
         * (CP enforces 150 ms freshness, cp_generation, rt_active, and IN_BOX independently). */
        if (!rt_ok) {
            if (g_h10_armed_on_cp && g_trk.miss_streak == 1u &&
                g_trk.score >= 500 && sel->af_score >= 350u &&
                (g_trk.kf_hits >= 2u || g_trk.score >= 650)) {
                return 0;
            }
            h10_disarm_cp();
            return 0;
        }
    }
    if (g_trk.miss_streak || g_trk.score < 500 || sel->af_score < 350u ||
        (g_trk.kf_hits < 2u && g_trk.score < 650)) {
        h10_disarm_cp();
        return 0;
    }

    u32 bx0 = sel->af_x0, by0 = sel->af_y0;
    u32 bx1 = (sel->af_x1 > 640u) ? 640u : sel->af_x1;
    u32 by1 = (sel->af_y1 > 426u) ? 426u : sel->af_y1;
    if (g_trk.l1_w == 320u && g_trk.l1_h == 213u &&
        g_trk.box[2] > g_trk.box[0] && g_trk.box[3] > g_trk.box[1]) {
        u32 tx0 = (u32)g_trk.box[0] * 2u, ty0 = (u32)g_trk.box[1] * 2u;
        u32 tx1 = (u32)g_trk.box[2] * 2u, ty1 = (u32)g_trk.box[3] * 2u;
        if (tx1 > 640u) tx1 = 640u;
        if (ty1 > 426u) ty1 = 426u;
        if (tx0 < bx0) bx0 = tx0;
        if (ty0 < by0) by0 = ty0;
        if (tx1 > bx1) bx1 = tx1;
        if (ty1 > by1) ty1 = ty1;
    }
    if (bx1 <= bx0 + 2u || by1 <= by0 + 2u) {
        h10_disarm_cp();
        return 0;
    }
    /* Small-target IN_BOX hysteresis pad (+/-8 px on axes < 64 px) absorbs STAPLE quantization
     * jitter on tiny distant subjects without changing medium/large target boxes. */
    if ((bx1 - bx0) < 64u) {
        bx0 = (bx0 > 8u) ? (bx0 - 8u) : 0u;
        bx1 = (bx1 + 8u < 640u) ? (bx1 + 8u) : 640u;
    }
    if ((by1 - by0) < 64u) {
        by0 = (by0 > 8u) ? (by0 - 8u) : 0u;
        by1 = (by1 + 8u < 426u) ? (by1 + 8u) : 426u;
    }
    u32 tcx = (sel->af_cx >= 640u) ? 639u : sel->af_cx;
    u32 tcy = (sel->af_cy >= 426u) ? 425u : sel->af_cy;

    u32 nx = rt->raw_x, ny = rt->raw_y;
    if (!rescue && nx >= bx0 && nx <= bx1 && ny >= by0 && ny <= by1) {
        h10_disarm_cp();
        return 0;
    }

    if (!ubus_dma_is_ready()) return 0;
    u32 seq = ++g_h10_req_seq;
    if (!seq) seq = ++g_h10_req_seq;
    H10Ctrl req;
    memset(&req, 0, 48u);
    req.magic          = H10_MAGIC;
    req.flags          = H10_CF_ENABLE |
                         ((prop_flags & P1S3_PF_OVERRIDE_STOCK) ? H10_CF_OVERRIDE_STOCK : 0u) |
                         (rescue ? H10_CF_RESCUE_LOST : 0u) |
                         ((rescue == 3) ? H10_CF_REVIVE_DROPPED : 0u);
    req.req_seq        = seq;
    req.cp_generation  = rescue ? 0u : rt->cp_generation;
    req.req_tick       = cap_tick;
    req.cooldown_ticks = (u32)H10_DEFAULT_COOLDOWN_TICKS;
    req.target_cx      = (u16)tcx;
    req.target_cy      = (u16)tcy;
    req.box_x0         = (u16)bx0;
    req.box_y0         = (u16)by0;
    req.box_x1         = (u16)bx1;
    req.box_y1         = (u16)by1;
    req.ref_w          = 640u;
    req.ref_h          = 426u;
    req.req_seq_commit = seq;
    if (uipc_write_buf(H10_CTRL_VA, (const u8 *)&req, 48u) != 0) return 0;
    g_h10_armed_on_cp = 1u;
    ++g_h10_ap_reqs;
    return 1;
}

void uai_cp_uninstall_clean(void) {
    cp_uninstall_clean();
}


static volatile u32 g_prop_lock = 0u;
static inline void prop_lock(void) {
    while (__atomic_test_and_set(&g_prop_lock, __ATOMIC_ACQUIRE)) {
        __asm__ volatile("yield" ::: "memory");
    }
}
static inline void prop_unlock(void) {
    __atomic_clear(&g_prop_lock, __ATOMIC_RELEASE);
}

__attribute__((used,noinline)) static void send_cp_proposal_ex(u32 flags, u32 moni_seq, u64 cap_tick, u32 class_id,
                                const P1AfSelection *sel, const P1DetResult *det,
                                u16 ref_l1_w, u16 ref_l1_h, u16 ref_l0_w, u16 ref_l0_h,
                                const P1S3RtExt *rt_ext) {
    prop_lock();
    P1S3Proposal p;
    memset(&p, 0, sizeof(p));
    u32 res=99u;
    /* A missing commit ACK is ambiguous. Fence the queue and read back before
       reusing either slot, including when retrying an empty publication. */
    if (g_prop_uncertain) {
        if (uipc_send_v4(0,0,0,&res) || res!=7 || !read_cp_u32(P1S3_PUB_VA,&g_prop_commit)) goto failed;
        g_prop_uncertain=0;
    }
    u32 slot=(g_prop_commit^1u)&1u;
    p.seq_guard=(g_prop_commit&~1u)+2u;
    if (!p.seq_guard) p.seq_guard=2u;
    u32 next=p.seq_guard|slot;
    p.flags        = flags;
    p.moni_seq     = moni_seq;
    p.class_id     = class_id;
    p.capture_tick = cap_tick;
    if (sel) {
        p.af_kind     = sel->af_kind;
        p.af_score    = sel->af_score;
        p.af_cx       = sel->af_cx;
        p.af_cy       = sel->af_cy;
        p.af_x0       = sel->af_x0;
        p.af_y0       = sel->af_y0;
        p.af_x1       = sel->af_x1;
        p.af_y1       = sel->af_y1;
        p.guide_valid = sel->guide_valid;
        p.guide_l1_x  = sel->guide_l1_x;
        p.guide_l1_y  = sel->guide_l1_y;
        /* Enforce exact CP H8/H9 RT box, midpoint, and wire-score invariants when P1S3_PF_RT is asserted! */
        if ((flags & P1S3_PF_RT) != 0u) {
            if (rt_ext && rt_ext->permit == 1u && p.af_score >= 260u && p.af_score < 350u) {
                p.af_score = 350u; /* bound-subject hysteresis hold; untouched CP Page 1 checks af_score>=350 */
            }
            if (p.af_x1 >= 640u) p.af_x1 = 639u;
            if (p.af_y1 >= 426u) p.af_y1 = 425u;
            if (p.af_x0 >= p.af_x1) p.af_x0 = (p.af_x1 >= 2u) ? (u16)(p.af_x1 - 2u) : 0u;
            if (p.af_y0 >= p.af_y1) p.af_y0 = (p.af_y1 >= 2u) ? (u16)(p.af_y1 - 2u) : 0u;
            p.af_cx = (u16)((p.af_x0 + p.af_x1) >> 1);
            p.af_cy = (u16)((p.af_y0 + p.af_y1) >> 1);
        }
    }
    if (sel && !g_cp_snap.rt.rt_area_mode && !(flags&P1S3_PF_RT) && sel->af_kind!=P1S3_TGT_L0_EYE &&
        (int)p.af_x0+4*lead_x>=0 && (int)p.af_x1+4*lead_x<=ref_l0_w &&
        (int)p.af_y0+4*lead_y>=0 && (int)p.af_y1+4*lead_y<=ref_l0_h) {
        p.step_x=lead_x; p.step_y=lead_y;
    }
    p.ref_l1_w = ref_l1_w;
    p.ref_l1_h = ref_l1_h;
    p.ref_l0_w = ref_l0_w;
    p.ref_l0_h = ref_l0_h;
    if (det) {
        p.raw_head_score = det->head_score;
        p.raw_body_score = det->body_score;
        p.body_valid     = (u16)det->body_valid;
        p.body_l1_x      = det->body_x;
        p.body_l1_y      = det->body_y;
        p.l0_eye_valid   = (u16)det->eye_valid;
        p.l0_eye_x       = det->eye_l0_x;
        p.l0_eye_y       = det->eye_l0_y;
    }
    if (rt_ext && rt_ext->permit == 1u) {
        if (rt_diag&4) p.flags|=P1S3_PF_STEADY;
        /* No native-body shortcut. H8 must take the same ROI as H9. */
        if (rt_pair_spatial(&p)) p.flags|=P1S3_PF_PAIR_X;
        p.rt = *rt_ext;
        p.native_id = g_rt_pol.native_id;
    }
    /* Use the existing aligned 32-bit UIPC CAS for the flip, not byte-copy. */
    if (uipc_send_v4(P1S3_PROP_VA+slot*P1S3_PROP_SIZE,(const u8 *)&p,sizeof(p),&res) || res ||
        uipc_cas_u32(P1S3_PUB_VA,g_prop_commit,next,&res) || res) {
failed:
        wide_drop();
        g_prop_uncertain=g_prop_active_on_cp=1;
        g_cur_rt_engaged=0;
        ++g_st.uipc_errs;
        prop_unlock();
        return;
    }
    g_prop_commit=next;
    wide_publish(p.seq_guard,p.flags,moni_seq,cap_tick);
    if (flags != 0u && sel && sel->af_kind != P1S3_TGT_NONE) {
        ++g_st.proposals_sent;
        if ((flags & P1S3_PF_RT) != 0u && rt_ext && rt_ext->permit == 1u) {
            ++g_st.rt_permits_sent;
        }
        g_prop_active_on_cp = 1u;
    } else if (g_prop_active_on_cp) {
        ++g_st.proposals_cleared;
        g_prop_active_on_cp = 0u;
    }
    prop_unlock();
}

#if ENABLE_PTP_TURBO
int uai_turbo_publish_proposal(u32 flags, u32 moni_seq, u64 cap_tick, u32 class_id,
                               u16 af_kind, u16 af_score,
                               u16 x0, u16 y0, u16 x1, u16 y1, u16 cx, u16 cy,
                               u16 ref_l1_w, u16 ref_l1_h, u16 ref_l0_w, u16 ref_l0_h,
                               int8_t step_x, int8_t step_y,
                               u32 rt_gen, u32 rt_native_id, u32 rt_subject, int clear_only) {
    if (!ubus_dma_is_ready()) return 0;
    prop_lock();
    P1S3Proposal p;
    memset(&p, 0, sizeof(p));
    u32 res = 99u;
    if (g_prop_uncertain) {
        if (uipc_send_v4(0u, 0, 0u, &res) || res != 7u || !read_cp_u32(P1S3_PUB_VA, &g_prop_commit)) {
            ++g_st.uipc_errs;
            prop_unlock();
            return 0;
        }
        g_prop_uncertain = 0u;
    }
    u32 slot = (g_prop_commit ^ 1u) & 1u;
    p.seq_guard = (g_prop_commit & ~1u) + 2u;
    if (!p.seq_guard) p.seq_guard = 2u;
    u32 next = p.seq_guard | slot;

    if (!clear_only && flags != 0u) {
        p.flags        = flags;
        p.moni_seq     = moni_seq;
        p.class_id     = class_id;
        p.capture_tick = cap_tick;
        p.af_kind      = af_kind;
        p.af_score     = af_score;
        p.af_cx        = cx;
        p.af_cy        = cy;
        p.af_x0        = x0;
        p.af_y0        = y0;
        p.af_x1        = x1;
        p.af_y1        = y1;
        p.guide_valid  = 1u;
        p.guide_l1_x   = (u16)(cx >> 1);
        p.guide_l1_y   = (u16)(cy >> 1);
        p.ref_l1_w     = ref_l1_w;
        p.ref_l1_h     = ref_l1_h;
        p.ref_l0_w     = ref_l0_w;
        p.ref_l0_h     = ref_l0_h;
        p.step_x       = step_x;
        p.step_y       = step_y;
        if ((flags & P1S3_PF_RT) != 0u && rt_gen != 0u) {
            p.rt.cp_generation = rt_gen;
            p.rt.press         = 1u;
            p.rt.subject       = rt_subject ? rt_subject : 1u;
            p.rt.permit        = 1u;
            p.rt.seal          = P1S3_RT_SEAL;
            p.native_id        = rt_native_id;
        }
    } else {
        p.ref_l1_w = ref_l1_w;
        p.ref_l1_h = ref_l1_h;
        p.ref_l0_w = ref_l0_w;
        p.ref_l0_h = ref_l0_h;
    }

    if (uipc_send_v4(P1S3_PROP_VA + slot * P1S3_PROP_SIZE, (const u8 *)&p, sizeof(p), &res) || res ||
        uipc_cas_u32(P1S3_PUB_VA, g_prop_commit, next, &res) || res) {
        g_prop_uncertain = 1u;
        g_prop_active_on_cp = 1u;
        ++g_st.uipc_errs;
        prop_unlock();
        return 0;
    }
    g_prop_commit = next;
    g_prop_active_on_cp = (!clear_only && flags != 0u) ? 1u : 0u;
    prop_unlock();
    return 1;
}

int uai_turbo_h10_is_armed(void) {
    return g_h10_armed_on_cp ? 1 : 0;
}

/* Thread-safe Turbo bridge entry into CP Page 2 H10 Native STAPLE Re-Anchor / Lost-Rescue:
 *   - When STAPLE is active and already inside the phone AI box: disarms H10 (zero thrashing).
 *   - When STAPLE drifts outside the phone AI box: arms H10 TRAIN (200 ms cooldown on CP).
 *   - When STAPLE is lost / dropped to green dots while S1 RT is held: arms H10 RESCUE/REVIVE! */
int uai_turbo_h10_step(u32 rt_area_mode, u32 rt_active, u32 cp_generation,
                       u16 raw_x, u16 raw_y, u64 cap_tick,
                       u16 cx, u16 cy, u16 x0, u16 y0, u16 x1, u16 y1,
                       u16 ref_w, u16 ref_h, int override_stock,
                       int allow_revive, int disarm_only) {
    prop_lock();
    if (disarm_only || !g_cp_h10_installed || !rt_area_mode ||
        ref_w != 640u || ref_h != 426u || !ubus_dma_is_ready()) {
        h10_disarm_cp();
        prop_unlock();
        return 0;
    }

    int rescue = (!rt_active || !cp_generation) ? 1 : 0;
    u32 bx0 = x0, by0 = y0;
    u32 bx1 = (x1 > 640u) ? 640u : x1;
    u32 by1 = (y1 > 426u) ? 426u : y1;
    if (bx1 <= bx0 + 2u || by1 <= by0 + 2u) {
        h10_disarm_cp();
        prop_unlock();
        return 0;
    }
    /* Match live-proven small-target IN_BOX hysteresis pad (+/-8 px on axes < 64 px) */
    if ((bx1 - bx0) < 64u) {
        bx0 = (bx0 > 8u) ? (bx0 - 8u) : 0u;
        bx1 = (bx1 + 8u < 640u) ? (bx1 + 8u) : 640u;
    }
    if ((by1 - by0) < 64u) {
        by0 = (by0 > 8u) ? (by0 - 8u) : 0u;
        by1 = (by1 + 8u < 426u) ? (by1 + 8u) : 426u;
    }

    /* Event-driven drift gate: suppress H10 while native STAPLE is already inside the confirmed AI box */
    if (!rescue && raw_x >= bx0 && raw_x <= bx1 && raw_y >= by0 && raw_y <= by1) {
        h10_disarm_cp();
        prop_unlock();
        return 0;
    }

    u32 tcx = (cx >= 640u) ? 639u : cx;
    u32 tcy = (cy >= 426u) ? 425u : cy;
    u32 seq = ++g_h10_req_seq;
    if (!seq) seq = ++g_h10_req_seq;

    H10Ctrl req;
    memset(&req, 0, 48u);
    req.magic          = H10_MAGIC;
    req.flags          = H10_CF_ENABLE |
                         (override_stock ? H10_CF_OVERRIDE_STOCK : 0u) |
                         (rescue ? H10_CF_RESCUE_LOST : 0u) |
                         ((rescue && allow_revive) ? H10_CF_REVIVE_DROPPED : 0u);
    req.req_seq        = seq;
    req.cp_generation  = rescue ? 0u : cp_generation;
    req.req_tick       = cap_tick;
    req.cooldown_ticks = (u32)H10_DEFAULT_COOLDOWN_TICKS;
    req.target_cx      = (u16)tcx;
    req.target_cy      = (u16)tcy;
    req.box_x0         = (u16)bx0;
    req.box_y0         = (u16)by0;
    req.box_x1         = (u16)bx1;
    req.box_y1         = (u16)by1;
    req.ref_w          = 640u;
    req.ref_h          = 426u;
    req.req_seq_commit = seq;

    int ok = (uipc_write_buf(H10_CTRL_VA, (const u8 *)&req, 48u) == 0) ? 1 : 0;
    if (ok) {
        g_h10_armed_on_cp = 1u;
        ++g_h10_ap_reqs;
    }
    prop_unlock();
    return ok;
}
#endif

static void send_cp_proposal(u32 flags, u32 moni_seq, u64 cap_tick, u32 class_id,
                             const P1AfSelection *sel, const P1DetResult *det,
                             u16 ref_l1_w, u16 ref_l1_h, u16 ref_l0_w, u16 ref_l0_h) {
    send_cp_proposal_ex(flags, moni_seq, cap_tick, class_id, sel, det,
                        ref_l1_w, ref_l1_h, ref_l0_w, ref_l0_h, 0);
}

/* ==================== Real 64-bit PCIe L0 96x96 UYVY Local Crop DMA ==================== */

static int grab_l0_crop_uyvy(const P1S3HistSlot *cur, u32 center_l0_x, u32 center_l0_y,
                             u8 *out_crop, u32 *out_ox, u32 *out_oy) {
    if (!cur || !out_crop || !ubus_dma_is_ready()) return 0;
    if (cur->l0_phys < 0x100000000ull || (cur->l0_phys & 63ull) != 0ull) return 0;
    u32 lw = cur->l0_w, lh = cur->l0_h, lstride = cur->l0_stride;
    if (lw < P1_L0_CROP_W || lh < P1_L0_CROP_H || lw > 1280u || lh > 960u ||
        lstride < lw || lstride > 2048u || (lstride & 1u) != 0u) return 0;

    i32 ox = (i32)center_l0_x - (i32)(P1_L0_CROP_W / 2u);
    i32 oy = (i32)center_l0_y - (i32)(P1_L0_CROP_H / 2u);
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    if (ox + (i32)P1_L0_CROP_W > (i32)lw) ox = (i32)lw - (i32)P1_L0_CROP_W;
    if (oy + (i32)P1_L0_CROP_H > (i32)lh) oy = (i32)lh - (i32)P1_L0_CROP_H;
    ox &= ~1; /* force even X for exact U Y0 V Y1 phase alignment */

    u32 row_bytes = lstride * 2u;
    u64 strip_phys = cur->l0_phys + (u64)(u32)oy * (u64)row_bytes;
    u64 dma_base = strip_phys & ~63ull;
    u32 lead = (u32)(strip_phys - dma_base);
    u32 strip_bytes = P1_L0_CROP_H * row_bytes;
    u32 aligned_len = (lead + strip_bytes + 63u) & ~63u;
    if (aligned_len > ubus_dmm_size()) return 0;

    u32 col_off = (u32)ox * 2u;
    u32 crop_row_bytes = P1_L0_CROP_W * 2u;
    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    int ok = ubus_dma_l0_crop_rows(dma_base, lead, aligned_len, col_off, row_bytes, crop_row_bytes, P1_L0_CROP_H, out_crop);
    u64 t1 = clock_ns(CLOCK_MONOTONIC);
    if (!ok) {
        ++g_st.dma_errs;
        return 0;
    }
    g_st.l0_dma_us_last = (u32)((t1 - t0) / 1000ull);
    if (out_ox) *out_ox = (u32)ox;
    if (out_oy) *out_oy = (u32)oy;
    ++g_st.l0_crops_grabbed;
    return 1;
}

/* ==================== Real 64-bit PCIe L0 2x Virtual Teleconverter Band DMA ==================== */
/* Streams crop_h (213 Still / 180 Movie) contiguous rows of L0 (640x426/360) into dst using <=2 aligned
 * PCIe DMA reads inside the existing live-proven 262,144 B DMM buffer (zero extra DMM allocation!). */
static int grab_l0_tele_band(const P1S3HistSlot *cur, u32 oy, u32 crop_h,
                             u8 *dst, u32 dst_cap, u32 *out_band_bytes, u32 *out_l0_stride) {
    u32 dsz = ubus_dmm_size();
    if (!cur || !dst || !ubus_dma_is_ready() || dsz < 4096u) return 0;
    if (cur->l0_phys < 0x100000000ull || (cur->l0_phys & 63ull) != 0ull) return 0;
    u32 lw = cur->l0_w, lh = cur->l0_h, lstride = cur->l0_stride;
    if (lw < 640u || lw > 1024u || (crop_h != 213u && crop_h != 180u) ||
        oy + crop_h > lh || lstride < lw || lstride > 1024u || (lstride & 1u) != 0u) return 0;

    u32 row_bytes = lstride * 2u;
    u32 total_bytes = crop_h * row_bytes;
    if (total_bytes > dst_cap) return 0;
    u32 max_rows = (dsz - 128u) / row_bytes;
    if (max_rows == 0u) return 0;

    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    u32 done_rows = 0u;
    while (done_rows < crop_h) {
        u32 chunk_rows = crop_h - done_rows;
        if (chunk_rows > max_rows) chunk_rows = max_rows;
        u64 chunk_phys = cur->l0_phys + (u64)(oy + done_rows) * (u64)row_bytes;
        u64 dma_base = chunk_phys & ~63ull;
        u32 lead = (u32)(chunk_phys - dma_base);
        u32 chunk_bytes = chunk_rows * row_bytes;
        u32 aligned_len = (lead + chunk_bytes + 63u) & ~63u;
        if (aligned_len > dsz) return 0;
        if (!ubus_dma_phys_to_buf_off(dma_base, lead, dst + done_rows * row_bytes, chunk_bytes, aligned_len)) {
            ++g_st.dma_errs;
            return 0;
        }
        done_rows += chunk_rows;
    }
    u64 t1 = clock_ns(CLOCK_MONOTONIC);
    g_st.l0_dma_us_last = (u32)((t1 - t0) / 1000ull);
    if (out_band_bytes) *out_band_bytes = total_bytes;
    if (out_l0_stride)  *out_l0_stride  = lstride;
    ++g_st.l0_crops_grabbed;
    return 1;
}

/* ==================== Live appFw.so Property & InfraInput Accessors ==================== */

static u32 rd_prop_u32_idx(u32 rva, u32 idx) {
    if (!g_appfw_base) return 0xFFFFFFFFu;
    prop_getter_fn fn = (prop_getter_fn)(g_appfw_base + rva);
    const u32 *p = (const u32 *)fn();
    return p ? p[idx] : 0xFFFFFFFFu;
}

static u32 rd_prop_u32(u32 rva) { return rd_prop_u32_idx(rva, 0u); }

static int read_af_on_logical(void) {
    if (!g_appfw_base) return 0;
    return (rd_prop_u32(PROP_AF_TRIG_AF_ON_RVA)        == 1u ||
            rd_prop_u32(PROP_AF_TRIG_PARENT_AF_ON_RVA) == 1u ||
            rd_prop_u32(PROP_AF_TRIG_USER_AF_RVA)      == 1u ||
            rd_prop_u32(PROP_AF_TRIG_EYE_PRIO_RVA)     == 1u ||
            rd_prop_u32(PROP_TRACK_PLUS_AF_ON_RVA)     == 1u ||
            rd_prop_u32(PROP_TRACK_PLUS_AF_ON_CTR_RVA) == 1u) ? 1 : 0;
}

static u32 read_cam_orient(void) {
    if (g_test_force_orient >= 0) return (u32)g_test_force_orient & 3u;
    if (!g_appfw_base) return 0u;
    u32 v = rd_prop_u32(PROP_DISP_ORIENT_RVA);
    return (v <= 3u) ? v : 0u;
}

static int resolve_infra_keys(void) {
    g_key_cache = 0;
    g_key_count = 0u;
    g_idx_s1 = g_idx_s2 = -1;
    for (int i = 0; i < 4; ++i) g_idx_c[i] = -1;
    if (!g_libobj_base) return -1;
    u64 inst = load_le64((const void *)(g_libobj_base + LIBOBJ_INFRA_SINGLETON_RVA));
    if (!inst) return -2;
    const u8 *tbl = (const u8 *)load_le64((const void *)(inst + 0x20u));
    u32 cnt = load_le32((const void *)(inst + 0x2cu));
    const volatile u8 *cache = (const volatile u8 *)load_le64((const void *)(inst + 0x38u));
    if (!tbl || !cache || cnt == 0u || cnt > 2048u) return -3;
    g_key_cache = cache;
    g_key_count = cnt;
    for (u32 i = 0; i < cnt; ++i) {
        u32 code = load_le32(tbl + (u64)i * 0x30u + 8u);
        if (code == KEY_CODE_S1 && g_idx_s1 < 0) g_idx_s1 = (i32)i;
        else if (code == KEY_CODE_S2 && g_idx_s2 < 0) g_idx_s2 = (i32)i;
        else if (code == KEY_CODE_C1 && g_idx_c[0] < 0) g_idx_c[0] = (i32)i;
        else if (code == KEY_CODE_C2 && g_idx_c[1] < 0) g_idx_c[1] = (i32)i;
        else if (code == KEY_CODE_C3 && g_idx_c[2] < 0) g_idx_c[2] = (i32)i;
        else if (code == KEY_CODE_C4 && g_idx_c[3] < 0) g_idx_c[3] = (i32)i;
    }
    return 0;
}

static int read_key_idx(i32 idx) {
    if (!g_key_cache || idx < 0 || (u32)idx >= g_key_count) return 0;
    u32 st = load_le32((const void *)(g_key_cache + (u64)idx * 0x2cu + 8u));
    return (st == 1u) ? 1 : 0;
}

/* Conflict-free C-key reader: prioritizes unassigned C3 (Not Set == 0x506), then C1/C2/C4 */
static int read_unassigned_c_key(void) {
    static const u32 order[4] = { 2u, 0u, 1u, 3u }; /* C3 first! */
    static const u32 rvas[4]  = {
        PROP_C1_ASSIGN_RVA, PROP_C2_ASSIGN_RVA, PROP_C3_ASSIGN_RVA, PROP_C4_ASSIGN_RVA
    };
    for (u32 k = 0; k < 4u; ++k) {
        u32 idx = order[k];
        if (g_idx_c[idx] >= 0 && rd_prop_u32(rvas[idx]) == AP_C3_NOT_SET_VAL) {
            return read_key_idx(g_idx_c[idx]);
        }
    }
    return 0;
}

/* ==================== Unified HUD Publish Adapter (delegates to unified_bus.c) ==================== */
static u32 menu_mode_to_p1_class(u32 m) {
    switch (m) {
    case MENU_BIRD:   return P1S3_CLS_BIRD;
    case MENU_HUMAN:  return P1S3_CLS_HUMAN;
    case MENU_ANIMAL: return P1S3_CLS_ANIMAL;
    case MENU_INSECT: return P1S3_CLS_INSECT;
    case MENU_PLANE:  return P1S3_CLS_PLANE;
    case MENU_CAR:    return P1S3_CLS_CAR;
    case MENU_TRAIN:  return P1S3_CLS_TRAIN;
    default:          return P1S3_CLS_NONE;
    }
}

static void hud_publish_target_ex(u32 mode, u32 l1_w, u32 l1_h,
                                  u32 head_on, const u16 head_box[4],
                                  u32 body_on, const u16 body_box[4],
                                  u32 eye_on, const u16 eye_box[4],
                                  u32 aux_on, const u16 aux_box[4]) {
    UnifiedHudAiOverlay ov;
    memset(&ov, 0, sizeof(ov));
    ov.source_seq = g_cp_snap.latest.seq;
    ov.cam_rot    = g_cam_orient;
    ov.mode    = mode;
    ov.l1_w    = l1_w;
    ov.l1_h    = l1_h;
    ov.head_on = head_on;
    ov.body_on = body_on;
    ov.eye_on  = eye_on;
    ov.aux_on  = aux_on;
    for (int i = 0; i < 4; ++i) {
        ov.head_box[i] = head_box ? head_box[i] : 0u;
        ov.body_box[i] = body_box ? body_box[i] : 0u;
        ov.eye_box[i]  = eye_box  ? eye_box[i]  : 0u;
        ov.aux_box[i]  = aux_box  ? aux_box[i]  : 0u;
    }
    u32 dfmt = p1_det_get_fmt();
    ov.box_is_primary = (dfmt == P1_DET_FMT_A1SPEC6 || dfmt == P1_DET_FMT_A1SPEC6_ALL ||
                         dfmt == P1_DET_FMT_A1YOLO2_192 || dfmt == P1_DET_FMT_A1YOLO1) ? 1u : 0u;
    ov.wide_until_ns=wide.until;
    ov.af_in_focus = g_cur_af_in_focus && wide.until && wide.subject==g_trk.trk_id &&
        !g_cp_snap.rt.rt_area_mode && !g_prop_uncertain && g_prop_active_on_cp;
    ov.fast_on        = g_fast_mode;
    ov.rt_observed_ns = g_last_detect_ns;
    if (g_native_ui) {
        /* Native RT owns all geometry and focus colour, even before association.
         * Cyan indicates an AP permit, never AF confirmation. */
        ov.rt_recognized = g_cur_rt_engaged && g_rt_enabled && !g_prop_uncertain &&
            g_cp_snap.rt.rt_active && g_rt_pol.hits >= 2 &&
            g_rt_pol.gen == g_cp_snap.rt.cp_generation &&
            g_rt_pol.native_id == g_cp_snap.rt.rt_stock_id &&
            g_rt_pol.subject == g_trk.trk_id && g_trk.active &&
            g_rt_pol.last_seq == g_cp_snap.latest.seq && (body_on || head_on || eye_on);
        ov.body_on = ov.head_on = ov.eye_on = ov.aux_on = ov.af_in_focus = 0;
        if (mode != UHUD_MODE_HIDDEN && mode != HUD_MODE_EYE_LOCKED) ov.mode = UHUD_MODE_ARMED;
    }
    ov.face_prio_warn = (g_st.prop_face_prio != 0u && g_st.prop_face_prio != 0xFFFFFFFFu) ? 1u : 0u;
    uhud_publish_ai(&ov, g_test_mode);
}

static void hud_publish_target(u32 mode, u32 l1_w, u32 l1_h,
                               u32 head_on, const u16 head_box[4],
                               u32 body_on, const u16 body_box[4],
                               u32 eye_on, const u16 eye_box[4]) {
    hud_publish_target_ex(mode, l1_w, l1_h, head_on, head_box, body_on, body_box, eye_on, eye_box, 0u, 0);
}

/* ==================== 7-Class + Stage-2 Eye Refiner Loader & Hot-Swap ==================== */

static int fsys_drive_mounted(const char *path) {
    if (!path || path[0] < 'A' || path[0] > 'Z' || path[1] != ':') return 0;
    fsys_get_mount_drives_fn fn_mask = (fsys_get_mount_drives_fn)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
    if (!fn_mask) return 0;
    return ((fn_mask() & (1u << (u32)(path[0] - 'A'))) != 0u) ? 1 : 0;
}

static int probe_file_fsys(const char *path) {
    if (!fsys_drive_mounted(path)) return 0;
    fsys_open_fn  fo = (fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fsys_close_fn fc = (fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!fo || !fc) return 0;
    void *fh = (void *)0;
    if (fo(path, &fh, FSYS_READ_FLAG) != 0 || !fh) return 0;
    (void)fc(fh);
    return 1;
}

static int load_file_fsys(const char *path, u8 *dst, u32 max_len, u32 *out_len) {
    if (!fsys_drive_mounted(path)) return -1;
    fsys_open_fn  fo = (fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fsys_read_fn  fr = (fsys_read_fn)dlsym(RTLD_DEFAULT, "Fsys_Read");
    fsys_close_fn fc = (fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!fo || !fr || !fc) return -1;
    void *fh = (void *)0;
    if (fo(path, &fh, FSYS_READ_FLAG) != 0 || !fh) return -2;
    u32 total = 0u;
    while (total < max_len) {
        u32 req = max_len - total;
        if (req > 65536u) req = 65536u;
        i32 n = fr(fh, dst + total, (i32)req);
        if (n < 0) { (void)fc(fh); return -3; }
        if (n == 0) break;
        total += (u32)n;
    }
    (void)fc(fh);
    if (total < 128u) return -4;
    *out_len = total;
    return 0;
}

static int load_yolo_chunks_tmp(u8 *dst, u32 max_len, u32 *out_len) {
    static const char *const paths[11] = {
        "/tmp_wbshd/a1-p1-y11-p00.bin", "/tmp_wbshd/a1-p1-y11-p01.bin",
        "/tmp_wbshd/a1-p1-y11-p02.bin", "/tmp_wbshd/a1-p1-y11-p03.bin",
        "/tmp_wbshd/a1-p1-y11-p04.bin", "/tmp_wbshd/a1-p1-y11-p05.bin",
        "/tmp_wbshd/a1-p1-y11-p06.bin", "/tmp_wbshd/a1-p1-y11-p07.bin",
        "/tmp_wbshd/a1-p1-y11-p08.bin", "/tmp_wbshd/a1-p1-y11-p09.bin",
        "/tmp_wbshd/a1-p1-y11-p10.bin",
    };
    u32 total = 0u;
    for (u32 i = 0; i < 11u; ++i) {
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)paths[i], O_RDONLY, 0, 0, 0);
        if (fd < 0) return -10 - (int)i;
        for (;;) {
            u32 avail = max_len - total;
            if (avail == 0u) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -20; }
            u32 req = (avail > 65536u) ? 65536u : avail;
            i64 n = sc6(SYS_read, fd, (i64)(dst + total), (i64)req, 0, 0, 0);
            if (n < 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -21; }
            if (n == 0) break;
            total += (u32)n;
        }
        (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    }
    *out_len = total;
    return 0;
}

static int load_chunks_tmp(u8 *dst, u32 max_len, u32 *out_len) {
    static const char *const paths[5] = {
        "/tmp_wbshd/a1-p1-mod-p0.bin", "/tmp_wbshd/a1-p1-mod-p1.bin",
        "/tmp_wbshd/a1-p1-mod-p2.bin", "/tmp_wbshd/a1-p1-mod-p3.bin",
        "/tmp_wbshd/a1-p1-mod-p4.bin",
    };
    u32 total = 0u;
    for (u32 i = 0; i < 5u; ++i) {
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)paths[i], O_RDONLY, 0, 0, 0);
        if (fd < 0) return -10 - (int)i;
        for (;;) {
            u32 avail = max_len - total;
            if (avail == 0u) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -20; }
            u32 req = (avail > 65536u) ? 65536u : avail;
            i64 n = sc6(SYS_read, fd, (i64)(dst + total), (i64)req, 0, 0, 0);
            if (n < 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -21; }
            if (n == 0) break;
            total += (u32)n;
        }
        (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    }
    *out_len = total;
    return 0;
}

static int load_spec_chunks_tmp(u8 *dst, u32 max_len, u32 *out_len) {
    static const char *const paths[10] = {
        "/tmp_wbshd/a1-p1-spec-p00.bin", "/tmp_wbshd/a1-p1-spec-p01.bin",
        "/tmp_wbshd/a1-p1-spec-p02.bin", "/tmp_wbshd/a1-p1-spec-p03.bin",
        "/tmp_wbshd/a1-p1-spec-p04.bin", "/tmp_wbshd/a1-p1-spec-p05.bin",
        "/tmp_wbshd/a1-p1-spec-p06.bin", "/tmp_wbshd/a1-p1-spec-p07.bin",
        "/tmp_wbshd/a1-p1-spec-p08.bin", "/tmp_wbshd/a1-p1-spec-p09.bin",
    };
    u32 total = 0u;
    for (u32 i = 0; i < 10u; ++i) {
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)paths[i], O_RDONLY, 0, 0, 0);
        if (fd < 0) return -10 - (int)i;
        for (;;) {
            u32 avail = max_len - total;
            if (avail == 0u) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -20; }
            u32 req = (avail > 65536u) ? 65536u : avail;
            i64 n = sc6(SYS_read, fd, (i64)(dst + total), (i64)req, 0, 0, 0);
            if (n < 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -21; }
            if (n == 0) break;
            total += (u32)n;
        }
        (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    }
    *out_len = total;
    return 0;
}

static int load_fast_all_chunks_tmp(u8 *dst, u32 max_len, u32 *out_len) {
    static const char *const paths[5] = {
        "/tmp_wbshd/a1-p1-f160-p00.bin", "/tmp_wbshd/a1-p1-f160-p01.bin",
        "/tmp_wbshd/a1-p1-f160-p02.bin", "/tmp_wbshd/a1-p1-f160-p03.bin",
        "/tmp_wbshd/a1-p1-f160-p04.bin",
    };
    u32 total = 0u;
    for (u32 i = 0; i < 5u; ++i) {
        i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)paths[i], O_RDONLY, 0, 0, 0);
        if (fd < 0) return -10 - (int)i;
        for (;;) {
            u32 avail = max_len - total;
            if (avail == 0u) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -20; }
            u32 req = (avail > 65536u) ? 65536u : avail;
            i64 n = sc6(SYS_read, fd, (i64)(dst + total), (i64)req, 0, 0, 0);
            if (n < 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return -21; }
            if (n == 0) break;
            total += (u32)n;
        }
        (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    }
    *out_len = total;
    return 0;
}

static const char *class_fast160_suffix_dir(u32 cls, int alt_dir) {
    if (!alt_dir) {
        switch (cls) {
        case P1S3_CLS_NONE:   return ":/A1MODELS_160/ALL_160.BIN";
        case P1S3_CLS_BIRD:   return ":/A1MODELS_160/BIRD_160.BIN";
        case P1S3_CLS_ANIMAL: return ":/A1MODELS_160/ANIMAL_160.BIN";
        case P1S3_CLS_INSECT: return ":/A1MODELS_160/INSECT_160.BIN";
        case P1S3_CLS_PLANE:  return ":/A1MODELS_160/PLANE_160.BIN";
        case P1S3_CLS_CAR:    return ":/A1MODELS_160/CAR_160.BIN";
        case P1S3_CLS_HUMAN:  return ":/A1MODELS_160/HUMAN_160.BIN";
        default:              return 0;
        }
    }
    switch (cls) {
    case P1S3_CLS_NONE:   return ":/A1MODELS/ALL_160.BIN";
    case P1S3_CLS_BIRD:   return ":/A1MODELS/BIRD_160.BIN";
    case P1S3_CLS_ANIMAL: return ":/A1MODELS/ANIMAL_160.BIN";
    case P1S3_CLS_INSECT: return ":/A1MODELS/INSECT_160.BIN";
    case P1S3_CLS_PLANE:  return ":/A1MODELS/PLANE_160.BIN";
    case P1S3_CLS_CAR:    return ":/A1MODELS/CAR_160.BIN";
    case P1S3_CLS_HUMAN:  return ":/A1MODELS/HUMAN_160.BIN";
    default:              return 0;
    }
}

static const char *class_v6_suffix(u32 cls) {
    switch (cls) {
    case P1S3_CLS_BIRD:   return ":/A1MODELS/BIRD_V6.BIN";
    case P1S3_CLS_ANIMAL: return ":/A1MODELS/ANIMAL_V6.BIN";
    case P1S3_CLS_INSECT: return ":/A1MODELS/INSECT_V6.BIN";
    case P1S3_CLS_PLANE:  return ":/A1MODELS/PLANE_V6.BIN";
    case P1S3_CLS_CAR:    return ":/A1MODELS/CAR_V6.BIN";
    case P1S3_CLS_TRAIN:  return ":/A1MODELS/TRAIN_V6.BIN";
    case P1S3_CLS_HUMAN:  return ":/A1MODELS/HUMAN_V6.BIN";
    default:              return 0;
    }
}

static const char *class_v6_l0_suffix(u32 cls) {
    switch (cls) {
    case P1S3_CLS_BIRD:   return ":/A1MODELS/BIRD_L0_V6.BIN";
    case P1S3_CLS_ANIMAL: return ":/A1MODELS/ANIMAL_L0_V6.BIN";
    case P1S3_CLS_INSECT: return ":/A1MODELS/INSECT_L0_V6.BIN";
    case P1S3_CLS_PLANE:  return ":/A1MODELS/PLANE_L0_V6.BIN";
    case P1S3_CLS_CAR:    return ":/A1MODELS/CAR_L0_V6.BIN";
    case P1S3_CLS_TRAIN:  return ":/A1MODELS/TRAIN_L0_V6.BIN";
    case P1S3_CLS_HUMAN:  return ":/A1MODELS/HUMAN_L0_V6.BIN";
    default:              return 0;
    }
}

static const char *class_v2_suffix(u32 cls) {
    switch (cls) {
    case P1S3_CLS_BIRD:   return ":/A1MODELS/BIRD_V2.BIN";
    case P1S3_CLS_ANIMAL: return ":/A1MODELS/ANIMAL_V2.BIN";
    case P1S3_CLS_INSECT: return ":/A1MODELS/INSECT_V2.BIN";
    case P1S3_CLS_PLANE:  return ":/A1MODELS/PLANE_V2.BIN";
    case P1S3_CLS_CAR:    return ":/A1MODELS/CAR_V2.BIN";
    case P1S3_CLS_TRAIN:  return ":/A1MODELS/TRAIN_V2.BIN";
    case P1S3_CLS_HUMAN:  return ":/A1MODELS/HUMAN_V2.BIN";
    default:              return 0;
    }
}

static const char *class_eye_suffix(u32 cls) {
    switch (cls) {
    case P1S3_CLS_BIRD:   return ":/A1MODELS/EYE_BIRD_V2.BIN";
    case P1S3_CLS_ANIMAL: return ":/A1MODELS/EYE_ANIMAL_V2.BIN";
    case P1S3_CLS_HUMAN:  return ":/A1MODELS/EYE_HUMAN_V2.BIN";
    default:              return 0;
    }
}

static void build_drive_path(char out[40], u8 drv, const char *suffix) {
    out[0] = (char)drv;
    u32 i = 0u;
    while (suffix[i] && i + 2u < 40u) {
        out[1u + i] = suffix[i];
        ++i;
    }
    out[1u + i] = '\0';
}

static u32 collect_fsys_drives(u8 out[26]) {
    fsys_get_mount_drives_fn fn_mask = (fsys_get_mount_drives_fn)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
    if (!fn_mask) return 0u;
    u32 mask = fn_mask();
    if (mask == 0u) return 0u;
    u32 cnt = 0u;
    /* Prioritize cached drive letter first, then B, A, and all other mounted letters C..Z */
    u32 seen = 0u;
    if (g_card_drive_letter >= 'A' && g_card_drive_letter <= 'Z') {
        u32 bit = 1u << (u32)(g_card_drive_letter - 'A');
        if (mask & bit) { out[cnt++] = g_card_drive_letter; seen |= bit; }
    }
    static const u8 pref[2] = { 'B', 'A' };
    for (u32 i = 0; i < 2u; ++i) {
        u32 bit = 1u << (u32)(pref[i] - 'A');
        if ((mask & bit) && !(seen & bit)) { out[cnt++] = pref[i]; seen |= bit; }
    }
    for (u32 b = 0; b < 26u; ++b) {
        u32 bit = 1u << b;
        if ((mask & bit) && !(seen & bit)) { out[cnt++] = (u8)('A' + b); seen |= bit; }
    }
    return cnt;
}

static int probe_any_drive_suffix(const char *suffix, u8 *out_drv) {
    if (!suffix) return 0;
    u8 drvs[26];
    u32 n = collect_fsys_drives(drvs);
    char path[40];
    for (u32 i = 0; i < n; ++i) {
        build_drive_path(path, drvs[i], suffix);
        if (probe_file_fsys(path)) {
            if (out_drv) *out_drv = drvs[i];
            return 1;
        }
    }
    return 0;
}

static int load_any_drive_suffix(const char *suffix, u8 *dst, u32 max_len, u32 *out_len, u8 *out_drv) {
    if (!suffix) return -1;
    u8 drvs[26];
    u32 n = collect_fsys_drives(drvs);
    char path[40];
    for (u32 i = 0; i < n; ++i) {
        build_drive_path(path, drvs[i], suffix);
        if (load_file_fsys(path, dst, max_len, out_len) == 0) {
            g_card_drive_letter = drvs[i];
            if (out_drv) *out_drv = drvs[i];
            return 0;
        }
    }
    return -2;
}

static void probe_available_classes(void) {
    u32 mask = 0u;
    u32 smask = 0u;
    u32 fmask = 0u;
    u8 drv = 0u;

    /* 1. Resident ALL 6-class YOLO11n or card A1YOLO2.BIN */
    if (g_all_loaded ||
        probe_any_drive_suffix(":/A1MODELS/A1YOLO2.BIN", &drv) ||
        probe_any_drive_suffix(":/A1MODELS/SELECTED.BIN", &drv)) {
        if (drv) g_card_drive_letter = drv;
        mask |= P1_YOLO2_AVAIL_MASK;
    }

    /* 1b. Fast 160x96 mode removed (7.807): skip probing A1MODELS_160/*_160.BIN on card! */
    fmask = 0u;

    /* 2. Track B-v6 A1SPEC6 Specialists (*_V6.BIN on card A1MODELS/ or already resident!) */
    if (!g_spec_loaded_fast && g_spec_loaded_cls >= 1u && g_spec_loaded_cls <= 7u) {
        smask |= (1u << g_spec_loaded_cls);
        mask  |= (1u << g_spec_loaded_cls);
    }
    for (u32 c = 1u; c <= 7u; ++c) {
        drv = 0u;
        if (probe_any_drive_suffix(class_v6_suffix(c), &drv)) {
            g_card_drive_letter = drv;
            smask |= (1u << c);
            mask  |= (1u << c);
        }
    }

    /* 3. Legacy A1MOD2 / BIRD_V1 fallback discovery */
    if (mask == 0u || (!g_all_loaded && !g_fast_all_loaded && smask == 0u && fmask == 0u)) {
        for (u32 c = 1u; c <= 7u; ++c) {
            drv = 0u;
            if (probe_any_drive_suffix(class_v2_suffix(c), &drv)) {
                g_card_drive_letter = drv;
                mask |= (1u << c);
            }
        }
        if ((mask & (1u << P1S3_CLS_BIRD)) == 0u) {
            drv = 0u;
            if (probe_any_drive_suffix(":/A1MODELS/BIRD_V1.BIN", &drv)) {
                g_card_drive_letter = drv;
                mask |= (1u << P1S3_CLS_BIRD);
            }
        }
    }
    if (g_loaded_model_class >= 1u && g_loaded_model_class <= 7u) {
        mask |= (1u << g_loaded_model_class);
    }
    g_fast_avail_mask     = fmask;
    g_st.fast_avail_mask  = fmask;
    g_spec_avail_mask     = smask;
    g_st.spec_avail_mask  = smask;
    g_avail_class_mask    = mask;
    g_st.avail_class_mask = mask;
}

#include "local_lock.h"
static void try_load_stage2_for_class(u32 cls) {
    p1_det_clear_stage2();
    g_st.refiner_loaded = 0u;
    u32 fmt = p1_det_get_fmt();
    if (fmt == P1_DET_FMT_A1YOLO2_192 || fmt == P1_DET_FMT_A1YOLO1) return;

    if (fmt == P1_DET_FMT_A1SPEC6) {
        if (g_spec_local_loaded && g_spec_loaded_cls == cls && g_spec_local_len >= 256u) {
            if (p1_det_init_stage2(g_spec_local_buf, g_spec_local_len) == 0 &&
                p1_det_stage2_class() == cls) {
                g_st.refiner_loaded = 1u;
                return;
            }
            p1_det_clear_stage2();
        }
        const char *lsuf = class_v6_l0_suffix(cls);
        u32 rlen = 0u;
        u8 drv = 0u;
        int got = 0;
        if (lsuf && load_any_drive_suffix(lsuf, g_spec_local_buf, sizeof(g_spec_local_buf), &rlen, &drv) == 0) {
            got = 1;
        } else if (read_posix_file("/tmp_wbshd/a1-p1-spec-l0.bin", g_spec_local_buf, sizeof(g_spec_local_buf), &rlen) == 0) {
            got = 1;
        }
        if (got && p1_det_init_stage2(g_spec_local_buf, rlen) == 0) {
            if (p1_det_stage2_class() == cls) {
                g_spec_local_len    = rlen;
                g_spec_local_loaded = 1u;
                g_st.refiner_loaded = 1u;
            } else {
                p1_det_clear_stage2();
            }
        }
        return;
    }

    const char *esuf = class_eye_suffix(cls);
    u32 rlen = 0u;
    u8 drv = 0u;
    int got = 0;
    if (esuf && load_any_drive_suffix(esuf, g_refiner_buf, sizeof(g_refiner_buf), &rlen, &drv) == 0) {
        got = 1;
    } else if (read_posix_file("/tmp_wbshd/a1-p1-eye.bin", g_refiner_buf, sizeof(g_refiner_buf), &rlen) == 0) {
        got = 1;
    }
    if (got && p1_det_init_stage2(g_refiner_buf, rlen) == 0) {
        if (p1_det_stage2_class() == cls) {
            g_st.refiner_loaded = 1u;
        } else {
            p1_det_clear_stage2();
        }
    }
}

#include "mailbox.h"
static void wait_async_idle(void) {
    while (__atomic_load_n(&g_async_state, __ATOMIC_ACQUIRE) == 1u) {
        sys_sleep_ms(1u);
    }
    __atomic_store_n(&g_async_state, 0u, __ATOMIC_RELEASE);
}

/* Soft clear (drops lost tracker WITHOUT bumping g_track_epoch -> fixes 7.548 bug where
 * a single-frame tracker hiccup discarded in-flight 200 ms YOLO keyframes!) */
static void tracker_clear_soft(void) {
    if (hold.id) hold.gap=1;
    if (g_trk.active) {
        ++g_st.trk_soft_clears;
        g_tele_dispatch_cnt=0; /* first search after loss must cover the whole field */
    }
    memset(&g_trk, 0, sizeof(g_trk));
    g_spec_local_burst_cnt = 0u;
}

/* Full epoch reset (ONLY on genuine context switches: mode/class switch, C3 menu, AI OFF, eye/track yield) */
static u64 stock_since,stock_obs;
static u32 stock_id,stock_epoch;
static void tracker_reset(void) {
    memset(&hold,0,sizeof(hold));
    mb.pending=0;
    stock_since=0;
    wide_drop();
    memset(&g_trk, 0, sizeof(g_trk));
    g_tele_dispatch_cnt = 0u; /* always start a fresh mode/context with a full-frame L1 overview scan! */
    last_key_tele=0;
    g_spec_local_burst_cnt = 0u;
    ++g_track_epoch;
    if (g_track_epoch == 0u) g_track_epoch = 1u;
}

static int activate_resident_all(u32 cls) {
    if (!g_all_loaded || g_all_len < 256u) return -1;
    u32 fmt = 0u, dummy_cls = P1S3_CLS_NONE;
    int rc = p1_det_init_stage1(g_model_buf, g_all_len, &fmt, &dummy_cls);
    g_st.a1_check_rc = rc;
    if (rc != 0 || fmt != P1_DET_FMT_A1YOLO2_192) return -4;
    g_active_model_ptr   = g_model_buf;
    g_st.model_source    = g_all_src;
    g_st.model_bytes     = g_all_len;
    g_st.model_format    = P1_DET_FMT_A1YOLO2_192;
    g_loaded_model_class = (cls >= 1u && cls <= 7u && (P1_YOLO2_AVAIL_MASK & (1u << cls))) ? cls : P1S3_CLS_BIRD;
    g_loaded_model_len   = g_all_len;
    g_st.active_class_id = g_loaded_model_class;
    p1_det_clear_stage2();
    g_st.refiner_loaded  = 0u;
    g_st.flags          |= (1u << 7);
    return 0;
}

static int activate_resident_fast_all(u32 cls) {
    if (!g_fast_all_loaded || g_fast_all_len < 256u) return -1;
    u32 fmt = 0u, dummy_cls = P1S3_CLS_NONE;
    int rc = p1_det_init_stage1(g_fast_all_buf, g_fast_all_len, &fmt, &dummy_cls);
    g_st.a1_check_rc = rc;
    if (rc != 0 || fmt != P1_DET_FMT_A1SPEC6_ALL) return -4;
    g_active_model_ptr   = g_fast_all_buf;
    g_st.model_source    = g_fast_all_src;
    g_st.model_bytes     = g_fast_all_len;
    g_st.model_format    = P1_DET_FMT_A1SPEC6_ALL;
    g_loaded_model_class = (cls >= 1u && cls <= 7u && (P1_ALL160_AVAIL_MASK & (1u << cls))) ? cls : P1S3_CLS_NONE;
    g_loaded_model_len   = g_fast_all_len;
    g_st.active_class_id = (g_loaded_model_class != P1S3_CLS_NONE) ? g_loaded_model_class : P1S3_CLS_BIRD;
    p1_det_clear_stage2();
    g_st.refiner_loaded  = 0u;
    g_st.flags          |= (1u << 7);
    return 0;
}

static int load_fast_all_model(int allow_tmp, int activate_now) {
    if (g_fast_all_loaded && g_fast_all_len >= 256u) {
        return activate_now ? activate_resident_fast_all(P1S3_CLS_NONE) : 0;
    }
    u32 len = 0u, src = 0u, fmt = 0u, dummy_cls = P1S3_CLS_NONE;
    u8 drv = 0u;
    if (load_any_drive_suffix(class_fast160_suffix_dir(P1S3_CLS_NONE, 0), g_fast_all_buf, sizeof(g_fast_all_buf), &len, &drv) == 0 ||
        load_any_drive_suffix(class_fast160_suffix_dir(P1S3_CLS_NONE, 1), g_fast_all_buf, sizeof(g_fast_all_buf), &len, &drv) == 0) {
        src = (drv == 'A') ? 2u : 1u;
    } else if (allow_tmp && load_fast_all_chunks_tmp(g_fast_all_buf, sizeof(g_fast_all_buf), &len) == 0) {
        src = 3u;
    } else {
        return -1;
    }

    int rc = p1_det_probe_a1spec_all(g_fast_all_buf, len);
    if (rc != 0) {
        g_st.a1_check_rc = rc;
        return -4;
    }

    g_fast_all_loaded     = 1u;
    g_fast_all_len        = len;
    g_fast_all_src        = src;
    g_fast_avail_mask    |= 1u;
    g_st.fast_avail_mask  = g_fast_avail_mask;
    g_avail_class_mask   |= P1_ALL160_AVAIL_MASK;
    g_st.avail_class_mask = g_avail_class_mask;
    if (activate_now) {
        int arc = p1_det_init_stage1(g_fast_all_buf, len, &fmt, &dummy_cls);
        g_st.a1_check_rc = arc;
        if (arc != 0 || fmt != P1_DET_FMT_A1SPEC6_ALL) return -4;
        g_active_model_ptr   = g_fast_all_buf;
        g_st.model_source    = src;
        g_st.model_bytes     = len;
        g_st.model_format    = P1_DET_FMT_A1SPEC6_ALL;
        g_loaded_model_class = P1S3_CLS_NONE;
        g_loaded_model_len   = len;
        g_st.active_class_id = P1S3_CLS_BIRD;
        p1_det_clear_stage2();
        g_st.refiner_loaded  = 0u;
        g_st.flags          |= (1u << 7);
    }
    return 0;
}

static int load_specialist_pair_ex(u32 target_cls, int want_fast, int allow_tmp) {
    /* Zero-I/O cache hit if this specialist (matching HQ/Fast profile) is already validated in g_spec_body_buf! */
    if (target_cls >= 1u && target_cls <= 7u && g_spec_loaded_cls == target_cls &&
        g_spec_loaded_fast == (u32)(want_fast ? 1u : 0u) && g_spec_body_len >= 256u) {
        u32 fmt = 0u, actual_cls = P1S3_CLS_NONE;
        if (p1_det_init_stage1(g_spec_body_buf, g_spec_body_len, &fmt, &actual_cls) == 0 &&
            fmt == P1_DET_FMT_A1SPEC6 && actual_cls == target_cls) {
            g_active_model_ptr   = g_spec_body_buf;
            g_st.model_source    = g_spec_src;
            g_st.model_bytes     = g_spec_body_len;
            g_st.model_format    = P1_DET_FMT_A1SPEC6;
            g_loaded_model_class = actual_cls;
            g_loaded_model_len   = g_spec_body_len;
            g_st.active_class_id = actual_cls;
            try_load_stage2_for_class(actual_cls);
            g_st.flags          |= (1u << 7);
            return 0;
        }
    }

    u32 len = 0u, src = 0u, fmt = 0u, actual_cls = P1S3_CLS_NONE;
    u8 drv = 0u;
    int got_card = 0;
    if (target_cls >= 1u && target_cls <= 7u) {
        if (want_fast) {
            const char *s0 = class_fast160_suffix_dir(target_cls, 0);
            const char *s1 = class_fast160_suffix_dir(target_cls, 1);
            if ((s0 && load_any_drive_suffix(s0, g_spec_body_buf, sizeof(g_spec_body_buf), &len, &drv) == 0) ||
                (s1 && load_any_drive_suffix(s1, g_spec_body_buf, sizeof(g_spec_body_buf), &len, &drv) == 0)) {
                got_card = 1;
            }
        } else {
            if (load_any_drive_suffix(class_v6_suffix(target_cls), g_spec_body_buf, sizeof(g_spec_body_buf), &len, &drv) == 0) {
                got_card = 1;
            }
        }
    }
    if (got_card) {
        src = (drv == 'A') ? 2u : 1u;
    } else if (allow_tmp && load_spec_chunks_tmp(g_spec_body_buf, sizeof(g_spec_body_buf), &len) == 0) {
        src = 3u;
    } else {
        return -1;
    }

    int rc = p1_det_init_stage1(g_spec_body_buf, len, &fmt, &actual_cls);
    g_st.a1_check_rc = rc;
    if (rc != 0 || fmt != P1_DET_FMT_A1SPEC6) {
        g_spec_loaded_cls = P1S3_CLS_NONE;
        g_spec_loaded_fast = 0u;
        g_spec_body_len = 0u;
        return -4;
    }
    if (target_cls >= 1u && target_cls <= 7u && actual_cls != target_cls) {
        g_spec_loaded_cls = P1S3_CLS_NONE;
        g_spec_loaded_fast = 0u;
        g_spec_body_len = 0u;
        return -5;
    }

    u32 is_fast = p1_det_is_fast();
    g_spec_loaded_cls    = actual_cls;
    g_spec_loaded_fast   = is_fast;
    g_spec_body_len      = len;
    g_spec_local_loaded  = 0u;
    g_spec_local_len     = 0u;
    g_spec_src           = src;
    g_active_model_ptr   = g_spec_body_buf;
    g_st.model_source    = src;
    g_st.model_bytes     = len;
    g_st.model_format    = P1_DET_FMT_A1SPEC6;
    g_loaded_model_class = actual_cls;
    g_loaded_model_len   = len;
    g_st.active_class_id = actual_cls;
    if (is_fast) {
        g_fast_avail_mask   |= (1u << actual_cls);
        g_st.fast_avail_mask = g_fast_avail_mask;
    } else {
        g_spec_avail_mask   |= (1u << actual_cls);
        g_st.spec_avail_mask = g_spec_avail_mask;
    }
    g_avail_class_mask  |= (1u << actual_cls);
    g_st.avail_class_mask = g_avail_class_mask;
    try_load_stage2_for_class(actual_cls);
    local_load(actual_cls);
    g_st.flags          |= (1u << 7);
    return 0;
}

static int load_specialist_pair(u32 target_cls, int allow_tmp) {
    return load_specialist_pair_ex(target_cls, 0, allow_tmp);
}

static int load_unified_yolo(u32 init_cls, int allow_tmp) {
    u32 len = 0u, src = 0u, fmt = 0u, dummy_cls = P1S3_CLS_NONE;
    u8 drv = 0u;
    if (load_any_drive_suffix(":/A1MODELS/A1YOLO2.BIN", g_model_buf, sizeof(g_model_buf), &len, &drv) == 0 ||
        load_any_drive_suffix(":/A1MODELS/SELECTED.BIN", g_model_buf, sizeof(g_model_buf), &len, &drv) == 0) {
        src = (drv == 'A') ? 2u : 1u;
    } else if (allow_tmp && load_yolo_chunks_tmp(g_model_buf, sizeof(g_model_buf), &len) == 0) {
        src = 3u;
    } else {
        return -1;
    }

    int rc = p1_det_init_stage1(g_model_buf, len, &fmt, &dummy_cls);
    g_st.a1_check_rc = rc;
    if (rc != 0 || fmt != P1_DET_FMT_A1YOLO2_192) return -4;

    u32 cls = (init_cls >= 1u && init_cls <= 7u && (P1_YOLO2_AVAIL_MASK & (1u << init_cls)))
              ? init_cls : P1S3_CLS_BIRD;
    g_all_loaded          = 1u;
    g_all_len             = len;
    g_all_src             = src;
    g_active_model_ptr    = g_model_buf;
    g_st.model_source     = src;
    g_st.model_bytes      = len;
    g_st.model_format     = P1_DET_FMT_A1YOLO2_192;
    g_loaded_model_class  = cls;
    g_loaded_model_len    = len;
    g_st.active_class_id  = cls;
    g_avail_class_mask   |= P1_YOLO2_AVAIL_MASK;
    g_st.avail_class_mask = g_avail_class_mask;
    /* Default straight into ALL 6-class simultaneous auto recognition on YOLO11n 192x128! */
    if (g_st.c3_press_count == 0u) {
        g_menu_mode = MENU_ALL;
        g_st.custom_mode_idx = MENU_ALL;
    }
    p1_det_clear_stage2();
    g_st.refiner_loaded   = 0u;
    g_st.flags           |= (1u << 7);
    return 0;
}

static int load_class_model(u32 target_cls, int allow_tmp_chunks) {
    /* 1. Try Track B-v6 A1SPEC6 USB-staged specialist first if explicitly staged in /tmp_wbshd/a1-p1-spec-p00.bin! */
    if (allow_tmp_chunks) {
        i64 sfd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-p1-spec-p00.bin", O_RDONLY, 0, 0, 0);
        if (sfd >= 0) {
            (void)sc6(SYS_close, sfd, 0, 0, 0, 0, 0);
            int src = load_specialist_pair(0u, 1);
            if (src == 0) {
                /* Jump straight into the USB-staged specialist's menu mode! */
                static const u32 cls_to_menu[8] = {
                    MENU_AUTO, MENU_BIRD, MENU_ANIMAL, MENU_INSECT,
                    MENU_PLANE, MENU_CAR, MENU_TRAIN, MENU_HUMAN
                };
                if (g_spec_loaded_cls >= 1u && g_spec_loaded_cls <= 7u && g_st.c3_press_count == 0u) {
                    u32 mm = cls_to_menu[g_spec_loaded_cls];
                    g_menu_mode = mm;
                    g_st.custom_mode_idx = mm;
                }
                return 0;
            }
            if (src == -4) return -4;
        }
    }

    /* 2. Try unified 6-class A1YOLO2.BIN (resident Auto / 6-class automatic model; Fast 160x96 removed in 7.807) */
    int yrc = load_unified_yolo(target_cls, allow_tmp_chunks);
    if (yrc == 0) {
        return 0;
    }
    if (yrc == -4) return -4; /* corrupt A1YOLO2 -> fail-closed! */

    /* 3. Try card A1SPEC6 specialist for target_cls (if no A1YOLO2 present) */
    int sp = load_specialist_pair(target_cls, 0);
    if (sp == 0) return 0;
    if (sp == -4) return -4;

    u32 len = 0u, src = 0u, fmt = 0u, actual_cls = P1S3_CLS_NONE;
    u8 drv = 0u;

    if (load_any_drive_suffix(class_v2_suffix(target_cls), g_model_buf, sizeof(g_model_buf), &len, &drv) == 0) {
        src = (drv == 'A') ? 2u : 1u;
    } else if (target_cls == P1S3_CLS_BIRD &&
               load_any_drive_suffix(":/A1MODELS/BIRD_V1.BIN", g_model_buf, sizeof(g_model_buf), &len, &drv) == 0) {
        src = (drv == 'A') ? 2u : 1u;
    } else if (allow_tmp_chunks && load_chunks_tmp(g_model_buf, sizeof(g_model_buf), &len) == 0) {
        src = 3u;
    } else {
        return -1;
    }

    int rc = p1_det_init_stage1(g_model_buf, len, &fmt, &actual_cls);
    g_st.a1_check_rc  = rc;
    if (rc != 0) return -4;

    g_active_model_ptr = g_model_buf;
    g_st.model_source = src;
    g_st.model_bytes  = len;
    g_st.model_format = fmt;
    g_loaded_model_class = actual_cls;
    g_loaded_model_len   = len;
    g_st.active_class_id = actual_cls;
    g_avail_class_mask  |= (1u << actual_cls);
    g_st.avail_class_mask = g_avail_class_mask;

    try_load_stage2_for_class(actual_cls);
    g_st.flags |= (1u << 7); /* l0_crop_ready */
    return 0;
}

static int tmp_chunks_present(void) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-p1-spec-p00.bin", O_RDONLY, 0, 0, 0);
    if (fd >= 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return 1; }
    fd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-p1-f160-p00.bin", O_RDONLY, 0, 0, 0);
    if (fd >= 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return 1; }
    fd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-p1-y11-p00.bin", O_RDONLY, 0, 0, 0);
    if (fd >= 0) { (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0); return 1; }
    fd = sc6(SYS_openat, AT_FDCWD, (i64)"/tmp_wbshd/a1-p1-mod-p0.bin", O_RDONLY, 0, 0, 0);
    if (fd < 0) return 0;
    (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    return 1;
}

static int load_initial_model(void) {
    /* Optional card kill-switch: B:/A1AI.OFF or A:/A1AI.OFF starts AI in OFF state */
    u8 off_drv = 0u;
    if (probe_any_drive_suffix(":/A1AI.OFF", &off_drv)) {
        g_ai_enabled = 0u;
        g_st.ai_enabled = 0u;
    }

    u32 init_cls = P1S3_CLS_BIRD;
    u32 subj = rd_prop_u32(PROP_SUBJ_DET_RVA);
    if (subj == 0u) init_cls = P1S3_CLS_HUMAN;
    else if (subj == 2u) init_cls = P1S3_CLS_ANIMAL;
    else init_cls = P1S3_CLS_BIRD;

    int rc = load_class_model(init_cls, 1);
    if (rc == -1 && init_cls != P1S3_CLS_BIRD) {
        rc = load_class_model(P1S3_CLS_BIRD, 1);
    }
    if (rc == 0) {
        g_deferred_card_load = 0u;
        g_ai_models_present = 1u;
        probe_available_classes();
        return 0;
    }

    /* Graceful unified card-load behavior:
     *   - If no drives mounted yet (USB MSC active), defer until unplug.
     *   - If card is mounted with NO AI models on it, stay cleanly idle (Pre-Capture + Movie Bird Eye still run 100%!) */
    if (rc == -1 && !tmp_chunks_present()) {
        u8 drvs[26];
        g_deferred_card_load = (collect_fsys_drives(drvs) == 0u) ? 1u : 0u;
        g_ai_models_present = 0u;
        g_st.a1_check_rc = 0;
        return 0;
    }

    if (g_st.a1_check_rc == 0) g_st.a1_check_rc = -99;
    return rc;
}

/* Hot-swap model class safely (Track A-v8 Dual-Residency):
 *   - MENU_ALL (desired_cls == NONE): 0 ms instant switch to resident 6-class A1YOLO2_192!
 *   - Specific class with V6 specialist on card/RAM (g_spec_avail_mask): drains 3T pool,
 *     hot-swaps to A1SPEC6 *_V6.BIN + *_L0_V6.BIN (0 ms if already cached in g_spec_body_buf!).
 *   - Specific class without V6 specialist (e.g. TRAIN/HUMAN/ANIMAL before V6 added):
 *     0 ms instant switch to resident A1YOLO2_192 masked to desired_cls!
 *   - Legacy A1MOD2 fallback preserved untouched. */
static int ensure_class_loaded(u32 desired_cls, int allow_card_io) {
    u32 cur_fmt = p1_det_get_fmt();

    /* Case 1: MENU_ALL -> use resident ALL_160.BIN (~12 Hz Fast) when g_fast_mode==1, else resident A1YOLO2_192! */
    if (desired_cls == P1S3_CLS_NONE) {
        if (g_fast_mode && ((g_fast_avail_mask & 1u) != 0u || g_fast_all_loaded)) {
            if (cur_fmt == P1_DET_FMT_A1SPEC6_ALL) return 1;
            if (!g_fast_all_loaded && !allow_card_io) {
                return (cur_fmt == P1_DET_FMT_A1YOLO2_192) ? 1 : 0;
            }
            if (g_prop_active_on_cp) {
                send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
            }
            tracker_reset();
            wait_async_idle();
            if (load_fast_all_model(0, 1) == 0) {
                ++g_st.model_swaps;
                return 1;
            }
        }
        if (cur_fmt == P1_DET_FMT_A1YOLO2_192) return 1;
        if (g_all_loaded) {
            if (g_prop_active_on_cp) {
                send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
            }
            tracker_reset();
            wait_async_idle();
            if (activate_resident_all(P1S3_CLS_BIRD) == 0) {
                ++g_st.model_swaps;
                return 1;
            }
        }
        if (g_fast_all_loaded) {
            if (cur_fmt == P1_DET_FMT_A1SPEC6_ALL) return 1;
            if (g_prop_active_on_cp) {
                send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
            }
            tracker_reset();
            wait_async_idle();
            if (activate_resident_fast_all(P1S3_CLS_NONE) == 0) {
                ++g_st.model_swaps;
                return 1;
            }
        }
        return 0;
    }

    /* Case 1b: Fast ~12 Hz Mode for specific class -> prefer *_160.BIN, then resident ALL_160.BIN masked! */
    if (g_fast_mode) {
        if ((g_fast_avail_mask & (1u << desired_cls)) != 0u) {
            if (cur_fmt == P1_DET_FMT_A1SPEC6 && g_loaded_model_class == desired_cls && p1_det_is_fast()) return 1;
            if (!(g_spec_loaded_fast && g_spec_loaded_cls == desired_cls) && !allow_card_io) {
                if (cur_fmt == P1_DET_FMT_A1SPEC6_ALL && (P1_ALL160_AVAIL_MASK & (1u << desired_cls))) return 1;
                if (cur_fmt == P1_DET_FMT_A1YOLO2_192 && (P1_YOLO2_AVAIL_MASK & (1u << desired_cls))) return 1;
                return 0;
            }
            if (g_prop_active_on_cp) {
                send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
            }
            tracker_reset();
            wait_async_idle();
            if (load_specialist_pair_ex(desired_cls, 1, 0) == 0) {
                ++g_st.model_swaps;
                return 1;
            }
        }
        if (((g_fast_avail_mask & 1u) != 0u || g_fast_all_loaded) &&
            (P1_ALL160_AVAIL_MASK & (1u << desired_cls)) != 0u) {
            if (cur_fmt == P1_DET_FMT_A1SPEC6_ALL && g_loaded_model_class == desired_cls) return 1;
            if (!g_fast_all_loaded && !allow_card_io) return 0;
            if (g_prop_active_on_cp) {
                send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
            }
            tracker_reset();
            if (cur_fmt != P1_DET_FMT_A1SPEC6_ALL) {
                wait_async_idle();
                if (load_fast_all_model(0, 1) != 0) goto fallback_hq;
            }
            g_loaded_model_class = desired_cls;
            g_st.active_class_id = desired_cls;
            ++g_st.model_swaps;
            return 1;
        }
    }

fallback_hq:
    /* Case 2: Specific class HAS a Track B-v6 A1SPEC6 specialist available! */
    if ((g_spec_avail_mask & (1u << desired_cls)) != 0u) {
        if (cur_fmt == P1_DET_FMT_A1SPEC6 && g_loaded_model_class == desired_cls && !p1_det_is_fast()) return 1;
        /* If not already cached in RAM and we are mid-S2-burst, avoid blocking card read! */
        if ((g_spec_loaded_fast || g_spec_loaded_cls != desired_cls) && !allow_card_io) {
            return (cur_fmt == P1_DET_FMT_A1YOLO2_192 && (P1_YOLO2_AVAIL_MASK & (1u << desired_cls))) ? 1 : 0;
        }
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        wait_async_idle();
        if (load_specialist_pair_ex(desired_cls, 0, 0) == 0) {
            ++g_st.model_swaps;
            return 1;
        }
        /* Fail-soft back to resident A1YOLO2 if card read failed transiently */
        if (g_all_loaded && (P1_YOLO2_AVAIL_MASK & (1u << desired_cls)) != 0u) {
            if (activate_resident_all(desired_cls) == 0) return 1;
        }
        return 0;
    }

    /* Case 3: Specific class without V6 specialist -> use resident 6-class A1YOLO2_192 (0 ms switch!) */
    if (g_all_loaded && (P1_YOLO2_AVAIL_MASK & (1u << desired_cls)) != 0u) {
        if (cur_fmt == P1_DET_FMT_A1YOLO2_192 && g_loaded_model_class == desired_cls) return 1;
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        if (cur_fmt != P1_DET_FMT_A1YOLO2_192) {
            wait_async_idle();
            if (activate_resident_all(desired_cls) != 0) return 0;
        } else {
            g_loaded_model_class = desired_cls;
            g_st.active_class_id = desired_cls;
        }
        ++g_st.model_swaps;
        return 1;
    }

    /* Case 3b: Fallback to resident ALL_160.BIN if A1YOLO2 not loaded */
    if (g_fast_all_loaded && (P1_ALL160_AVAIL_MASK & (1u << desired_cls)) != 0u) {
        if (cur_fmt == P1_DET_FMT_A1SPEC6_ALL && g_loaded_model_class == desired_cls) return 1;
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        if (cur_fmt != P1_DET_FMT_A1SPEC6_ALL) {
            wait_async_idle();
            if (activate_resident_fast_all(desired_cls) != 0) return 0;
        } else {
            g_loaded_model_class = desired_cls;
            g_st.active_class_id = desired_cls;
        }
        ++g_st.model_swaps;
        return 1;
    }

    /* Case 4: Legacy A1MOD2 fallback */
    if (desired_cls == g_loaded_model_class) return 1;
    if ((g_avail_class_mask & (1u << desired_cls)) == 0u || !allow_card_io) return 0;

    if (g_prop_active_on_cp) {
        send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
    }
    tracker_reset();
    wait_async_idle();
    if (load_class_model(desired_cls, 0) == 0) {
        ++g_st.model_swaps;
        return 1;
    }
    return 0;
}

/* ==================== Track A-v6: 48-Frame History Ring + Global Pan + FB Anti-Drift Tracker ==================== */

static i32 iabs_s32(i32 v) { return (v < 0) ? -v : v; }

static i32 iclamp_s32(i32 v, i32 lo, i32 hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* Extract Y (320xH) + U/V (160xH) + 32x20 coarse Y thumbnail in ONE pass over UYVY */
__attribute__((used,noinline)) static void extract_luma_and_thumb(const u8 *yc, u32 stride, u32 w, u32 h) {
    if (!yc || w != 320u || (h != 213u && h != 180u)) return;
    u32 hw = w / 2u;
    for (u32 y = 0u; y < h; ++y) {
        const u8 *src = yc + (u64)y * (u64)stride * 2u;
        u8 *dy = g_cur_y + y * w;
        u8 *du = g_cur_u + y * hw;
        u8 *dv = g_cur_v + y * hw;
        /* UYVY: split luminance once and unzip chroma in registers. */
        for (u32 x=0;x<hw;x+=16) {
            uint8x16x2_t a=vld2q_u8(src+x*4), b=vld2q_u8(src+x*4+32);
            vst1q_u8(dy+x*2,a.val[1]); vst1q_u8(dy+x*2+16,b.val[1]);
            vst1q_u8(du+x,vuzp1q_u8(a.val[0],b.val[0]));
            vst1q_u8(dv+x,vuzp2q_u8(a.val[0],b.val[0]));
        }
    }
    for (u32 gy = 0u; gy < 20u; ++gy) {
        u32 py = (gy * h + (h / 2u)) / 20u;
        if (py >= h) py = h - 1u;
        const u8 *row = g_cur_y + py * w;
        for (u32 gx = 0u; gx < 32u; ++gx) {
            u32 px = gx * 10u + 5u;
            g_cur_thumb[gy * 32u + gx] = row[px];
        }
    }
}

/* Fast <0.15 ms global camera pan estimator (coarse 32x20 thumbnail + fine 10x6 background anchor grid) */
static void estimate_global_pan(u32 w, u32 h, const L1Tracker *tr, i16 *out_gx, i16 *out_gy) {
    *out_gx = 0;
    *out_gy = 0;
    if (!g_prev_y_valid || g_prev_y_w != w || g_prev_y_h != h) return;

    /* Stage 1: Coarse shift on 32x20 thumbnail (dx in [-2..+2], dy in [-2..+2] -> +-20 L1 px) */
    i32 best_cdx = 0, best_cdy = 0;
    u32 sad_zero = 0u, best_csad = 0x7FFFFFFFu;
    for (i32 dy = -2; dy <= 2; ++dy) {
        for (i32 dx = -2; dx <= 2; ++dx) {
            u32 sad = 0u;
            for (i32 ty = 3; ty < 17; ++ty) {
                i32 ny = ty + dy;
                const u8 *pr = g_prev_thumb + (u32)ty * 32u;
                const u8 *cr = g_cur_thumb  + (u32)ny * 32u;
                for (i32 tx = 3; tx < 29; ++tx) {
                    sad += (u32)iabs_s32((i32)pr[tx] - (i32)cr[tx + dx]);
                }
            }
            if (dx == 0 && dy == 0) sad_zero = sad;
            if (sad < best_csad) {
                best_csad = sad;
                best_cdx = dx;
                best_cdy = dy;
            }
        }
    }
    /* Static scene guard: only accept coarse pan if it decisively beats (0,0) */
    if (best_csad * 100u > sad_zero * 85u || best_csad + 728u >= sad_zero) {
        best_cdx = 0;
        best_cdy = 0;
    }

    i32 base_x = best_cdx * 10;
    i32 base_y = best_cdy * 10;

    /* Stage 2: Fine refinement around (base_x, base_y) on 10x6 sparse anchor grid (excluding tracked box!) */
    i32 bx0 = (tr && tr->active) ? (i32)tr->box[0] - 4 : -1;
    i32 by0 = (tr && tr->active) ? (i32)tr->box[1] - 4 : -1;
    i32 bx1 = (tr && tr->active) ? (i32)tr->box[2] + 4 : -1;
    i32 by1 = (tr && tr->active) ? (i32)tr->box[3] + 4 : -1;

    i32 best_dx = base_x, best_dy = base_y;
    u32 fine_zero = 0x7FFFFFFFu, best_fsad = 0x7FFFFFFFu;

    for (i32 pass = 0; pass < 2; ++pass) {
        i32 step = (pass == 0) ? 2 : 1;
        i32 rx   = (pass == 0) ? 6 : 2;
        i32 ry   = (pass == 0) ? 6 : 2;
        i32 cx0  = (pass == 0) ? base_x : best_dx;
        i32 cy0  = (pass == 0) ? base_y : best_dy;
        for (i32 dy = -ry; dy <= ry; dy += step) {
            for (i32 dx = -rx; dx <= rx; dx += step) {
                i32 sdx = cx0 + dx;
                i32 sdy = cy0 + dy;
                u32 sad = 0u, cnt = 0u;
                for (i32 gy = 0; gy < 6; ++gy) {
                    i32 py = 24 + gy * ((i32)h - 48) / 5;
                    i32 ny = py + sdy;
                    if (ny < 0 || ny >= (i32)h) continue;
                    const u8 *pr = g_prev_y + (u32)py * w;
                    const u8 *cr = g_cur_y  + (u32)ny * w;
                    for (i32 gx = 0; gx < 10; ++gx) {
                        i32 px = 28 + gx * ((i32)w - 56) / 9;
                        if (px >= bx0 && px <= bx1 && py >= by0 && py <= by1) continue;
                        i32 nx = px + sdx;
                        if (nx < 0 || nx >= (i32)w) continue;
                        sad += (u32)iabs_s32((i32)pr[px] - (i32)cr[nx]);
                        ++cnt;
                    }
                }
                if (cnt < 20u) continue;
                u32 mad = (sad * 16u) / cnt; /* Q4 MAD */
                if (sdx == 0 && sdy == 0) fine_zero = mad;
                if (mad < best_fsad) {
                    best_fsad = mad;
                    best_dx = sdx;
                    best_dy = sdy;
                }
            }
        }
    }

    /* Evaluate exact (0,0) baseline if base shift didn't visit it */
    if (fine_zero == 0x7FFFFFFFu) {
        u32 sad = 0u, cnt = 0u;
        for (i32 gy = 0; gy < 6; ++gy) {
            i32 py = 24 + gy * ((i32)h - 48) / 5;
            const u8 *pr = g_prev_y + (u32)py * w;
            const u8 *cr = g_cur_y  + (u32)py * w;
            for (i32 gx = 0; gx < 10; ++gx) {
                i32 px = 28 + gx * ((i32)w - 56) / 9;
                if (px >= bx0 && px <= bx1 && py >= by0 && py <= by1) continue;
                sad += (u32)iabs_s32((i32)pr[px] - (i32)cr[px]);
                ++cnt;
            }
        }
        fine_zero = (cnt >= 20u) ? ((sad * 16u) / cnt) : 0x7FFFFFFFu;
    }

    if ((best_dx != 0 || best_dy != 0) && best_fsad <= 24u * 16u &&
        best_fsad * 100u <= fine_zero * 88u && best_fsad + 24u < fine_zero) {
        *out_gx = (i16)iclamp_s32(best_dx, -24, 24);
        *out_gy = (i16)iclamp_s32(best_dy, -24, 24);
        ++g_st.global_pan_events;
    }
}

#include "tracking_v10.h"
/* Delayed 6 Hz detectors can be almost two detector periods old just
 * before the next result. Extend only on continuous *observed* matches.
 * The CP lease still uses this position's capture time, never the detector's. */
static u64 rt_cur_tick(u32 seq) {
    if (g_cp_snap.latest.seq==seq && g_cp_snap.latest.capture_tick) return g_cp_snap.latest.capture_tick;
    if (v10.seq==seq && v10.last_tick) return v10.last_tick;
    return 0ull;
}
static int rt_recent_anchor(void) {
    int live=v10.mode && rt_match_id==g_trk.trk_id && rt_match_seq==v10.seq && v10.frame_us<=95000;
    int obs_fresh=v10.obs_id==g_trk.trk_id && v10.observation && v10.last_tick>=v10.observation &&
        v10.last_tick-v10.observation<=120000ull;
    int verified=(live || (obs_fresh && v10.last_tick-v10.observation<=100000ull)) && !g_trk.miss_streak &&
        (!g_trk.miss_keyframes || (live && g_trk.miss_keyframes==1));
    /* Single-frame aligned coast bridge: A1YOLO2 inter-keyframe age reaches 250-280 ms right
     * before the next keyframe arrives; allow up to 360 ms ONLY when the previous frame was a
     * real observed match <=60 ms ago on an already bound multi-keyframe subject. */
    int coast1_fresh=g_trk.miss_streak==1u && !g_trk.miss_keyframes && obs_fresh &&
        g_rt_pol.hits>=2 && g_rt_pol.bound_subject==g_trk.trk_id && g_rt_pol.gen &&
        g_trk.kf_hits>=2u && g_trk.score>=350;
    /* Extra detector interval only on an already associated RT target with
     * fresh observed motion. This does not renew the CP position lease. */
    int sustain=verified && g_rt_pol.hits>=2 && g_rt_pol.bound_subject==g_trk.trk_id &&
        g_rt_pol.gen && ((g_trk.kf_hits>=2u && g_trk.score>=350) || g_trk.score>=600) &&
        (live || v10.frame_us<=75000);
    return rt_anchor_id==g_trk.trk_id && rt_anchor_tick && v10.last_tick>=rt_anchor_tick &&
        v10.last_tick-rt_anchor_tick<= (sustain?1000000ull:(verified&&live)?960000ull:(verified||coast1_fresh)?720000ull:500000ull);
}

/* During S2 continuous RAW burst, card-write CPU contention can stretch full-frame YOLO to
 * 500-650 ms (RT815 live: id=503/504/506 rejected as reason=6 -> 1.46 s blackout). Allow those
 * full-frame results into the existing strict late_review path (body-only, >=500, full history
 * ring propagation + current-frame YUV re-snap) while keeping v10_fresh_result() untouched. */
__attribute__((used,noinline)) static int rt_s2_late_review_ok(const P1S3HistSlot *cur, int crop, int shooting_protect) {
    if (!shooting_protect || crop || !g_cp_snap.rt.rt_active || !g_infer_cap_tick || !cur) return 0;
    if (cur->capture_tick < g_infer_cap_tick || cur->seq <= g_infer_seq) return 0;
    u64 age = cur->capture_tick - g_infer_cap_tick;
    u32 delta = cur->seq - g_infer_seq;
    return (age <= 1400000ull && delta < HIST_RING_LEN &&
            g_infer_seq >= g_cp_snap.rt.cp_generation) ? 1 : 0;
}

static void hist_ring_push(u32 seq, u32 epoch, i16 gx, i16 gy, i16 obj_dx, i16 obj_dy, u8 obj_ok) {
    HistMotionSlot *s = &g_hist_ring[g_hist_head % HIST_RING_LEN];
    s->seq    = seq;
    s->epoch  = epoch;
    s->gx     = gx;
    s->gy     = gy;
    s->obj_dx = obj_dx;
    s->obj_dy = obj_dy;
    s->obj_ok = obj_ok;
    s->valid  = 1u;
    g_hist_head = (g_hist_head + 1u) % HIST_RING_LEN;
}

/* Walk 48-frame history ring chronologically from (kf_seq, cur_seq] to propagate a delayed YOLO box to NOW */
static int hist_ring_propagate(u32 kf_seq, u32 cur_seq, u32 epoch, int use_obj_motion,
                               i32 *out_dx, i32 *out_dy, u32 *out_steps) {
    *out_dx = 0;
    *out_dy = 0;
    *out_steps = 0u;
    if (cur_seq <= kf_seq || (cur_seq - kf_seq) >= HIST_RING_LEN) return 0;

    i32 sum_x = 0, sum_y = 0;
    u32 steps = 0u;
    /* Scan chronologically starting from oldest slot in ring */
    for (u32 k = 0u; k < HIST_RING_LEN; ++k) {
        u32 idx = (g_hist_head + k) % HIST_RING_LEN;
        const HistMotionSlot *s = &g_hist_ring[idx];
        if (!s->valid || s->epoch != epoch) continue;
        if (s->seq > kf_seq && s->seq <= cur_seq) {
            if (use_obj_motion && s->obj_ok) {
                sum_x += (i32)s->obj_dx;
                sum_y += (i32)s->obj_dy;
            } else {
                sum_x += (i32)s->gx;
                sum_y += (i32)s->gy;
            }
            ++steps;
        }
    }
    if (steps == 0u) return 0;
    *out_dx = sum_x;
    *out_dy = sum_y;
    *out_steps = steps;
    return 1;
}

/* Sample 16x16 mean-subtracted Y + 8x8 mean-subtracted U/V template from inner 70% of box [x0, y0, x1, y1] */
static void tracker_extract_tpl_ex(const u8 *src, int is_uyvy, u32 stride, u32 w, u32 h,
                                   const u16 box[4], L1Tracker *tr, int blend_old) {
    if (!blend_old) tr->tpl_valid = 0u;
    if (!src || w < 64u || h < 64u || box[2] <= box[0] + 2u || box[3] <= box[1] + 2u) return;

    u32 bw = (u32)(box[2] - box[0]);
    u32 bh = (u32)(box[3] - box[1]);
    u32 tw = (bw * 7u) / 10u;
    u32 th = (bh * 7u) / 10u;
    if (tw < 10u) tw = 10u;
    if (th < 10u) th = 10u;
    if (tw > 80u) tw = 80u;
    if (th > 64u) th = 64u;

    i32 cx = (i32)((box[0] + box[2]) / 2u);
    i32 cy = (i32)((box[1] + box[3]) / 2u);
    i32 tx0 = iclamp_s32(cx - (i32)(tw / 2u), 0, (i32)w - (i32)tw);
    i32 ty0 = iclamp_s32(cy - (i32)(th / 2u), 0, (i32)h - (i32)th);

    u8 raw[256];
    i32 sum = 0;
    for (u32 gy = 0u; gy < 16u; ++gy) {
        u32 py = (u32)ty0 + ((gy * th + (th / 2u)) / 16u);
        if (py >= h) py = h - 1u;
        const u8 *row = is_uyvy ? (src + (u64)py * (u64)stride * 2u) : (src + (u64)py * (u64)w);
        for (u32 gx = 0u; gx < 16u; ++gx) {
            u32 px = (u32)tx0 + ((gx * tw + (tw / 2u)) / 16u);
            if (px >= w) px = w - 1u;
            u8 yv = is_uyvy ? row[px * 2u + 1u] : row[px];
            raw[gy * 16u + gx] = yv;
            sum += (i32)yv;
        }
    }
    i32 mean = sum / 256;
    u32 contrast = 0u;
    for (u32 i = 0u; i < 256u; ++i) {
        i16 d = (i16)((i32)raw[i] - mean);
        contrast += (u32)iabs_s32((i32)d);
        if (blend_old && tr->tpl_valid) {
            tr->tpl[i] = (i16)(((i32)tr->tpl[i] * 3 + (i32)d) / 4);
        } else {
            tr->tpl[i] = d;
        }
    }

    /* 8x8 U & V chroma templates (adds color locking on colored birds/cars/clothing!) */
    u8 raw_u[64], raw_v[64];
    i32 sum_u = 0, sum_v = 0;
    u32 hw = w / 2u;
    for (u32 gy = 0u; gy < 8u; ++gy) {
        u32 py = (u32)ty0 + (((gy * 2u + 1u) * th) / 16u);
        if (py >= h) py = h - 1u;
        const u8 *row = is_uyvy ? (src + (u64)py * (u64)stride * 2u) : 0;
        const u8 *ru  = is_uyvy ? 0 : (g_cur_u + py * hw);
        const u8 *rv  = is_uyvy ? 0 : (g_cur_v + py * hw);
        for (u32 gx = 0u; gx < 8u; ++gx) {
            u32 px = (u32)tx0 + (((gx * 2u + 1u) * tw) / 16u);
            if (px >= w) px = w - 1u;
            u32 hx = px >> 1;
            u8 uv = is_uyvy ? row[hx * 4u + 0u] : ru[hx];
            u8 vv = is_uyvy ? row[hx * 4u + 2u] : rv[hx];
            raw_u[gy * 8u + gx] = uv;
            raw_v[gy * 8u + gx] = vv;
            sum_u += (i32)uv;
            sum_v += (i32)vv;
        }
    }
    i32 mean_u = sum_u / 64, mean_v = sum_v / 64;
    u32 uv_c = 0u;
    for (u32 i = 0u; i < 64u; ++i) {
        i16 du = (i16)((i32)raw_u[i] - mean_u);
        i16 dv = (i16)((i32)raw_v[i] - mean_v);
        uv_c += (u32)(iabs_s32((i32)du) + iabs_s32((i32)dv));
        if (blend_old && tr->tpl_valid) {
            tr->tpl_u[i] = (i16)(((i32)tr->tpl_u[i] * 3 + (i32)du) / 4);
            tr->tpl_v[i] = (i16)(((i32)tr->tpl_v[i] * 3 + (i32)dv) / 4);
        } else {
            tr->tpl_u[i] = du;
            tr->tpl_v[i] = dv;
        }
    }

    if (!blend_old) {
        tr->tpl_w = (u16)tw;
        tr->tpl_h = (u16)th;
        tr->tpl_contrast = contrast / 256u;
        tr->tpl_uv_contrast = uv_c / 128u;
        tr->tpl_valid = (tr->tpl_contrast >= 5u || tr->tpl_uv_contrast >= 4u) ? 1u : 0u;
    }
}

/* Evaluate mean-normalized Y + 0.5*(U+V) color-aware SAD + luma/chroma contrast on g_cur_y/u/v */
__attribute__((used,noinline)) static u32 tracker_eval_sad_yuv(const u8 *yplane, u32 w, u32 h,
                                const L1Tracker *tr, i32 ccx, i32 ccy, u32 gstep,
                                u32 *out_contrast, u32 *out_uv_contrast) {
    i32 tw = (i32)tr->tpl_w;
    i32 th = (i32)tr->tpl_h;
    i32 tx0 = ccx - (tw / 2);
    i32 ty0 = ccy - (th / 2);
    if (tx0 < 0 || ty0 < 0 || tx0 + tw > (i32)w || ty0 + th > (i32)h) return 0x7FFFFFFFu;

    u8 patch[256];
    i32 sum = 0;
    u32 n = 0u;
    for (u32 gy = 0u; gy < 16u; gy += gstep) {
        u32 py = (u32)ty0 + ((gy * (u32)th + ((u32)th / 2u)) / 16u);
        const u8 *row = yplane + py * w;
        for (u32 gx = 0u; gx < 16u; gx += gstep) {
            u32 px = (u32)tx0 + ((gx * (u32)tw + ((u32)tw / 2u)) / 16u);
            u8 yv = row[px];
            patch[gy * 16u + gx] = yv;
            sum += (i32)yv;
            ++n;
        }
    }
    i32 mean = sum / (i32)n;
    u32 sad = 0u, contrast = 0u;
    for (u32 gy = 0u; gy < 16u; gy += gstep) {
        for (u32 gx = 0u; gx < 16u; gx += gstep) {
            i32 idx = (i32)(gy * 16u + gx);
            i32 pv = (i32)patch[idx] - mean;
            contrast += (u32)iabs_s32(pv);
            sad += (u32)iabs_s32(pv - (i32)tr->tpl[idx]);
        }
    }
    u32 mad_y = sad / n;

    /* Chroma U/V matching (8x8 on fine pass, 4x4 on coarse pass) */
    u8 pu[64], pv_arr[64];
    i32 su = 0, sv = 0;
    u32 nu = 0u, hw = w / 2u;
    for (u32 gy = 0u; gy < 8u; gy += gstep) {
        u32 py = (u32)ty0 + (((gy * 2u + 1u) * (u32)th) / 16u);
        const u8 *ru = g_cur_u + py * hw;
        const u8 *rv = g_cur_v + py * hw;
        for (u32 gx = 0u; gx < 8u; gx += gstep) {
            u32 px = (u32)tx0 + (((gx * 2u + 1u) * (u32)tw) / 16u);
            u32 hx = px >> 1;
            u8 uv = ru[hx];
            u8 vv = rv[hx];
            pu[gy * 8u + gx] = uv;
            pv_arr[gy * 8u + gx] = vv;
            su += (i32)uv;
            sv += (i32)vv;
            ++nu;
        }
    }
    i32 mu = su / (i32)nu, mv = sv / (i32)nu;
    u32 sad_uv = 0u, c_uv = 0u;
    for (u32 gy = 0u; gy < 8u; gy += gstep) {
        for (u32 gx = 0u; gx < 8u; gx += gstep) {
            u32 idx = gy * 8u + gx;
            i32 du = (i32)pu[idx] - mu;
            i32 dv = (i32)pv_arr[idx] - mv;
            c_uv += (u32)(iabs_s32(du) + iabs_s32(dv));
            sad_uv += (u32)(iabs_s32(du - (i32)tr->tpl_u[idx]) + iabs_s32(dv - (i32)tr->tpl_v[idx]));
        }
    }
    u32 mad_uv = sad_uv / (nu * 2u);
    if (out_contrast) *out_contrast = contrast / n;
    if (out_uv_contrast) *out_uv_contrast = c_uv / (nu * 2u);
    return mad_y + mad_uv;
}

/* Forward-backward consistency check: sample 8x8 patch at (mcx,mcy) in cur_y and match BACK on prev_y! */
static int tracker_verify_backward_y(const u8 *cur_y, const u8 *prev_y, u32 w, u32 h,
                                     const L1Tracker *tr, i32 prev_cx, i32 prev_cy,
                                     i32 cur_cx, i32 cur_cy) {
    i32 tw = (i32)tr->tpl_w;
    i32 th = (i32)tr->tpl_h;
    i32 tx0 = cur_cx - (tw / 2);
    i32 ty0 = cur_cy - (th / 2);
    if (tx0 < 0 || ty0 < 0 || tx0 + tw > (i32)w || ty0 + th > (i32)h) return 0;

    i16 bpatch[64];
    u8 raw[64];
    i32 sum = 0;
    for (u32 gy = 0u; gy < 8u; ++gy) {
        u32 py = (u32)ty0 + ((gy * 2u * (u32)th + ((u32)th / 2u)) / 16u);
        const u8 *row = cur_y + py * w;
        for (u32 gx = 0u; gx < 8u; ++gx) {
            u32 px = (u32)tx0 + ((gx * 2u * (u32)tw + ((u32)tw / 2u)) / 16u);
            u8 yv = row[px];
            raw[gy * 8u + gx] = yv;
            sum += (i32)yv;
        }
    }
    i32 mean = sum / 64;
    for (u32 i = 0u; i < 64u; ++i) bpatch[i] = (i16)((i32)raw[i] - mean);

    i32 best_bx = prev_cx, best_by = prev_cy;
    u32 best_sad = 0x7FFFFFFFu;
    for (i32 dy = -6; dy <= 6; dy += 2) {
        for (i32 dx = -6; dx <= 6; dx += 2) {
            i32 cx = prev_cx + dx, cy = prev_cy + dy;
            i32 px0 = cx - (tw / 2), py0 = cy - (th / 2);
            if (px0 < 0 || py0 < 0 || px0 + tw > (i32)w || py0 + th > (i32)h) continue;
            i32 psum = 0;
            u8 pr[64];
            for (u32 gy = 0u; gy < 8u; ++gy) {
                u32 py = (u32)py0 + ((gy * 2u * (u32)th + ((u32)th / 2u)) / 16u);
                const u8 *row = prev_y + py * w;
                for (u32 gx = 0u; gx < 8u; ++gx) {
                    u32 px = (u32)px0 + ((gx * 2u * (u32)tw + ((u32)tw / 2u)) / 16u);
                    u8 yv = row[px];
                    pr[gy * 8u + gx] = yv;
                    psum += (i32)yv;
                }
            }
            i32 pm = psum / 64;
            u32 sad = 0u;
            for (u32 i = 0u; i < 64u; ++i) sad += (u32)iabs_s32(((i32)pr[i] - pm) - (i32)bpatch[i]);
            if (sad < best_sad) { best_sad = sad; best_bx = cx; best_by = cy; }
        }
    }
    if (best_sad >= 0x7FFFFFFFu) return 0;
    return (iabs_s32(best_bx - prev_cx) <= 3 && iabs_s32(best_by - prev_cy) <= 3) ? 1 : 0;
}

/* Exactly eight adjacent coarse candidates, two pixels apart. The extra
 * byte fetched by LD2 must also lie inside the row. The largest possible
 * luma sum is 64*510 and the largest chroma sum is 32*510. */
__attribute__((used,noinline)) static void coarse8(const u8 *y,u32 w,const L1Tracker *tr,
                                                  u32 x,u32 top,u16 *cost) {
    u32 tw=tr->tpl_w,th=tr->tpl_h;
    uint8x8_t a[64],u[16],v[16];
    uint16x8_t sy=vdupq_n_u16(0),su=sy,sv=sy;
    for(u32 i=0;i<8;++i) {
        const u8 *p=y+(top+((2*i*th+th/2)>>4))*w+x;
        for(u32 j=0;j<8;++j) {
            uint8x8_t s=vld2_u8(p+((2*j*tw+tw/2)>>4)).val[0];
            a[8*i+j]=s; sy=vaddw_u8(sy,s);
        }
    }
    for(u32 i=0;i<4;++i) {
        u32 row=(top+(((4*i+1)*th)>>4))*(w/2);
        for(u32 j=0;j<4;++j) {
            u32 k=4*i+j, off=row+((x+(((4*j+1)*tw)>>4))>>1);
            u[k]=vld1_u8(g_cur_u+off); v[k]=vld1_u8(g_cur_v+off);
            su=vaddw_u8(su,u[k]); sv=vaddw_u8(sv,v[k]);
        }
    }
    int16x8_t my=vreinterpretq_s16_u16(vshrq_n_u16(sy,6));
    int16x8_t mu=vreinterpretq_s16_u16(vshrq_n_u16(su,4));
    int16x8_t mv=vreinterpretq_s16_u16(vshrq_n_u16(sv,4));
    int16x8_t dy=vdupq_n_s16(0),dc=dy;
    for(u32 k=0;k<64;++k) {
        int16x8_t ref=vaddq_s16(my,vdupq_n_s16(tr->tpl[(k>>3)*32+(k&7)*2]));
        dy=vabaq_s16(dy,vreinterpretq_s16_u16(vmovl_u8(a[k])),ref);
    }
    for(u32 k=0;k<16;++k) {
        u32 t=(k>>2)*16+(k&3)*2;
        dc=vabaq_s16(dc,vreinterpretq_s16_u16(vmovl_u8(u[k])),vaddq_s16(mu,vdupq_n_s16(tr->tpl_u[t])));
        dc=vabaq_s16(dc,vreinterpretq_s16_u16(vmovl_u8(v[k])),vaddq_s16(mv,vdupq_n_s16(tr->tpl_v[t])));
    }
    vst1q_u16(cost,vaddq_u16(vshrq_n_u16(vreinterpretq_u16_s16(dy),6),
                             vshrq_n_u16(vreinterpretq_u16_s16(dc),5)));
}

/* Coarse-to-fine 2-stage Y+U+V color search around (pred_cx, pred_cy) */
static int tracker_match_center_yuv(const u8 *yplane, u32 w, u32 h,
                                    const L1Tracker *tr, i32 pred_cx, i32 pred_cy,
                                    i32 search_rx, i32 search_ry,
                                    i32 *out_cx, i32 *out_cy, u32 *out_mad,
                                    u32 *out_contrast, u32 *out_uv_contrast) {
    if (!tr->tpl_valid) return 0;
    i32 half_tw = (i32)(tr->tpl_w / 2u);
    i32 half_th = (i32)(tr->tpl_h / 2u);
    pred_cx = iclamp_s32(pred_cx, half_tw, (i32)w - half_tw - 1);
    pred_cy = iclamp_s32(pred_cy, half_th, (i32)h - half_th - 1);

    /* Stage A: Coarse 2-px grid on 8x8 Y + 4x4 UV sub-template */
    i32 best_cx = pred_cx, best_cy = pred_cy;
    u32 best_coarse = 0x7FFFFFFFu;
    for (i32 dy = -search_ry; dy <= search_ry; dy += 2) {
        for (i32 dx = -search_rx; dx <= search_rx; dx += 2) {
            i32 x=pred_cx+dx-half_tw, y=pred_cy+dy-half_th;
            if (dx+14<=search_rx && x>=0 && y>=0 &&
                x+15+tr->tpl_w<=(i32)w && y+tr->tpl_h<=(i32)h) {
                u16 cost[8];
                coarse8(yplane,w,tr,x,y,cost);
                for (int lane=0;lane<8;++lane) if (cost[lane]<best_coarse) {
                    best_coarse=cost[lane];best_cx=pred_cx+dx+lane*2;best_cy=pred_cy+dy;
                }
                dx+=14;
                continue;
            }
            u32 mad = tracker_eval_sad_yuv(yplane, w, h, tr, pred_cx + dx, pred_cy + dy, 2u, 0, 0);
            if (mad < best_coarse) {
                best_coarse = mad;
                best_cx = pred_cx + dx;
                best_cy = pred_cy + dy;
            }
        }
    }
    if (best_coarse >= 0x7FFFFFFFu) return 0;

    /* Stage B: Fine 1-px refinement on full 16x16 Y + 8x8 UV template */
    i32 fine_cx = best_cx, fine_cy = best_cy;
    u32 best_fine = 0x7FFFFFFFu, best_c = 0u, best_uvc = 0u;
    for (i32 dy = -2; dy <= 2; ++dy) {
        for (i32 dx = -2; dx <= 2; ++dx) {
            u32 c = 0u, uvc = 0u;
            u32 mad = tracker_eval_sad_yuv(yplane, w, h, tr, best_cx + dx, best_cy + dy, 1u, &c, &uvc);
            if (mad < best_fine) {
                best_fine = mad;
                fine_cx = best_cx + dx;
                fine_cy = best_cy + dy;
                best_c = c;
                best_uvc = uvc;
            }
        }
    }
    if (best_fine >= 0x7FFFFFFFu) return 0;
    *out_cx = fine_cx;
    *out_cy = fine_cy;
    *out_mad = best_fine;
    if (out_contrast) *out_contrast = best_c;
    if (out_uv_contrast) *out_uv_contrast = best_uvc;
    return 1;
}

static void tracker_shift_box(L1Tracker *tr, i32 dx, i32 dy) {
    i32 bw = (i32)(tr->box[2] - tr->box[0]);
    i32 bh = (i32)(tr->box[3] - tr->box[1]);
    i32 nx0 = iclamp_s32((i32)tr->box[0] + dx, 0, (i32)tr->l1_w - bw);
    i32 ny0 = iclamp_s32((i32)tr->box[1] + dy, 0, (i32)tr->l1_h - bh);
    tr->box[0] = (u16)nx0;
    tr->box[1] = (u16)ny0;
    tr->box[2] = (u16)(nx0 + bw);
    tr->box[3] = (u16)(ny0 + bh);
}

/* Anchor tracker from a fresh YOLO11n/A1MOD2 keyframe, propagating delayed frames through the 48-frame
 * trajectory history ring from kf_seq -> cur_seq AND snapping with 1 local Y-SAD pass on g_cur_y! */
/* 0 = acquire, 1 = normal re-rank, >1 = stable wide-mode radius (pixels). */
static int track_hint(int allowed,int tele) {
    if (!allowed) return 0;
    if (g_cp_snap.rt.rt_area_mode || g_trk.kf_hits<2) return 1;
    int r=(g_trk.box[2]-g_trk.box[0]+g_trk.box[3]-g_trk.box[1])/4;
    return iclamp_s32(r,12,42)*(tele?2:1);
}
__attribute__((used,noinline)) static int can_hold_keyframe(u32 wide,u32 hits,u32 misses,u32 verified,u32 coast) {
    /* Basic allowance. Extra continuity requires independent measured appearance. */
    return misses<2 && (verified || (wide && hits>=2 && coast));
}
__attribute__((used,noinline)) static u32 coast_limit(u32 area,u32 cls) {
    if (area) return 4;
    return cls==P1S3_CLS_PLANE || cls==P1S3_CLS_BIRD ? 18u:15u;
}
#include "subject_hold.h"
static int tracker_anchor_from_det(const P1DetResult *det, const P1AfSelection *sel,
                                    const u8 *kf_yc, u32 kf_seq, u32 cur_seq,
                                    u32 stride, u32 l1_w, u32 l1_h) {
    const u16 *src_box = det->head_valid ? det->head_box_l1 : det->body_box_l1;
    i32 old_cx = g_trk.active ? (i32)((g_trk.box[0] + g_trk.box[2]) / 2u) : 0;
    i32 old_cy = g_trk.active ? (i32)((g_trk.box[1] + g_trk.box[3]) / 2u) : 0;
    i32 old_bw = g_trk.active ? (i32)(g_trk.box[2] - g_trk.box[0]) : 0;
    i32 old_bh = g_trk.active ? (i32)(g_trk.box[3] - g_trk.box[1]) : 0;
    u32 was_same = (g_trk.active && g_trk.class_id == det->class_id) ? 1u : 0u;

    if (was_same && (iabs_s32(((int)src_box[0]+src_box[2])/2-old_cx)>old_bw+24 ||
                     iabs_s32(((int)src_box[1]+src_box[3])/2-old_cy)>old_bh+24)) was_same=0;
    u16 orig_kf_box[4];
    for (int i = 0; i < 4; ++i) orig_kf_box[i] = src_box[i];

    g_trk.active         = 1u;
    if (!was_same || g_trk.trk_id == 0u) {
        g_trk.trk_id  = g_next_trk_id++;
        if (g_next_trk_id == 0u) g_next_trk_id = 1u;
        g_trk.kf_hits = 1u;
    } else if (g_trk.kf_hits < 1000u) {
        ++g_trk.kf_hits;
    }
    g_trk.class_id       = det->class_id;
    g_trk.af_kind        = sel->af_kind;
    g_trk.score          = det->head_valid ? det->head_score : det->body_score;
    g_trk.l1_w           = l1_w;
    g_trk.l1_h           = l1_h;
    for (int i = 0; i < 4; ++i) g_trk.box[i] = orig_kf_box[i];
    g_trk.inter_frames   = 0u;
    g_trk.miss_keyframes = 0u;
    g_trk.miss_streak    = 0u;

    i32 kf_cx = (i32)((orig_kf_box[0] + orig_kf_box[2]) / 2u);
    i32 kf_cy = (i32)((orig_kf_box[1] + orig_kf_box[3]) / 2u);
    if (sel->guide_valid) {
        g_trk.guide_valid = 1u;
        g_trk.guide_off_x = (i16)((i32)sel->guide_l1_x - kf_cx);
        g_trk.guide_off_y = (i16)((i32)sel->guide_l1_y - kf_cy);
    } else {
        g_trk.guide_valid = 0u;
        g_trk.guide_off_x = 0;
        g_trk.guide_off_y = 0;
    }

    if (det->part_aux_valid) {
        g_trk.part_aux_valid = 1u;
        g_trk.part_aux_score = det->part_aux_score;
        g_trk.part_off_x     = (i16)((i32)det->part_aux_l1_x - kf_cx);
        g_trk.part_off_y     = (i16)((i32)det->part_aux_l1_y - kf_cy);
    } else {
        g_trk.part_aux_valid = 0u;
        g_trk.part_aux_score = 0;
        g_trk.part_off_x     = 0;
        g_trk.part_off_y     = 0;
    }

    if (det->eye_valid) {
        g_trk.eye_valid    = 1u;
        g_trk.eye_score    = det->eye_score;
        g_trk.eye_off_l0_x = (i16)((i32)det->eye_l0_x - kf_cx * 2);
        g_trk.eye_off_l0_y = (i16)((i32)det->eye_l0_y - kf_cy * 2);
    } else {
        g_trk.eye_valid    = 0u;
        g_trk.eye_score    = 0;
        g_trk.eye_off_l0_x = 0;
        g_trk.eye_off_l0_y = 0;
    }

    /* Extract fresh Y+U+V template from the exact keyframe YOLO ran on */
    tracker_extract_tpl_ex(kf_yc, 1, stride, l1_w, l1_h, orig_kf_box, &g_trk, 0);

    /* 48-frame trajectory ring propagation when YOLO finished for an earlier frame kf_seq < cur_seq! */
    if (cur_seq > kf_seq) {
        i32 pdx = 0, pdy = 0;
        u32 psteps = 0u;
        if (nc_ok && was_same && nc_id==g_trk.trk_id && nc_epoch==g_track_epoch &&
            photo.epoch && v10.kf_tick>=nc_origin && v10.kf_tick<v10.last_tick) {
            int us=(int)((v10.kf_tick-nc_origin)/2),s=photo.seq-1;
            while(s>=0 && photo.seq-s<=63 && photo.ring[s&63].us!=us)--s;
            Box detbox={kf_cx,kf_cy,orig_kf_box[2]-orig_kf_box[0],orig_kf_box[3]-orig_kf_box[1]},projected;
            if(correct(&photo,g_yc_cur,&detbox,photo.epoch,s,us,NCC_PREVIEW,&projected)!=1)return 0;
            nc_trace|=1u<<12;
            tracker_shift_box(&g_trk,projected.x-kf_cx,projected.y-kf_cy);
            ++g_st.traj_propagations;
        } else if (hist_ring_propagate(kf_seq, cur_seq, g_track_epoch, (int)was_same, &pdx, &pdy, &psteps)) {
            tracker_shift_box(&g_trk, pdx, pdy);
            ++g_st.traj_propagations;
        }
        int snapped=0;
        /* Final local Y+U+V snap on g_cur_y/u/v around propagated center (with flat-sky guard!) */
        if (g_trk.tpl_valid) {
            i32 prop_cx = (i32)((g_trk.box[0] + g_trk.box[2]) / 2u);
            i32 prop_cy = (i32)((g_trk.box[1] + g_trk.box[3]) / 2u);
            i32 mcx = prop_cx, mcy = prop_cy;
            u32 mad = 255u, cand_c = 0u, cand_uvc = 0u;
            if (tracker_match_center_yuv(g_cur_y, l1_w, l1_h, &g_trk,
                                         prop_cx, prop_cy, 12, 10,
                                         &mcx, &mcy, &mad, &cand_c, &cand_uvc) &&
                mad <= 44u && (cand_c >= 5u || cand_uvc >= 4u) &&
                (cand_c * 3u >= g_trk.tpl_contrast || cand_uvc >= 4u)) {
                tracker_shift_box(&g_trk, mcx - prop_cx, mcy - prop_cy);
                snapped=1;
            }
        }
        if (!snapped) return 0; /* Never learn a new template from an unconfirmed background. */
        /* Refresh template on current live YUV frame for subsequent 60 Hz steps */
        tracker_extract_tpl_ex(g_cur_y, 0, l1_w, l1_w, l1_h, g_trk.box, &g_trk, 0);
    }

    /* Gentle box-size smoothing when re-anchoring the same nearby subject (eliminates box breathing!) */
    i32 new_cx = (i32)((g_trk.box[0] + g_trk.box[2]) / 2u);
    i32 new_cy = (i32)((g_trk.box[1] + g_trk.box[3]) / 2u);
    if (was_same && old_bw >= 8 && old_bh >= 8 &&
        iabs_s32(new_cx - old_cx) <= 28 && iabs_s32(new_cy - old_cy) <= 28) {
        i32 nbw = (i32)(g_trk.box[2] - g_trk.box[0]);
        i32 nbh = (i32)(g_trk.box[3] - g_trk.box[1]);
        i32 sbw = (old_bw + nbw) / 2;
        i32 sbh = (old_bh + nbh) / 2;
        i32 nx0 = iclamp_s32(new_cx - sbw / 2, 0, (i32)l1_w - sbw);
        i32 ny0 = iclamp_s32(new_cy - sbh / 2, 0, (i32)l1_h - sbh);
        g_trk.box[0] = (u16)nx0;
        g_trk.box[1] = (u16)ny0;
        g_trk.box[2] = (u16)(nx0 + sbw);
        g_trk.box[3] = (u16)(ny0 + sbh);
    } else if (!was_same) {
        g_trk.vx = 0;
        g_trk.vy = 0;
    }
    photo.epoch=0;
    if(nc_ok && l1_h==213 && l1_w==320) {
        Box b={new_cx,new_cy,g_trk.box[2]-g_trk.box[0],g_trk.box[3]-g_trk.box[1]};
        nc_id=g_trk.trk_id;nc_epoch=g_track_epoch;nc_origin=v10.last_tick;
        seed(&photo,g_yc_cur,&b,1,0,0,2);
    }
    return 1;
}

/* Advance tracker on a live 60 Hz inter-frame with global pan + Y+U+V color + FB consistency!
 * Returns:  1 = verified match, 0 = transient miss (allow bounded inertial coast), -1 = flat-sky hard reject */
static int tracker_step_interframe(u32 l1_w, u32 l1_h, i16 gx, i16 gy, u32 max_mad,
                                   i16 *out_dx, i16 *out_dy) {
    *out_dx = 0;
    *out_dy = 0;
    if (!g_trk.active || g_trk.l1_w != l1_w || g_trk.l1_h != l1_h) return 0;
    /* Do not turn a count of coordinator iterations into a shooting timeout.
       Extended operation still needs fresh pixels on every step. */
    if (hold.id ? !subject_continuous() : g_trk.inter_frames>=45u) {
        lock_event|=LOCK_TIMEOUT;
        return -1;
    }
    if (hold.id && g_trk.inter_frames>=45u) lock_event|=LOCK_BRIDGE;

    u64 t0 = clock_ns(CLOCK_MONOTONIC);
    i32 cur_cx = (i32)((g_trk.box[0] + g_trk.box[2]) / 2u);
    i32 cur_cy = (i32)((g_trk.box[1] + g_trk.box[3]) / 2u);
    if(nc_ok && l1_h==213 && photo.epoch && nc_id==g_trk.trk_id && nc_epoch==g_track_epoch) {
        if(v10.last_tick<nc_origin || v10.last_tick-nc_origin>2000000ull ||
           (v10.last_tick-nc_origin)/2>(u64)photo.us+50000u) {
            if (v10.mode) return -1;
            photo.epoch=0; lock_event|=LOCK_NCC_FB;
            goto verify_yuv;
        }
        nc_trace|=1u<<10;
        int q=step(&photo,0,g_yc_cur,photo.seq+1,(int)((v10.last_tick-nc_origin)/2));
        g_st.last_track_us=(u32)((clock_ns(CLOCK_MONOTONIC)-t0)/1000ull);
        if(q<=0){
            ++g_st.fb_rejects;
            SubjectLook patch;
            if(hold.id && subject_sample(&patch) && patch.texture<2 && hold.ref.texture>=6) return -1;
            return q<0?-1:0;
        }
        nc_trace|=1u<<11;
        i32 dx=photo.b.x-cur_cx,dy=photo.b.y-cur_cy;
        tracker_shift_box(&g_trk,dx,dy);
        g_trk.vx=(i16)iclamp_s32(velocity_filter(g_trk.vx,dx-gx),-12,12);
        g_trk.vy=(i16)iclamp_s32(velocity_filter(g_trk.vy,dy-gy),-12,12);
        g_trk.miss_streak=0;++g_trk.inter_frames;++g_st.tracker_updates;
        *out_dx=dx;*out_dy=dy;return 1;
    }
    verify_yuv: ;
    i32 pred_cx = cur_cx + (i32)gx + v10_predict(g_trk.vx);
    i32 pred_cy = cur_cy + (i32)gy + v10_predict(g_trk.vy);

    i32 mcx = cur_cx, mcy = cur_cy;
    u32 mad = 255u, cand_contrast = 0u, cand_uv_contrast = 0u;
    int matched = tracker_match_center_yuv(g_cur_y, l1_w, l1_h, &g_trk,
                                           pred_cx, pred_cy, 12, 10,
                                           &mcx, &mcy, &mad, &cand_contrast, &cand_uv_contrast);
    u64 t1 = clock_ns(CLOCK_MONOTONIC);
    g_st.last_track_us = (u32)((t1 - t0) / 1000ull);

    if (!matched) return 0;

    /* Guard 1a: Truly uniform blank sky -> instant hard reject (prevents drifting onto empty sky!) */
    if (cand_contrast < 2u && cand_uv_contrast < 2u) {
        ++g_st.fb_rejects;
        return -1;
    }

    /* Guard 1b: Sudden contrast drop (e.g. brief lens focus rack or motion blur) -> transient coast! */
    if ((cand_contrast < 5u && cand_uv_contrast < 4u) ||
        (g_trk.tpl_contrast >= 9u && cand_contrast * 3u < g_trk.tpl_contrast && cand_uv_contrast < 4u)) {
        ++g_st.fb_rejects;
        return 0;
    }

    if (mad > max_mad) {
        return 0;
    }

    /* Guard 2: Forward-backward consistency check against g_prev_y */
    if (g_prev_y_valid && g_prev_y_w == l1_w && g_prev_y_h == l1_h) {
        if (!tracker_verify_backward_y(g_cur_y, g_prev_y, l1_w, l1_h, &g_trk, cur_cx, cur_cy, mcx, mcy)) {
            ++g_st.fb_rejects;
            return 0; /* transient FB jitter -> short-miss coast instead of instant blackout! */
        }
    }

    i32 dx = mcx - cur_cx;
    i32 dy = mcy - cur_cy;
    tracker_shift_box(&g_trk, dx, dy);
    i32 rel_dx = dx - (i32)gx;
    i32 rel_dy = dy - (i32)gy;
    g_trk.vx = (i16)iclamp_s32(velocity_filter(g_trk.vx,rel_dx), -12, 12);
    g_trk.vy = (i16)iclamp_s32(velocity_filter(g_trk.vy,rel_dy), -12, 12);
    g_trk.miss_streak = 0u;
    ++g_trk.inter_frames;
    ++g_st.tracker_updates;
    *out_dx = (i16)dx;
    *out_dy = (i16)dy;

    /* Gentle appearance adaptation ONLY on tight, high-contrast verified locks */
    if (mad <= 18u && (cand_contrast >= 6u || cand_uv_contrast >= 5u)) {
        tracker_extract_tpl_ex(g_cur_y, 0, l1_w, l1_w, l1_h, g_trk.box, &g_trk, 1);
    }
    return 1;
}

static void tracker_build_det(P1DetResult *out) {
    memset(out, 0, sizeof(*out));
    out->class_id = g_trk.class_id;
    u16 cx = (u16)((g_trk.box[0] + g_trk.box[2]) / 2u);
    u16 cy = (u16)((g_trk.box[1] + g_trk.box[3]) / 2u);
    if (g_trk.af_kind == P1S3_TGT_HEAD) {
        out->head_valid = 1u;
        out->head_score = g_trk.score;
        out->head_x = cx;
        out->head_y = cy;
        for (int i = 0; i < 4; ++i) out->head_box_l1[i] = g_trk.box[i];
    } else {
        out->body_valid = 1u;
        out->body_score = g_trk.score;
        out->body_x = cx;
        out->body_y = cy;
        for (int i = 0; i < 4; ++i) out->body_box_l1[i] = g_trk.box[i];
    }
    if (g_trk.guide_valid) {
        out->guide_hint_valid = 1u;
        out->guide_hint_l1_x = (u16)iclamp_s32((i32)cx + (i32)g_trk.guide_off_x, 0, (i32)g_trk.l1_w - 1);
        out->guide_hint_l1_y = (u16)iclamp_s32((i32)cy + (i32)g_trk.guide_off_y, 0, (i32)g_trk.l1_h - 1);
    }
    if (g_trk.part_aux_valid) {
        u16 px = (u16)iclamp_s32((i32)cx + (i32)g_trk.part_off_x, (i32)g_trk.box[0], (i32)g_trk.box[2] - 1);
        u16 py = (u16)iclamp_s32((i32)cy + (i32)g_trk.part_off_y, (i32)g_trk.box[1], (i32)g_trk.box[3] - 1);
        out->part_aux_valid = 1u;
        out->part_aux_score = g_trk.part_aux_score;
        out->part_aux_l1_x  = px;
        out->part_aux_l1_y  = py;
        i32 ax0 = iclamp_s32((i32)px - 7, 0, (i32)g_trk.l1_w - 14);
        i32 ay0 = iclamp_s32((i32)py - 7, 0, (i32)g_trk.l1_h - 14);
        out->part_aux_box_l1[0] = (u16)ax0;
        out->part_aux_box_l1[1] = (u16)ay0;
        out->part_aux_box_l1[2] = (u16)(ax0 + 14);
        out->part_aux_box_l1[3] = (u16)(ay0 + 14);
    }
    if (g_trk.eye_valid) {
        u32 l0_w = g_trk.l1_w * 2u;
        u32 l0_h = g_trk.l1_h * 2u;
        i32 bx0 = (i32)g_trk.box[0] * 2;
        i32 by0 = (i32)g_trk.box[1] * 2;
        i32 bx1 = (i32)g_trk.box[2] * 2;
        i32 by1 = (i32)g_trk.box[3] * 2;
        i32 ex = iclamp_s32((i32)cx * 2 + (i32)g_trk.eye_off_l0_x, bx0, bx1 - 1);
        i32 ey = iclamp_s32((i32)cy * 2 + (i32)g_trk.eye_off_l0_y, by0, by1 - 1);
        out->eye_valid = 1u;
        out->eye_score = g_trk.eye_score;
        out->eye_l0_x  = (u16)ex;
        out->eye_l0_y  = (u16)ey;
        i32 ex0 = iclamp_s32(ex - 12, 0, (i32)l0_w - 24);
        i32 ey0 = iclamp_s32(ey - 12, 0, (i32)l0_h - 24);
        out->eye_box_l0[0] = (u16)ex0;
        out->eye_box_l0[1] = (u16)ey0;
        out->eye_box_l0[2] = (u16)(ex0 + 24);
        out->eye_box_l0[3] = (u16)(ey0 + 24);
    }
}

/* ==================== Persistent Futex-Parked 3T Worker Pool + Async YOLO Thread ==================== */

static void *worker_thread_fn(void *arg) {
    u32 tid = (u32)(uintptr_t)arg;
    lower_worker_prio(g_test_mode);
    u32 seen = 0u;
    for (;;) {
        u32 g = __atomic_load_n(&g_pool_gen, __ATOMIC_ACQUIRE);
        while (g == seen && !__atomic_load_n(&g_pool_stop, __ATOMIC_ACQUIRE)) {
            futex_wait(&g_pool_gen, seen);
            g = __atomic_load_n(&g_pool_gen, __ATOMIC_ACQUIRE);
        }
        if (__atomic_load_n(&g_pool_stop, __ATOMIC_ACQUIRE)) break;
        seen = g;
        if (local_pool) a1f_worker(&local_job,tid); else p1_det_worker(tid);
        __atomic_fetch_add(&g_pool_done_cnt, 1u, __ATOMIC_RELEASE);
    }
    return 0;
}

static void run_model_frame(void) {
    if (!g_pool_active) {
        if (local_pool) a1f_serial(&local_job); else p1_det_serial();
        return;
    }
    __atomic_store_n(&g_pool_done_cnt, 0u, __ATOMIC_RELEASE);
    __atomic_fetch_add(&g_pool_gen, 1u, __ATOMIC_RELEASE);
    futex_wake_all(&g_pool_gen);
    if (local_pool) a1f_worker(&local_job,0); else p1_det_worker(0u);
    while (__atomic_load_n(&g_pool_done_cnt, __ATOMIC_ACQUIRE) < 2u) {
        __asm__ volatile("yield" ::: "memory");
    }
}

/* Run Stage-2 96x96 L0 eye/part refiner with transparent lossless pre-rotation & inverse mapping. */
static int run_l0_crop_stage2(const u8 *crop_buf, u32 ox, u32 oy,
                              u32 l0_w, u32 l0_h, u32 rot,
                              P1DetResult *inout_det, u32 *out_infer_us) {
    if (out_infer_us) *out_infer_us = 0u;
    if (!crop_buf || !inout_det) return 0;
    const u8 *src = crop_buf;
    if (rot != 0u && rot <= 3u) {
        if (!uyvy_rotate_square(crop_buf, P1_L0_CROP_W, rot, g_rot_l0_crop)) return 0;
        src = g_rot_l0_crop;
    }
    if (p1_det_prepare_l0_crop(src, P1_L0_CROP_W, P1_L0_CROP_H) != 0) return 0;
    u64 ti0 = clock_ns(CLOCK_MONOTONIC);
    run_model_frame();
    u64 ti1 = clock_ns(CLOCK_MONOTONIC);
    if (out_infer_us) *out_infer_us = (u32)((ti1 - ti0) / 1000ull);
    if (rot == 0u || rot > 3u) {
        return p1_det_collect_l0_crop(ox, oy, l0_w, l0_h, inout_det);
    }

    P1DetResult tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.class_id = inout_det->class_id;
    int raw_bits = p1_det_collect_l0_crop(0u, 0u, P1_L0_CROP_W, P1_L0_CROP_H, &tmp);
    if (raw_bits == 0) return 0;

    i32 bx0 = 0, by0 = 0, bx1 = (i32)l0_w, by1 = (i32)l0_h;
    if (inout_det->body_valid && l0_w >= 320u && l0_h >= 240u) {
        bx0 = (i32)inout_det->body_box_l1[0] * 2;
        by0 = (i32)inout_det->body_box_l1[1] * 2;
        bx1 = (i32)inout_det->body_box_l1[2] * 2;
        by1 = (i32)inout_det->body_box_l1[3] * 2;
    }

    int refined_bits = 0;
    if ((raw_bits & 2) && tmp.part_aux_valid) {
        u16 ux = rot_clamp_u16((i32)tmp.part_aux_l1_x * 2 + 1, 0, (i32)P1_L0_CROP_W - 1);
        u16 uy = rot_clamp_u16((i32)tmp.part_aux_l1_y * 2 + 1, 0, (i32)P1_L0_CROP_H - 1);
        u16 sx = 0u, sy = 0u;
        rot_inv_pt_square(P1_L0_CROP_W, rot, ux, uy, &sx, &sy);
        i32 px = (i32)ox + (i32)sx;
        i32 py = (i32)oy + (i32)sy;
        if (px >= bx0 && px < bx1 && py >= by0 && py < by1 &&
            px >= 0 && px < (i32)l0_w && py >= 0 && py < (i32)l0_h) {
            u32 l1_w = l0_w / 2u, l1_h = l0_h / 2u;
            inout_det->part_aux_valid = 1u;
            inout_det->part_aux_score = tmp.part_aux_score;
            inout_det->part_aux_l1_x  = rot_clamp_u16(px / 2, 0, (i32)l1_w - 1);
            inout_det->part_aux_l1_y  = rot_clamp_u16(py / 2, 0, (i32)l1_h - 1);
            rot_make_box_14(inout_det->part_aux_l1_x, inout_det->part_aux_l1_y,
                            l1_w, l1_h, inout_det->part_aux_box_l1);
            if (p1_det_class_has_eye(inout_det->class_id)) {
                inout_det->guide_hint_valid = 1u;
                inout_det->guide_hint_l1_x  = inout_det->part_aux_l1_x;
                inout_det->guide_hint_l1_y  = inout_det->part_aux_l1_y;
            }
            refined_bits |= 2;
        }
    }
    if ((raw_bits & 1) && tmp.eye_valid) {
        u16 sx = 0u, sy = 0u;
        rot_inv_pt_square(P1_L0_CROP_W, rot, tmp.eye_l0_x, tmp.eye_l0_y, &sx, &sy);
        i32 ex = (i32)ox + (i32)sx;
        i32 ey = (i32)oy + (i32)sy;
        if (ex >= bx0 && ex < bx1 && ey >= by0 && ey < by1 &&
            ex >= 0 && ex < (i32)l0_w && ey >= 0 && ey < (i32)l0_h) {
            inout_det->eye_valid = 1u;
            inout_det->eye_score = tmp.eye_score;
            inout_det->eye_l0_x  = (u16)ex;
            inout_det->eye_l0_y  = (u16)ey;
            i32 ex0 = ex - 12, ey0 = ey - 12, ex1 = ex + 12, ey1 = ey + 12;
            if (ex0 < 0) { ex1 -= ex0; ex0 = 0; }
            if (ey0 < 0) { ey1 -= ey0; ey0 = 0; }
            if (ex1 > (i32)l0_w) { ex0 -= (ex1 - (i32)l0_w); ex1 = (i32)l0_w; }
            if (ey1 > (i32)l0_h) { ey0 -= (ey1 - (i32)l0_h); ey1 = (i32)l0_h; }
            inout_det->eye_box_l0[0] = rot_clamp_u16(ex0, 0, (i32)l0_w - 8);
            inout_det->eye_box_l0[1] = rot_clamp_u16(ey0, 0, (i32)l0_h - 8);
            inout_det->eye_box_l0[2] = rot_clamp_u16(ex1, (i32)inout_det->eye_box_l0[0] + 8, (i32)l0_w);
            inout_det->eye_box_l0[3] = rot_clamp_u16(ey1, (i32)inout_det->eye_box_l0[1] + 8, (i32)l0_h);
            refined_bits |= 1;
        }
    }
    return refined_bits;
}

#include "local_apply.h"
__attribute__((used,noinline)) static u32 local_run(u32 cls) {
    u32 n=local_side;
    if (n<48 || n>96 || (n&7)) return 0;
    u32 off=(96-n)/2*194;
    const u8 *crop_src = g_infer_l0_crop;
    if (g_infer_orient != 0u && g_infer_orient <= 3u) {
        if (!uyvy_rotate_square(g_infer_l0_crop, P1_L0_CROP_W, g_infer_orient, g_rot_l0_crop)) return 0;
        crop_src = g_rot_l0_crop;
    }
    if (!cls || cls>=8 || cls!=local_owner || a1f_prepare(&local_job,local_weights,local_arena,
        sizeof(local_arena),crop_src+off,P1_L0_CROP_BYTES-off,n,n,96,1u<<local_class[cls])) return 0;
    local_pool=1;
    run_model_frame();
    local_pool=0;
    u32 cnt = a1f_results(&local_job,local_result,1);
    if (cnt > 0u && g_infer_orient != 0u && g_infer_orient <= 3u) {
        i32 sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
        rot_inv_box_square(n, g_infer_orient,
                           (i32)local_result[0].x0, (i32)local_result[0].y0,
                           (i32)local_result[0].x1, (i32)local_result[0].y1,
                           &sx0, &sy0, &sx1, &sy1);
        local_result[0].x0 = (u32)iclamp_s32(sx0, 0, (i32)n);
        local_result[0].y0 = (u32)iclamp_s32(sy0, 0, (i32)n);
        local_result[0].x1 = (u32)iclamp_s32(sx1, 0, (i32)n);
        local_result[0].y1 = (u32)iclamp_s32(sy1, 0, (i32)n);
    }
    return cnt;
}
static void *infer_master_thread_fn(void *arg) {
    (void)arg;
    lower_worker_prio(g_test_mode);
    u32 seen = 0u;
    for (;;) {
        u32 g = __atomic_load_n(&g_async_gen, __ATOMIC_ACQUIRE);
        while (g == seen && !__atomic_load_n(&g_pool_stop, __ATOMIC_ACQUIRE)) {
            futex_wait(&g_async_gen, seen);
            g = __atomic_load_n(&g_async_gen, __ATOMIC_ACQUIRE);
        }
        if (__atomic_load_n(&g_pool_stop, __ATOMIC_ACQUIRE)) break;
        seen = g;
        mb.start=clock_ns(CLOCK_MONOTONIC);

        if (g_infer_is_spec_local==2) {
            u64 start=clock_ns(CLOCK_MONOTONIC);
            g_infer_local_refined=local_run(g_infer_cls);
            g_infer_us=(u32)((clock_ns(CLOCK_MONOTONIC)-start)/1000ull);
        } else if (g_infer_is_spec_local) {
            /* Track A-v8 Fast Locked L0 96x96 Local Eye Boost (~10.5 ms on 3xA35!) */
            g_infer_local_refined = (u32)run_l0_crop_stage2(
                g_infer_l0_crop, g_infer_local_ox, g_infer_local_oy,
                g_infer_tele_l0_w, g_infer_tele_l0_h, g_infer_orient,
                &g_infer_res, &g_infer_us);
        } else {
            const u8 *in_ptr = g_infer_yc;
            u32 in_bytes = g_infer_req_bytes;
            u32 in_stride = g_infer_stride;
            if (g_infer_is_l0_tele) {
                u32 byte_off = 2u * g_infer_tele_ox;
                if (byte_off < in_bytes) {
                    in_ptr   += byte_off;
                    in_bytes -= byte_off;
                }
            }
            u32 job_rot = (g_infer_orient <= 3u) ? g_infer_orient : 0u;
            u32 job_wx0 = g_infer_rot_wx0;
            int rot_ok = 1;
            if (job_rot != 0u) {
                rot_ok = uyvy_rotate_rect(in_ptr, in_stride, g_infer_w, g_infer_h, job_rot, job_wx0, g_infer_rot_yc);
                if (rot_ok) {
                    in_ptr = g_infer_rot_yc;
                    in_stride = g_infer_w;
                    in_bytes = g_infer_w * g_infer_h * 2u;
                }
            }
            if (rot_ok && p1_det_prepare_l1_ex(g_active_model_ptr, in_ptr, in_bytes,
                                               g_infer_w, g_infer_h, in_stride, g_infer_mask) == 0) {
                u64 ti0 = clock_ns(CLOCK_MONOTONIC);
                run_model_frame();
                u64 ti1 = clock_ns(CLOCK_MONOTONIC);
                g_infer_us = (u32)((ti1 - ti0) / 1000ull);
                u16 pcx = g_infer_prev_cx, pcy = g_infer_prev_cy;
                u16 rx0 = g_infer_area_roi_x0, ry0 = g_infer_area_roi_y0;
                u16 rx1 = g_infer_area_roi_x1, ry1 = g_infer_area_roi_y1;
                u16 rcx = g_infer_area_roi_cx, rcy = g_infer_area_roi_cy;
                if (job_rot != 0u) {
                    if (g_infer_has_prev) rot_fwd_pt_rect(g_infer_w, g_infer_h, job_rot, job_wx0, pcx, pcy, &pcx, &pcy);
                    if (g_infer_area_roi_on) {
                        rot_fwd_box_rect(g_infer_w, g_infer_h, job_rot, job_wx0, rx0, ry0, rx1, ry1, &rx0, &ry0, &rx1, &ry1);
                        rot_fwd_pt_rect(g_infer_w, g_infer_h, job_rot, job_wx0, rcx, rcy, &rcx, &rcy);
                    }
                }
                p1_det_set_area_roi(g_infer_area_roi_on, rx0, ry0, rx1, ry1, rcx, rcy);
                p1_det_collect_l1_ex(g_infer_cls, g_infer_w, g_infer_h,
                                     g_infer_has_prev, g_infer_prev_cls, pcx, pcy,
                                     &g_infer_res);
                p1_det_set_area_roi(0, 0u, 0u, 0u, 0u, 0u, 0u);
                if (job_rot != 0u) {
                    det_unrotate_l1(&g_infer_res, g_infer_w, g_infer_h, job_rot, job_wx0);
                }
                if (g_infer_is_l0_tele) {
                    tele_filter(&g_infer_res,g_infer_tele_ox,g_infer_tele_oy,g_infer_h);
                    p1_det_remap_l0_crop_to_l1(&g_infer_res, g_infer_tele_ox, g_infer_tele_oy,
                                               g_infer_tele_l0_w, g_infer_tele_l0_h,
                                               g_infer_w, g_infer_h);
                }
            } else {
                memset(&g_infer_res, 0, sizeof(g_infer_res));
                g_infer_us = 0u;
            }
        }
        mb.failed=(g_infer_us==0);
        mb_done(clock_ns(CLOCK_MONOTONIC));
        __atomic_store_n(&g_async_state, 2u, __ATOMIC_RELEASE);
    }
    return 0;
}

static void pool_start(void) {
    g_pool_active = 0u;
    g_infer_active = 0u;
    g_pool_gen = 0u; g_pool_stop = 0u; g_pool_done_cnt = 0u;
    g_async_gen = 0u; g_async_state = 0u;
    if (g_test_mode) return;
    pthread_create_fn pc = (pthread_create_fn)dlsym(RTLD_DEFAULT, "pthread_create");
    g_pjoin = (pthread_join_fn)dlsym(RTLD_DEFAULT, "pthread_join");
    if (!pc || !g_pjoin) return;
    if (pc(&g_worker_tid[0], 0, worker_thread_fn, (void *)(uintptr_t)1u) != 0) return;
    if (pc(&g_worker_tid[1], 0, worker_thread_fn, (void *)(uintptr_t)2u) != 0) {
        __atomic_store_n(&g_pool_stop, 1u, __ATOMIC_RELEASE);
        futex_wake_all(&g_pool_gen);
        g_pjoin(g_worker_tid[0], 0);
        return;
    }
    g_pool_active = 1u;
    if (pc(&g_infer_tid, 0, infer_master_thread_fn, 0) == 0) {
        g_infer_active = 1u;
    }
    g_st.flags |= (1u << 6);
}

static void pool_stop(void) {
    if (!g_pool_active && !g_infer_active) {
        g_st.flags |= (1u << 5);
        return;
    }
    __atomic_store_n(&g_pool_stop, 1u, __ATOMIC_RELEASE);
    futex_wake_all(&g_async_gen);
    futex_wake_all(&g_pool_gen);
    if (g_infer_active && g_pjoin) {
        g_pjoin(g_infer_tid, 0);
        g_infer_active = 0u;
    }
    futex_wake_all(&g_pool_gen);
    if (g_pool_active && g_pjoin) {
        g_pjoin(g_worker_tid[0], 0);
        g_pjoin(g_worker_tid[1], 0);
        g_pool_active = 0u;
    }
    g_st.flags |= (1u << 5);
}

/* ==================== Unified Menu Callbacks (invoked by unified_bus.c) ==================== */
u32  uai_get_enabled(void)        { return g_ai_enabled; }
u32  uai_get_menu_mode(void)      { return g_menu_mode; }
u32  uai_get_avail_mask(void)     { return g_avail_class_mask; }
int  uai_has_all_model(void)      { return (g_all_loaded != 0u) ? 1 : 0; }
u32  uai_get_fast_avail_mask(void){ return 0u; }
u32 uai_get_fast_mode(void) {return __atomic_load_n(&requested_profile,__ATOMIC_ACQUIRE);}
u32 uai_get_interp(void) {return __atomic_load_n(&requested_interp,__ATOMIC_ACQUIRE);}
void uai_toggle_interp(void) {__atomic_store_n(&requested_interp,!uai_get_interp(),__ATOMIC_RELEASE);}
u32 uai_get_ftdmf_enabled(void) { return __atomic_load_n(&g_ftdmf_enabled, __ATOMIC_ACQUIRE) ? 1u : 0u; }
void uai_set_ftdmf_enabled(u32 on) {
    __atomic_store_n(&g_ftdmf_enabled, on ? 1u : 0u, __ATOMIC_RELEASE);
    ftdmf_sync_to_cp();
}
int uai_has_large(void) {
    u32 c=menu_mode_to_p1_class(g_menu_mode);
    return g_menu_mode>=MENU_BIRD && g_menu_mode<MENU_TRAIN && c<8 && (g_spec_avail_mask&(1u<<c));
}
void uai_request_profile(u32 p){
 if(!p||(p==2u&&uai_has_large()))__atomic_store_n(&requested_profile,p,__ATOMIC_RELEASE);
}
void uai_cycle_profile(int forward) {
    (void)forward;
    u32 p=(uai_get_fast_mode()==2u || !uai_has_large()) ? 0u : 2u;
    __atomic_store_n(&requested_profile,p,__ATOMIC_RELEASE);
}
u32  uai_get_rt_enabled(void)     { return g_rt_enabled; }
u32  uai_get_face_prio_warn(void) { return (g_st.prop_face_prio != 0u && g_st.prop_face_prio != 0xFFFFFFFFu) ? 1u : 0u; }
int uai_r6_ready(void){
        return g_cp_installed_mask==0x1ffu && g_cp_h10_installed && g_cp_h10_install_rc==0 &&
            g_cp_ftdmf_hooks_mask==FTDMF_HOOK_MASK && g_cp_h10_l2_flipped;
    }
int  uai_needs_dma_bus(void)      { return uptp_is_pc_remote_active() || g_cp_h10_installed || (g_ai_booted && (g_ai_models_present || g_deferred_card_load || g_avail_class_mask != 0u)) ? 1 : 0; }

#if ENABLE_PTP_TURBO
void uai_turbo_get_cam_diag(u32 *out_cp_ready, u32 *out_af_in_focus, u32 *out_s1_s2,
                            u32 *out_focus_info, u32 *out_orient) {
    if (out_cp_ready) *out_cp_ready = (g_cp_installed_mask == 0x1FFu) ? 1u : 0u;
    if (out_af_in_focus || out_s1_s2 || out_focus_info || out_orient) {
        u32 subj     = rd_prop_u32(PROP_SUBJ_DET_RVA);
        u32 foc_dial = rd_prop_u32(PROP_FOCUS_MODE_DIAL_RVA);
        u32 af_lock  = rd_prop_u32(PROP_AF_LOCK_STATUS_RVA);
        u32 af_win   = rd_prop_u32(PROP_AF_WINDOW_TYPE_RVA);
        u32 af_foc   = rd_prop_u32(PROP_AF_FOCUSING_STAT_RVA);
        u32 shoot    = rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA);
        int s1_now   = (read_key_idx(g_idx_s1) || read_af_on_logical()) ? 1 : 0;
        int sh_now   = (shoot != 0u && shoot != 0xFFFFFFFFu) ? 1 : 0;
        if (out_s1_s2) *out_s1_s2 = (s1_now || sh_now) ? 1u : 0u;
        if (out_af_in_focus) {
            *out_af_in_focus = (af_win != 2u && af_lock == 1u &&
                                (s1_now || sh_now || af_foc == 1u || af_foc == 2u)) ? 1u : 0u;
        }
        if (out_focus_info) *out_focus_info = ((foc_dial & 0xFFu) << 8) | (subj & 0xFFu);
        if (out_orient) *out_orient = read_cam_orient();
    }
}
#endif

void uai_probe_card_now(void) {
    if(!g_test_mode){__atomic_store_n(&g_ai_reprobe_req,1,__ATOMIC_RELEASE);return;}
    if (!uprecap_is_busy()) {
        probe_available_classes();
        if (g_avail_class_mask != 0u) g_ai_models_present = 1u;
    }
}

static u32 menu_generation,applied_generation;
static void menu_changed(void){
    if(g_test_mode){tracker_reset();rt_policy_reset();return;}
    __atomic_add_fetch(&menu_generation,1,__ATOMIC_RELEASE);
}
void uai_on_menu_toggle_ai(u64 now_ns) {
    (void)now_ns;
    ++g_c3_press_local;
    g_st.c3_press_count = g_c3_press_local;
    g_ai_enabled = g_ai_enabled ? 0u : 1u;
    g_st.ai_enabled = g_ai_enabled;
    menu_changed();
}

void uai_on_menu_select_mode(u32 ai_mode_0_to_8, u32 cur_subj, u64 now_ns) {
    (void)now_ns;
    ++g_c3_press_local;
    g_st.c3_press_count = g_c3_press_local;
    g_menu_mode = (ai_mode_0_to_8 <= MENU_TRAIN) ? ai_mode_0_to_8 : MENU_AUTO;
    if(uai_get_fast_mode()==2 && !uai_has_large())
        __atomic_store_n(&requested_profile,0,__ATOMIC_RELEASE);
    g_st.custom_mode_idx = g_menu_mode;
    menu_changed();
    if (g_menu_mode == MENU_ALL || g_menu_mode == MENU_AUTO) {
        g_override_base_subj = 0xFFFFFFFFu;
        g_last_auto_subj = cur_subj;
    } else {
        g_override_base_subj = cur_subj;
    }
}

void uai_on_menu_toggle_fast(u64 now_ns) {
    (void)now_ns;
    ++g_c3_press_local;
    g_st.c3_press_count = g_c3_press_local;
    u32 p = (uai_get_fast_mode() == 2u || !uai_has_large()) ? 0u : 2u;
    __atomic_store_n(&requested_profile, p, __ATOMIC_RELEASE);
}

void uai_on_menu_toggle_rt(u64 now_ns) {
    (void)now_ns;
    ++g_c3_press_local;
    g_st.c3_press_count = g_c3_press_local;
    g_rt_enabled = g_rt_enabled ? 0u : 1u;
    g_st.rt_enabled = g_rt_enabled;
    if (!g_rt_enabled) h10_disarm_cp();
    if(g_test_mode)rt_policy_reset();else menu_changed();
}

__attribute__((used,noinline)) void uai_on_sony_subj_conflict_check(u32 cur_subj, u64 now_ns) {
    /* Only explicit AUTO follows the factory selector at model resolution. */
    (void)cur_subj; (void)now_ns;
}

/* ==================== Atomic Status File Publisher ==================== */

static void publish_status(int include_frames) {
    g_st.end_mono_ns     = clock_ns(CLOCK_MONOTONIC);
    uhud_get_stats(&g_st.hud_ui_ticks, &g_st.hud_draws, &g_st.hud_green_draws,
                   &g_st.hud_white_draws, &g_st.spec_part_hud_draws,
                   &g_st.hud_hides, &g_st.hud_rejects, &g_st.hud_invalidates,
                   &g_st.hud_canvas_wh);
    g_st.menu_opens          = umenu_get_opens();
    g_st.c3_press_count      = umenu_get_presses();
    g_st.spec_avail_mask     = g_spec_avail_mask;
    g_st.fast_mode_enabled   = uai_get_fast_mode()==1;
    g_st.fast_avail_mask     = g_fast_avail_mask;
    g_st.rt_enabled          = g_rt_enabled;
    g_st.rt_cp_af_applied    = g_cp_snap.rt.rt_af_applied;
    g_st.rt_cp_yc_applied    = g_cp_snap.rt.rt_yc_applied;
    g_st.rt_cp_yield_stock   = g_cp_snap.rt.rt_yield_stock;
    g_st.rt_cp_rejects       = g_cp_snap.rt.rt_rejects;
    g_st.ai_enabled    = g_ai_enabled;
    h10_read_telem_snap();
    h10_pack_status_tail(&g_cp_snap);
    g_st.cp_hdr_fnv32  = fnv1a_32((const u8 *)&g_cp_snap, sizeof(g_cp_snap));

    static const char tmp_path[] = "/tmp_wbshd/a1-p1-step3-status.tmp";
    static const char dst_path[] = "/tmp_wbshd/a1-p1-step3-status.bin";
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0);
    if (fd < 0) return;

    int ok = (write_all_fd((int)fd, &g_st, sizeof(g_st)) == 0 &&
              write_all_fd((int)fd, &g_cp_snap, sizeof(g_cp_snap)) == 0);
    if (ok && include_frames) {
        if (g_st.best_valid && g_st.best_bytes > 0u)
            ok = (write_all_fd((int)fd, g_best_yc, g_st.best_bytes) == 0);
        if (ok && g_st.peak_valid && g_st.peak_bytes > 0u)
            ok = (write_all_fd((int)fd, g_peak_yc, g_st.peak_bytes) == 0);
        /* Append only on full snapshots; preserve legacy header and image offsets. */
        if(ok)ok=write_all_fd((int)fd,&mb_log,sizeof(mb_log))==0;
        if (ok && shot_log.magic) ok = (write_all_fd((int)fd,&shot_log,sizeof(shot_log))==0);
        if (ok && pair_log.magic) ok = write_all_fd((int)fd,&pair_log,sizeof(pair_log))==0;
        if (ok && half_log.magic) ok = write_all_fd((int)fd,&half_log,sizeof(half_log))==0;
        if (ok) ok = (write_all_fd((int)fd, &perf11, sizeof(perf11)) == 0);
        if (ok) ok = (write_all_fd((int)fd, &small_log, sizeof(small_log)) == 0);
        if (ok) ok = (write_all_fd((int)fd, &press_log, sizeof(press_log)) == 0);
        if (ok) ok = (write_all_fd((int)fd, &v10_log, sizeof(v10_log)) == 0);
    }
    (void)sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    if (ok) {
        (void)sc6(SYS_renameat, AT_FDCWD, (i64)tmp_path, AT_FDCWD, (i64)dst_path, 0, 0);
    } else {
        (void)sc6(SYS_unlinkat, AT_FDCWD, (i64)tmp_path, 0, 0, 0, 0);
    }
}

/* ==================== Core Coordinator Lifecycle ==================== */

int uai_boot_init(u64 appfw_base, u64 libobj_base, int card_mode, int test_mode) {
    g_appfw_base = appfw_base;
    g_libobj_base = libobj_base;
    g_card_mode = card_mode ? 1 : 0;
    g_test_mode = test_mode ? 1 : 0;

    memset(&g_st, 0, sizeof(g_st));
    v10_init(); local_init(); stock_since=0;
    memset(&wide_motion,0,sizeof(wide_motion));
    rt_anchor_id=rt_anchor_tick=0;
    memset(&g_cp_snap, 0, sizeof(g_cp_snap));
    g_last_inferred_seq = 0u;
    g_peak_init = 0;
    g_last_detect_ns = 0ull;
    memset(&wide,0,sizeof(wide));pre_count=0;memset(&pair_log,0,sizeof(pair_log));memset(&half_log,0,sizeof(half_log));memset(&shot_log,0,sizeof(shot_log));
    g_cp_installed_mask = 0u;
    g_cp_l2_flipped = 0u;
    g_cp_h10_installed = 0u; g_cp_h10_l2_flipped = 0u; g_cp_h10_install_rc = 0;
    g_cp_h10_hook_restored = 0u; g_cp_h10_l2_restored = 0u; g_cp_h10_code_zero = 0u;
    g_cp_ftdmf_hooks_mask = 0u; g_cp_ftdmf_hooks_restored = 0u;
    __atomic_store_n(&g_ftdmf_enabled, 1u, __ATOMIC_RELEASE);
    g_h10_req_seq = 0u; g_h10_ap_reqs = 0u; g_h10_ap_disarms = 0u; g_h10_armed_on_cp = 0u;
    memset(&g_h10_telem_snap, 0, sizeof(g_h10_telem_snap));
    g_usb_seen_unplugged = (u32)(card_mode ? 1u : 0u);
    g_usb_unplug_ns = 0ull;
    g_prop_active_on_cp = 0u;
    g_loaded_model_class = P1S3_CLS_NONE;
    g_loaded_model_len = 0u;
    g_deferred_card_load = 0u;
    g_ai_models_present = 0u;
    g_card_drive_letter = 0u;
    g_all_loaded = 0u; g_all_len = 0u; g_all_src = 0u;
    g_fast_all_loaded = 0u; g_fast_all_len = 0u; g_fast_all_src = 0u;
    g_fast_avail_mask = 0u; g_fast_mode = 0u;
    memset(&mb,0,sizeof(mb));memset(&mb_log,0,sizeof(mb_log));mb_log.magic=0x32424d41u;
    applied_generation=menu_generation=0;protect_until=0;next_job_rt=0;
    next_job_large=active_large=active_interp=requested_interp=requested_profile=0;
    photo.epoch=0;
    g_rt_enabled = 1u; g_cur_rt_engaged = g_native_ui = 0u;
    memset(&g_rt_pol, 0, sizeof(g_rt_pol));
    g_next_trk_id = 1u;
    g_spec_avail_mask = 0u; g_spec_loaded_cls = P1S3_CLS_NONE; g_spec_loaded_fast = 0u;
    g_spec_body_len = 0u; g_spec_local_len = 0u; g_spec_local_loaded = 0u; g_spec_src = 0u;
    g_active_model_ptr = g_model_buf;
    g_post_unplug_card_probed = 0u;
    g_spec_local_burst_cnt = 0u;
    g_infer_is_spec_local = 0u; g_infer_local_ox = 0u; g_infer_local_oy = 0u; g_infer_local_refined = 0u;
    g_ai_enabled = 1u;
    g_menu_mode = MENU_AUTO;
    g_override_base_subj = 0xFFFFFFFFu;
    g_last_auto_subj = 0xFFFFFFFFu;
    g_avail_class_mask = 0u;
    g_c3_press_local = 0u;
    g_async_gen = 0u; g_async_state = 0u; g_infer_active = 0u;
    g_test_force_track_only = 0; g_test_async_sim_mode = 0; g_test_delayed_ready = 0; g_test_force_l0_tele = 0;
    g_cam_orient = 0u; g_infer_orient = 0u; g_infer_rot_wx0 = 0u; g_rot_scan_cnt = 0u; g_test_force_orient = -1;
    g_tele_dispatch_cnt = 0u; g_infer_is_l0_tele = 0u;
    memset(&g_area_roi, 0, sizeof(g_area_roi));
    g_area_roi_prev_rt_active = 0u;
    g_cur_af_in_focus = 0u;
    g_prev_y_valid = 0u; g_prev_y_w = 0u; g_prev_y_h = 0u;
    memset(g_hist_ring, 0, sizeof(g_hist_ring));
    g_hist_head = 0u; g_track_epoch = 1u;
    g_ai_pause_req = 0u; g_ai_paused_ack = 0u; g_ai_stop_req = 0u; g_ai_reprobe_req = 0u;
    tracker_reset();

    g_st.magic = P1S3_STATUS_MAGIC;
    g_st.version = P1S3_VERSION;
    g_st.state = P1S3_ST_BOOTING;
    g_st.ai_enabled = 1u;
    g_st.fast_mode_enabled = 0u;
    g_st.rt_enabled = 1u;
    g_st.start_mono_ns = clock_ns(CLOCK_MONOTONIC);
    g_st.infer_us_min = 0xFFFFFFFFu;
    g_st.dmm_size = ubus_dmm_size();

    (void)resolve_infra_keys();
    int mrc = load_initial_model();
    if (mrc != 0) {
        g_st.state = P1S3_ST_ERROR;
        g_st.err_code = -100 + mrc;
        publish_status(0);
        return g_st.err_code;
    }

    pool_start();
    g_ai_booted = 1u;
    g_st.state = g_usb_seen_unplugged ? P1S3_ST_RUNNING : P1S3_ST_READY_WAIT_USB;
    if (g_usb_seen_unplugged) g_st.flags |= 4u;
    publish_status(0);
    return 0;
}

/* Decode ILCE-1 4.00 CP M+0x740..+0x81B (220 B) into an L0-space focus-area ROI.
 * Exact boxes verified against cpapp-b.bin 0x0018EEAC @ 640x426 & 640x360:
 *   - Wide (0) or active Real-Time Tracking (rt_active==1) -> active=0 (full-frame detection!).
 *   - Center(1), Spot(3), ExpandSpot(5), Zone(11), Local/Touch(12), Custom(13) while !rt_active ->
 *     active=1 with padded overlap ROI centered on user's focus point/zone + L0 2x resolution boost! */
__attribute__((used,noinline)) static void compute_af_area_roi(const u8 raw[CP_AF_AREA_READ_LEN],
                                u32 l0_w, u32 l0_h, int rt_active, CpAfAreaRoi *out) {
    static const u16 zone_centers[9][2] = {
        {320u, 214u}, {320u, 143u}, {421u, 214u},
        {219u, 214u}, {320u, 285u}, {421u, 285u},
        {219u, 285u}, {219u, 143u}, {421u, 143u}
    };
    static const u16 spot_dims[5][2] = {
        {28u, 22u}, {58u, 42u}, {88u, 62u}, {18u, 10u}, {140u, 88u}
    };
    memset(out, 0, sizeof(*out));
    if (!raw || l0_w != 640u || (l0_h != 426u && l0_h != 360u)) return;
    u32 spot_x = (u32)raw[0] | ((u32)raw[1] << 8);
    u32 spot_y = (u32)raw[2] | ((u32)raw[3] << 8);
    u32 af_area = load_le32(raw + 0x1Cu);
    u32 zone_num = (u32)raw[0x26u] | ((u32)raw[0x27u] << 8);
    u32 spot_size = load_le32(raw + 0xC8u);
    u32 cust_w = (u32)raw[0xCCu] | ((u32)raw[0xCDu] << 8);
    u32 cust_h = (u32)raw[0xCEu] | ((u32)raw[0xCFu] << 8);
    u32 track_mode = load_le32(raw + 0xD8u);
    out->valid = 1u;
    out->af_area = af_area;
    out->spot_size = spot_size;
    out->zone_num = zone_num;
    out->track_mode = track_mode;
    if (rt_active) return; /* Tracking locked on -> full-frame detection! */

    u32 cx = 0u, cy = 0u, bw = 0u, bh = 0u, pad_x = 48u, pad_y = 36u;
    if (af_area == 1u) {
        cx = 320u; cy = l0_h >> 1; bw = 83u; bh = 58u;
    } else if (af_area == 3u || af_area == 5u) {
        if (spot_x > 640u || spot_y > 480u) return;
        u32 sz = (spot_size < 5u) ? spot_size : 1u;
        cx = spot_x; cy = (spot_y * l0_h) / 480u;
        bw = spot_dims[sz][0]; bh = spot_dims[sz][1];
        if (af_area == 5u) { pad_x = 72u; pad_y = 54u; }
    } else if (af_area == 11u) {
        if (zone_num < 1u || zone_num > 9u) return;
        cx = zone_centers[zone_num - 1u][0];
        cy = ((u32)zone_centers[zone_num - 1u][1] * l0_h) / 480u;
        bw = 220u; bh = 150u; pad_x = 32u; pad_y = 24u;
    } else if (af_area == 12u) {
        if (spot_x > 640u || spot_y > 480u) return;
        cx = spot_x; cy = (spot_y * l0_h) / 480u;
        bw = 66u; bh = 56u;
    } else if (af_area == 13u) {
        if (spot_x > 640u || spot_y > 480u) return;
        if (cust_w < 16u || cust_w > 640u) cust_w = 80u;
        if (cust_h < 16u || cust_h > l0_h) cust_h = 60u;
        if (cust_w >= 544u && cust_h >= (l0_h * 85u) / 100u) return; /* near-full-frame custom */
        cx = spot_x; cy = (spot_y * l0_h) / 480u;
        bw = cust_w; bh = cust_h; pad_x = 36u; pad_y = 28u;
    } else {
        return; /* 0=Wide or full-frame code -> active=0 */
    }
    i32 hw = (i32)((bw >> 1) + pad_x);
    i32 hh = (i32)((bh >> 1) + pad_y);
    i32 x0 = iclamp_s32((i32)cx - hw, 0, (i32)l0_w - 2);
    i32 y0 = iclamp_s32((i32)cy - hh, 0, (i32)l0_h - 2);
    i32 x1 = iclamp_s32((i32)cx + hw, x0 + 2, (i32)l0_w);
    i32 y1 = iclamp_s32((i32)cy + hh, y0 + 2, (i32)l0_h);
    out->active = 1u;
    out->cx_l0 = (u16)iclamp_s32((i32)cx, 0, (i32)l0_w - 1);
    out->cy_l0 = (u16)iclamp_s32((i32)cy, 0, (i32)l0_h - 1);
    out->x0_l0 = (u16)x0; out->y0_l0 = (u16)y0;
    out->x1_l0 = (u16)x1; out->y1_l0 = (u16)y1;
}

static void refresh_cp_af_area(u64 now_ns, u32 l0_w, u32 l0_h, int rt_active) {
    int edge = (rt_active != (int)g_area_roi_prev_rt_active);
    g_area_roi_prev_rt_active = rt_active ? 1u : 0u;
    if (rt_active) {
        g_area_roi.active = 0u;
        return;
    }
    if (!g_area_roi.valid || edge || g_test_mode || now_ns - g_area_roi.last_read_ns >= 60000000ull) {
        u8 raw[CP_AF_AREA_READ_LEN];
        if (read_cp_ro(CP_AF_AREA_BASE_VA, raw, CP_AF_AREA_READ_LEN)) {
            u16 old_cx = g_area_roi.cx_l0, old_cy = g_area_roi.cy_l0;
            u32 old_act = g_area_roi.active;
            compute_af_area_roi(raw, l0_w, l0_h, rt_active, &g_area_roi);
            g_area_roi.last_read_ns = now_ns;
            if (g_area_roi.active && (!old_act || u32_diff(old_cx, g_area_roi.cx_l0) > 16u ||
                                      u32_diff(old_cy, g_area_roi.cy_l0) > 16u)) {
                g_tele_dispatch_cnt = 1u; /* immediately scan new Spot/Zone with L0 2x! */
            }
        } else {
            g_area_roi.active = 0u;
        }
    }
    /* If Spot/Zone ROI is active and current untracked subject no longer overlaps it, drop stale track. */
    if (g_area_roi.active && g_trk.active && g_trk.l1_w && g_trk.l1_h) {
        u32 bx0 = ((u32)g_trk.box[0] * l0_w) / g_trk.l1_w;
        u32 by0 = ((u32)g_trk.box[1] * l0_h) / g_trk.l1_h;
        u32 bx1 = ((u32)g_trk.box[2] * l0_w) / g_trk.l1_w;
        u32 by1 = ((u32)g_trk.box[3] * l0_h) / g_trk.l1_h;
        if (bx1 <= g_area_roi.x0_l0 || bx0 >= g_area_roi.x1_l0 ||
            by1 <= g_area_roi.y0_l0 || by0 >= g_area_roi.y1_l0) {
            tracker_clear_soft();
        }
    }
}

static void map_area_roi_to_input(int use_tele, u32 tele_ox, u32 tele_oy,
                                  u32 l0_w, u32 l0_h, u32 l1_w, u32 l1_h,
                                  int *out_on, u16 *ox0, u16 *oy0, u16 *ox1, u16 *oy1,
                                  u16 *ocx, u16 *ocy) {
    *out_on = 0; *ox0 = *oy0 = *ox1 = *oy1 = *ocx = *ocy = 0u;
    if (!g_area_roi.active || !l0_w || !l0_h || !l1_w || !l1_h) return;
    if (use_tele) {
        i32 x0 = iclamp_s32((i32)g_area_roi.x0_l0 - (i32)tele_ox, 0, (i32)l1_w);
        i32 y0 = iclamp_s32((i32)g_area_roi.y0_l0 - (i32)tele_oy, 0, (i32)l1_h);
        i32 x1 = iclamp_s32((i32)g_area_roi.x1_l0 - (i32)tele_ox, 0, (i32)l1_w);
        i32 y1 = iclamp_s32((i32)g_area_roi.y1_l0 - (i32)tele_oy, 0, (i32)l1_h);
        if (x1 <= x0 + 2 || y1 <= y0 + 2) return;
        *out_on = 1;
        *ox0 = (u16)x0; *oy0 = (u16)y0; *ox1 = (u16)x1; *oy1 = (u16)y1;
        *ocx = (u16)iclamp_s32((i32)g_area_roi.cx_l0 - (i32)tele_ox, 0, (i32)l1_w - 1);
        *ocy = (u16)iclamp_s32((i32)g_area_roi.cy_l0 - (i32)tele_oy, 0, (i32)l1_h - 1);
    } else {
        i32 x0 = iclamp_s32((i32)(((u32)g_area_roi.x0_l0 * l1_w) / l0_w), 0, (i32)l1_w - 2);
        i32 y0 = iclamp_s32((i32)(((u32)g_area_roi.y0_l0 * l1_h) / l0_h), 0, (i32)l1_h - 2);
        i32 x1 = iclamp_s32((i32)(((u32)g_area_roi.x1_l0 * l1_w + l0_w - 1u) / l0_w), x0 + 2, (i32)l1_w);
        i32 y1 = iclamp_s32((i32)(((u32)g_area_roi.y1_l0 * l1_h + l0_h - 1u) / l0_h), y0 + 2, (i32)l1_h);
        *out_on = 1;
        *ox0 = (u16)x0; *oy0 = (u16)y0; *ox1 = (u16)x1; *oy1 = (u16)y1;
        *ocx = (u16)iclamp_s32((i32)(((u32)g_area_roi.cx_l0 * l1_w) / l0_w), 0, (i32)l1_w - 1);
        *ocy = (u16)iclamp_s32((i32)(((u32)g_area_roi.cy_l0 * l1_h) / l0_h), 0, (i32)l1_h - 1);
    }
}

/* Decide whether the next YOLO11n keyframe should run on a zero-copy L0 640x426 2x Virtual Teleconverter ROI!
 *   - Spot/Zone focus area (not actively tracking): 2:1 Spot-centered L0 2x crop : Spot-filtered L1!
 *   - Wide search mode (no target): alternate full L1 (even) and centre/quadrant L0 2x crops (odd)!
 *   - Active RT Tracking with a live track (rt_active && g_trk.active): always prefer already-acquired L1
 *     to avoid 10-13 ms L0 DMA stalls and low-hit edge-clipped tele_filter() misses (RT810 live: 371/66)! */
__attribute__((used,noinline)) static int select_l0_tele_roi(const P1S3HistSlot *cur, u32 l0_w, u32 l0_h, u32 *out_ox, u32 *out_oy) {
    u32 dfmt = p1_det_get_fmt();
    if (dfmt != P1_DET_FMT_A1YOLO2_192 && dfmt != P1_DET_FMT_A1SPEC6 && dfmt != P1_DET_FMT_A1SPEC6_ALL) return 0;
    if (!cur || cur->l0_phys < 0x100000000ull || (cur->l0_phys & 63ull) != 0ull) return 0;
    if (cur->l1_w!=320 || (cur->l1_h!=213 && cur->l1_h!=180) ||
        cur->l0_w!=640 || l0_w!=640 || cur->l0_h!=cur->l1_h*2u || l0_h!=cur->l0_h) return 0;
    if (g_test_force_l0_tele == 1) return 0;
    /* A full-height tele band can block this same coordinator for >12-45 ms AND causes
     * edge-clipped misses during active RT tracking. Prefer full-frame L1 whenever RT is actively
     * tracking a live subject so anchor refreshes stay steady and H8/H9 never expire past D_AGE. */
    if (!g_test_force_l0_tele &&
        ((!g_cp_snap.rt.rt_area_mode && wide_prefer_l1(wide.shoot,wide.down,g_trk.active,v10.frame_us)) ||
         (g_cp_snap.rt.rt_active && g_trk.active))) return 0;

    int spot_search = (g_area_roi.active && !g_trk.active && !g_test_force_l0_tele) ? 1 : 0;
    int want = 0;
    if (g_test_force_l0_tele == 2) {
        want = 1;
    } else if (spot_search) {
        /* 2:1 Spot-centered L0 2x : Spot-filtered full L1 -> 2x resolution boost + keeps large close subjects! */
        want = ((g_tele_dispatch_cnt % 3u) != 0u) ? 1 : 0;
    } else if (last_key_tele) {
        return 0;
    } else if (!g_trk.active) {
        want = ((g_tele_dispatch_cnt & 1u) != 0u) ? 1 : 0;
    } else {
        u32 route=current_roi_choice();
        want=route==ROI_WIDE || (route==ROI_PRECISE && g_tele_dispatch_cnt%3u==2u);
    }
    if (!want) return 0;

    u32 crop_w = 320u, crop_h = cur->l1_h;
    i32 ox = (i32)((l0_w - crop_w) / 2u);
    i32 oy = (i32)((l0_h - crop_h) / 2u);
    if (spot_search) {
        ox = (i32)g_area_roi.cx_l0 - (i32)(crop_w / 2u);
        oy = (i32)g_area_roi.cy_l0 - (i32)(crop_h / 2u);
    } else if (!g_trk.active && !g_test_force_l0_tele && (g_tele_dispatch_cnt&3u)==3u) {
        u32 corner=(g_tele_dispatch_cnt>>2)&3u;
        ox=(corner&1)?(i32)(l0_w-crop_w):0;
        oy=(corner&2)?(i32)(l0_h-crop_h):0;
        ++small_log.corner;
    }
    if (g_trk.active) {
        i32 cx_l0 = (i32)(((u32)(g_trk.box[0] + g_trk.box[2]) * l0_w) / (2u * (u32)cur->l1_w));
        i32 cy_l0 = (i32)(((u32)(g_trk.box[1] + g_trk.box[3]) * l0_h) / (2u * (u32)cur->l1_h));
        ox = cx_l0 - (i32)(crop_w / 2u);
        oy = cy_l0 - (i32)(crop_h / 2u);
    }
    ox = iclamp_s32(ox, 0, (i32)(l0_w - crop_w)) & ~1; /* force even X for exact U Y0 V Y1 phase! */
    oy = iclamp_s32(oy, 0, (i32)(l0_h - crop_h));
    if (out_ox) *out_ox = (u32)ox;
    if (out_oy) *out_oy = (u32)oy;
    return 1;
}

/* Track A-v8: Sony-style High-Frequency Locked L0 96x96 Local Eye Boost!
 * When an eye-capable V6 specialist (BIRD, or future HUMAN/ANIMAL) is locked on a healthy target
 * and has its paired 45.7 KB L0 96x96 refiner loaded, run up to SPEC_LOCAL_BURST_MAX (~10.5 ms)
 * consecutive fast L0 eye passes between 159 ms Stage-1 full-frame body verifications -> 30-50 Hz AI eye lock! */
static int eye_allowed(u32,u32,u32,u32,u32);
__attribute__((used,noinline)) static int rt_allow_stage2_spec(void) {
    /* Active RT Tracking relies on 60 Hz body proposals (CP H8/H9) and native eye rings;
     * running synchronous 12.8 ms L0 DMA + 3T eye refiner on the coordinator thread stalls
     * proposals >35-53 ms and triggers CP H8/H9 D_AGE / H9 D_TICKET flicker! */
    return (!g_cp_snap.rt.rt_active || g_test_force_l0_crop) ? 1 : 0;
}
__attribute__((used,noinline)) static int can_run_spec_local_burst(const P1S3HistSlot *cur, u32 desired_cls) {
    if (p1_det_get_fmt() != P1_DET_FMT_A1SPEC6) return 0;
    if (!p1_det_has_stage2() || p1_det_stage2_fmt() != P1_DET_FMT_A1SPEC6) return 0;
    if (p1_det_stage2_class() != desired_cls || !p1_det_class_has_eye(desired_cls)) return 0;
    if (g_cp_snap.rt.rt_active && !g_trk.eye_valid) return 0;
    if (!g_trk.active || g_trk.class_id != desired_cls || g_trk.miss_streak ||
        g_trk.miss_keyframes || !rt_recent_anchor() || (current_roi_choice()==ROI_WIDE && !g_trk.eye_valid)) return 0;
    if (g_spec_local_burst_cnt >= SPEC_LOCAL_BURST_MAX ||
        (g_spec_local_burst_cnt && !g_trk.eye_valid) ||
        !eye_allowed(desired_cls,g_trk.box[2]-g_trk.box[0],g_trk.box[3]-g_trk.box[1],g_trk.score,1000)) return 0;
    if (!cur || cur->l0_phys < 0x100000000ull || (cur->l0_phys & 63ull) != 0ull) return 0;
    if (cur->l0_w < P1_L0_CROP_W || cur->l0_h < P1_L0_CROP_H) return 0;
    return 1;
}

static void compute_spec_local_seed_l0(const P1DetResult *det, u32 l1_w, u32 l1_h,
                                       u32 l0_w, u32 l0_h, u32 *out_cx, u32 *out_cy) {
    if (det && det->eye_valid && det->eye_l0_x < l0_w && det->eye_l0_y < l0_h) {
        *out_cx = det->eye_l0_x;
        *out_cy = det->eye_l0_y;
        return;
    }
    if (det && det->part_aux_valid) {
        *out_cx = ((u32)det->part_aux_l1_x * l0_w) / l1_w;
        *out_cy = ((u32)det->part_aux_l1_y * l0_h) / l1_h;
        return;
    }
    if (det && det->guide_hint_valid) {
        *out_cx = ((u32)det->guide_hint_l1_x * l0_w) / l1_w;
        *out_cy = ((u32)det->guide_hint_l1_y * l0_h) / l1_h;
        return;
    }
    if (det && det->body_valid) {
        *out_cx = ((u32)det->body_x * l0_w) / l1_w;
        *out_cy = (((u32)det->body_box_l1[1] + ((u32)(det->body_box_l1[3] - det->body_box_l1[1]) / 3u)) * l0_h) / l1_h;
        return;
    }
    *out_cx = l0_w / 2u;
    *out_cy = l0_h / 2u;
}

static void apply_spec_local_result_to_tracker(const P1DetResult *loc_det, u32 refined_bits,
                                               u32 l1_w, u32 l1_h) {
    if (!g_trk.active) return;
    i32 bcx = (i32)((g_trk.box[0] + g_trk.box[2]) / 2u);
    i32 bcy = (i32)((g_trk.box[1] + g_trk.box[3]) / 2u);
    if ((refined_bits & 2u) && loc_det->part_aux_valid) {
        g_trk.part_aux_valid = 1u;
        g_trk.part_aux_score = loc_det->part_aux_score;
        g_trk.part_off_x     = (i16)((i32)loc_det->part_aux_l1_x - bcx);
        g_trk.part_off_y     = (i16)((i32)loc_det->part_aux_l1_y - bcy);
        g_trk.guide_valid    = 1u;
        g_trk.guide_off_x    = g_trk.part_off_x;
        g_trk.guide_off_y    = g_trk.part_off_y;
    }
    if ((refined_bits & 1u) && loc_det->eye_valid) {
        g_trk.eye_valid    = 1u;
        g_trk.eye_score    = loc_det->eye_score;
        g_trk.eye_off_l0_x = (i16)((i32)loc_det->eye_l0_x - bcx * 2);
        g_trk.eye_off_l0_y = (i16)((i32)loc_det->eye_l0_y - bcy * 2);
        g_trk.af_kind      = P1S3_TGT_L0_EYE;
        g_trk.guide_valid  = 1u;
        g_trk.guide_off_x  = (i16)((i32)((loc_det->eye_l0_x * l1_w) / (l1_w * 2u)) - bcx);
        g_trk.guide_off_y  = (i16)((i32)((loc_det->eye_l0_y * l1_h) / (l1_h * 2u)) - bcy);
        g_trk.miss_keyframes = 0u;
        ++g_st.spec_local_burst_hits;
        ++g_st.l0_eye_hits;
        ++g_spec_local_burst_cnt;
    } else {
        /* Local eye rejected -> immediately drop stale eye & force Stage-1 full-frame check next! */
        g_trk.eye_valid = 0u;
        g_trk.af_kind   = P1S3_TGT_BODY;
        g_spec_local_burst_cnt = SPEC_LOCAL_BURST_MAX;
    }
}

/* A short real eye handoff may keep the subject template warm. No proposal,
 * neural dispatch or focus write while stock owns the subject. */
__attribute__((used,noinline)) static int shadow_budget(u64 age,u64 gap,u32 shooting,u32 cls,u32 score) {
    return !shooting && (cls==P1S3_CLS_BIRD || cls==P1S3_CLS_HUMAN || cls==P1S3_CLS_ANIMAL) &&
           score>=400 && age<=600000ull && gap<=130000ull;
}
static void shadow_stock(const P1S3HistSlot *f,int shooting,u32 mask) {
    if (!stock_since) {
        stock_since=f->capture_tick;stock_obs=v10.observation;
        stock_id=g_trk.trk_id;
        if (!++g_track_epoch) ++g_track_epoch;
        stock_epoch=g_track_epoch;
        g_trk.eye_valid=g_trk.guide_valid=g_trk.part_aux_valid=0;
        if (g_trk.af_kind==P1S3_TGT_L0_EYE) g_trk.af_kind=P1S3_TGT_BODY;
        g_spec_local_burst_cnt=SPEC_LOCAL_BURST_MAX;
    }
    if (!g_trk.active) return;
    u64 gap=f->capture_tick-stock_obs;
    if (!stock_obs || !stock_id || stock_epoch!=g_track_epoch || stock_id!=g_trk.trk_id ||
        v10.obs_id!=stock_id || !(mask&(1u<<g_trk.class_id)) || !g_prev_y_valid ||
        !shadow_budget(f->capture_tick-stock_since,gap,shooting,g_trk.class_id,g_trk.score) ||
        f->l1_w!=320 || (f->l1_h!=213 && f->l1_h!=180) || f->l1_stride!=320 ||
        f->l1_h!=g_trk.l1_h || f->l1_phys<0x100000000ull || (f->l1_phys&63u)) goto drop;
    if (gap<60000ull) return; /* <= 33.3 Hz */
    u32 bytes=640u*f->l1_h;
    if (bytes>ubus_dmm_size() || bytes>sizeof(g_yc_cur) || !ubus_dma_phys_to_buf(f->l1_phys,g_yc_cur,bytes,bytes)) { ++g_st.dma_errs;goto drop; }
    extract_luma_and_thumb(g_yc_cur,320,320,f->l1_h);
    i16 gx=0,gy=0,dx=0,dy=0;
    estimate_global_pan(320,f->l1_h,&g_trk,&gx,&gy);
    if (tracker_step_interframe(320,f->l1_h,gx,gy,36,&dx,&dy)!=1) goto drop;
    stock_obs=v10.observation=f->capture_tick;
    u8 *tmp=g_prev_y;g_prev_y=g_cur_y;g_cur_y=tmp;
    memcpy(g_prev_thumb,g_cur_thumb,sizeof(g_prev_thumb));
    return;
drop:
    tracker_clear_soft();stock_id=0;g_prev_y_valid=0;
}
__attribute__((used,noinline)) static int eye_allowed(u32 cls,u32 w,u32 h,u32 body,u32 eye) {
    if (cls!=P1S3_CLS_BIRD) return 1;
    if (w<8 || h<8 || (w<12 && h<12)) return 0;
    return (w>=24 || h>=24) || (body>=550 && eye>=650);
}
/* An invalid frame must not leave a 250 ms live proposal behind. */
static u32 withdraw_untrusted(void) {
    h10_disarm_cp();
    if (g_prop_active_on_cp) send_cp_proposal(0,0,0,0,0,0,320,213,640,426);
    g_cur_af_in_focus=g_cur_rt_engaged=0;
    g_prev_y_valid=0;
    tracker_reset();
    hud_publish_target(UHUD_MODE_ARMED,320,213,0,0,0,0,0,0);
    return 0;
}
static u32 wake_request, wake_done, g_s1_had_rt_active;
__attribute__((used,noinline)) static int begin_session(void) {
    u32 requested=__atomic_load_n(&wake_request,__ATOMIC_ACQUIRE);
    if (requested==wake_done) return 1;
    /* Coordinator owns all state. Do not spin on a pre-suspend inference. */
    if (__atomic_load_n(&g_async_state,__ATOMIC_ACQUIRE)==1u) return 0;
    wait_async_idle();
    tracker_reset(); rt_policy_reset();
    g_rt_pol.retired=g_rt_pol.s1_generation=0;
    g_s1_had_rt_active=0u;
    memset(&g_area_roi,0,sizeof(g_area_roi));
    g_area_roi_prev_rt_active=0u;
    if(ph.open) press_current()->closed=1;
    memset(&ph,0,sizeof(ph));
    memset(&wide,0,sizeof(wide)); memset(&photo,0,sizeof(photo));
    u32 press_no=v10.press_no;
    memset(&v10,0,sizeof(v10)); v10.press_no=press_no;
    memset(&mb,0,sizeof(mb));
    rt_anchor_id=rt_anchor_tick=0;
    memset(&wide_motion,0,sizeof(wide_motion));
    memset(g_hist_ring,0,sizeof(g_hist_ring));
    g_last_inferred_seq=0;
    g_hist_head=g_prev_y_valid=g_cur_af_in_focus=g_native_ui=0;
    g_last_detect_ns=0;
    g_prop_uncertain=1u; /* resync CP publication word after RAM reinstall */
    if (ubus_dma_is_ready()) {
        u32 res=99u;
        if (!uipc_send_v4(0u,0,0u,&res) && res==7u && read_cp_u32(P1S3_PUB_VA,&g_prop_commit)) {
            g_prop_uncertain=0u;
            if (g_prop_commit < 2u) {
                /* Publish one clean empty seqlock word (commit=3) so H8/H9 see D_PERMIT instead of D_TORN
                 * and !g_native_ui HUD is never suppressed while idle after wake. */
                send_cp_proposal(0u,0u,0ull,0u,0,0,320u,213u,640u,426u);
            }
        }
    }
    wake_done=requested;
    return 1;
}
/* In experimental RT during S1, yield to stock HumanRing only when Sony's native RT tracker
 * is actually locked on/near the HumanRing face rect (or rect is invalid/empty as conservative fallback).
 * When native RT is stuck on the background or lost in green dots, keep AI & H10 alive to pull back! */
__attribute__((used,noinline)) static int stock_human_owns_rt(const P1S3Header *h) {
    if (!h || !h->rt.rt_active) return 0;
    i32 hx0 = h->stock.human_rect[0], hy0 = h->stock.human_rect[1];
    i32 hx1 = h->stock.human_rect[2], hy1 = h->stock.human_rect[3];
    if (hx0 < 0 || hy0 < 0 || hx1 <= hx0 || hy1 <= hy0 || hx1 > 640 || hy1 > 426) return 1;
    i32 rx = (i32)h->rt.raw_x, ry = (i32)h->rt.raw_y;
    return (rx >= hx0 - 48 && rx <= hx1 + 48 && ry >= hy0 - 48 && ry <= hy1 + 48) ? 1 : 0;
}
__attribute__((used,noinline)) static int manual_cross(u32 mode,u32 cls,u32 sony) {
    return mode>=MENU_BIRD && mode<=MENU_TRAIN && cls && menu_mode_to_p1_class(mode)==cls &&
        ((sony==0 && cls!=P1S3_CLS_HUMAN) || (sony==2 && cls!=P1S3_CLS_ANIMAL) ||
         (sony==3 && cls!=P1S3_CLS_BIRD));
}
static u32 step3_step_once(void) {
    if (!g_ai_booted || __atomic_load_n(&g_ai_pause_req, __ATOMIC_ACQUIRE) || !ubus_dma_is_ready()) {
        return 0u;
    }
    u64 now_ns = clock_ns(CLOCK_MONOTONIC);
    if (uptp_is_turbo_client_active(now_ns)) {
        return 0u;
    }

    u32 u0 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 0u);
    u32 u1 = rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA, 1u);
    u32 usb_jack   = rd_prop_u32(PROP_USB_JACK_RVA);
    u32 sys_mode   = rd_prop_u32(PROP_SYSTEM_MODE_RVA);
    u32 ee         = rd_prop_u32(PROP_EE_STATUS_RVA);
    u32 subj       = rd_prop_u32(PROP_SUBJ_DET_RVA);
    u32 face_prio  = rd_prop_u32(PROP_FACE_PRIO_RVA);
    u32 shoot      = rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA);
    u32 playback   = rd_prop_u32(PROP_PLAYBACK_STAT_RVA);
    u32 susp       = rd_prop_u32(PROP_SUSPENDING_RVA);
    u32 pwr_off    = rd_prop_u32(PROP_POWER_OFF_RVA);
    u32 af_lock    = rd_prop_u32(PROP_AF_LOCK_STATUS_RVA);
    u32 af_win     = rd_prop_u32(PROP_AF_WINDOW_TYPE_RVA);
    u32 af_foc     = rd_prop_u32(PROP_AF_FOCUSING_STAT_RVA);
    u32 foc_dial   = rd_prop_u32(PROP_FOCUS_MODE_DIAL_RVA);
    u32 track_exec = rd_prop_u32(PROP_TRACK_EXEC_STAT_RVA);
    int s1_now       = (read_key_idx(g_idx_s1) || read_af_on_logical()) ? 1 : 0;
    int shooting_now = (shoot != 0u && shoot != 0xFFFFFFFFu) ? 1 : 0;
    g_cam_orient     = read_cam_orient();

    u32 usb_now = (u0 != 0u || u1 != 0u) ? 1u : 0u;

    g_st.prop_subj        = subj;
    g_st.prop_face_prio   = face_prio;
    g_st.prop_sys_mode    = sys_mode;
    g_st.prop_ee          = ee;
    g_st.prop_usb         = (usb_now | ((usb_jack == 0u) ? 2u : 0u));
    g_st.prop_shoot       = shoot;
    g_st.prop_af_lock     = af_lock;
    g_st.prop_af_win_type = af_win;
    g_st.prop_af_focusing = af_foc;
    g_st.prop_focus_dial  = foc_dial;
    g_st.prop_track_exec  = track_exec;

    /* Record read-only AF-C / S1 / track_exec diagnostic histograms (also polls 0x014CC61D during S2 burst!) */
    u32 cp_foc_b1 = 0u;
    if (g_usb_seen_unplugged && ee == 1u && (sys_mode == 2u || sys_mode == 3u)) {
        if (track_exec < 5u) ++g_st.track_exec_hist[track_exec];
        if (s1_now || shooting_now) {
            if (s1_now) {
                ++g_st.s1_pressed_ticks;
                if (af_lock < 5u) ++g_st.af_lock_hist[af_lock];
                if (af_foc < 4u)  ++g_st.af_foc_hist[af_foc];
                ++g_st.af_win_hist[(af_win < 3u) ? af_win : 3u];
            }
            /* Pure read-only probe of CP PIN_YC_FOCUS_INFO producer +1 byte (0x014CC61D, Codex 7.555) */
            u8 fbuf[4] = {0, 0, 0, 0};
            /* Native RT alone draws focus colour. Skip this separate DMA
             * after confirmation; on release the first wide poll reads again. */
            if (track_exec==3 && g_native_ui && g_cp_snap.rt.rt_area_mode) ++perf11.skip_focus;
            else if (read_cp_ro(0x014CC61Cu, fbuf, 4u)) {
                cp_foc_b1 = (u32)fbuf[1];
                if (s1_now && cp_foc_b1 < 8u) ++g_st.cp_foc_b1_hist[cp_foc_b1];
            }
        }
    }

    /* Sony native-style White (unfocused/searching) -> Bright Green (in-focus confirmed) rule:
     *   - AF-S / Movie: appFw af_lock == CMP(1) && af_win != DISABLE(2)
     *   - AF-C (focus_dial==2): S1 or S2 burst active && CP PIN_YC_FOCUS_INFO +1 byte in {1, 4, 6} */
    u32 prev_af_in_focus = g_cur_af_in_focus;
    g_cur_af_in_focus = (af_win != 2u &&
                         ((af_lock == 1u && (s1_now || shooting_now || af_foc == 1u || af_foc == 2u)) ||
                          ((s1_now || shooting_now) && (cp_foc_b1 == 1u || cp_foc_b1 == 4u || cp_foc_b1 == 6u)))) ? 1u : 0u;

    /* Unified lifecycle: unified_precap.c owns power-off / suspend / USB pause!
     * Here we simply stay quiet while USB is active or suspending/power-off. */
    if ((pwr_off != 0u && pwr_off != 0xFFFFFFFFu) || (susp != 0u && susp != 0xFFFFFFFFu)) return 0u;
    if (!usb_now && (g_card_mode || usb_jack != 0u) && (sys_mode == 2u || sys_mode == 3u) && ee == 1u) {
        if (!g_usb_seen_unplugged) {
            g_usb_seen_unplugged = 1u;
            g_usb_unplug_ns = now_ns;
            g_st.flags |= 4u;
            g_st.state = P1S3_ST_RUNNING;
        }
    }
    if (usb_now || !g_usb_seen_unplugged || !begin_session()) return 0u;
    if (__atomic_exchange_n(&g_ai_reprobe_req, 0u, __ATOMIC_ACQ_REL) && !shooting_now && !uprecap_is_busy()) {
        g_post_unplug_card_probed = 0u;
        if (!g_ai_models_present) g_deferred_card_load = 1u;
    }

    /* Deferred card load (e.g. after USB unplug) */
    if (g_deferred_card_load && !shooting_now && !uprecap_is_busy()) {
        u8 drvs[26];
        if (collect_fsys_drives(drvs) > 0u) {
            probe_available_classes();
            u32 init_cls = (subj == 0u) ? P1S3_CLS_HUMAN : ((subj == 2u) ? P1S3_CLS_ANIMAL : P1S3_CLS_BIRD);
            if (load_class_model(init_cls, 0) == 0 ||
                (init_cls != P1S3_CLS_BIRD && load_class_model(P1S3_CLS_BIRD, 0) == 0)) {
                g_deferred_card_load = 0u;
                g_ai_models_present = 1u;
                probe_available_classes();
                g_post_unplug_card_probed = 1u;
            } else {
                g_deferred_card_load = 0u; /* mounted card has no AI models -> stay quiet */
            }
        }
        if (g_deferred_card_load) return 0u;
    } else if (!g_post_unplug_card_probed && !shooting_now && !uprecap_is_busy()) {
        u8 drvs[26];
        if (collect_fsys_drives(drvs) > 0u) {
            probe_available_classes();
            if (g_avail_class_mask != 0u) g_ai_models_present = 1u;
            g_post_unplug_card_probed = 1u;
        }
    }

    u32 generation=__atomic_load_n(&menu_generation,__ATOMIC_ACQUIRE);
    if(generation!=applied_generation){
        tracker_reset();rt_policy_reset();photo.epoch=0;g_prev_y_valid=0;
        applied_generation=generation;
    }
    if (!g_ai_models_present) return 0u;

    int live_view = (ee == 1u && (sys_mode == 2u || sys_mode == 3u) &&
                     (playback == 0u || playback == 0xFFFFFFFFu));
    if (live_view && shooting_now) {
        ++g_st.s2_burst_kept_ticks;
    }

    /* If AI is disabled via unified menu (AIOF) or A1AI.OFF, pure stock passthrough */
    if (!g_ai_enabled) {
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        hud_publish_target(UHUD_MODE_HIDDEN, 320u, 213u, 0u, 0, 0u, 0, 0u, 0);
        return 0u;
    }

    /* Resolve desired class / multi-class mask & CP ring routing */
    u32 desired_class = P1S3_CLS_NONE;
    u32 desired_mask  = 0u;
    u32 ring_flags = 0u;
    int check_human_ring = (subj == 0u) ? 1 : 0;

    /* Only the frame owner invalidates live history. In-flight jobs retain
     * their dispatch epoch and layout until the worker completes. */
    u32 profile=uai_get_fast_mode(), interp=uai_get_interp();
    if(profile==1u || (profile==2u && !uai_has_large())){
        u32 expected=profile;
        __atomic_compare_exchange_n(&requested_profile,&expected,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        profile=0;
    }
    if(active_interp!=interp || active_large!=(profile==2) || g_fast_mode!=(profile==1)){
        tracker_reset();photo.epoch=0;g_prev_y_valid=0;
        active_interp=interp;active_large=profile==2;g_fast_mode=profile==1;
        g_st.fast_mode_enabled=g_fast_mode;
        if (g_prop_active_on_cp) send_cp_proposal(0u,0u,0ull,0u,0,0,320u,213u,640u,426u);
        hud_publish_target(UHUD_MODE_HIDDEN,320u,213u,0u,0,0u,0,0u,0);
    }
    if (g_menu_mode == MENU_ALL && (g_all_loaded || g_fast_all_loaded)) {
        /* ALL 6-Class Simultaneous Auto Recognition (A1YOLO2 HQ or ~12 Hz ALL_160 incl. INSECT!) */
        desired_class = P1S3_CLS_NONE;
        desired_mask  = (g_fast_mode && ((g_fast_avail_mask & 1u) != 0u || g_fast_all_loaded))
                        ? P1_ALL160_AVAIL_MASK
                        : (g_all_loaded ? P1_YOLO2_AVAIL_MASK : P1_ALL160_AVAIL_MASK);
        ring_flags    = P1S3_PF_AF_EN | ((subj == 0u) ? P1S3_PF_RING_HUMAN : P1S3_PF_RING_BIRD_ANIM);
    } else if (g_menu_mode == MENU_AUTO || g_menu_mode == MENU_ALL) {
        if (subj == 3u) {
            desired_class = P1S3_CLS_BIRD;
            ring_flags = P1S3_PF_GUIDE_EN | P1S3_PF_AF_EN | P1S3_PF_RING_BIRD_ANIM;
        } else if (subj == 2u) {
            desired_class = P1S3_CLS_ANIMAL;
            ring_flags = P1S3_PF_GUIDE_EN | P1S3_PF_AF_EN | P1S3_PF_RING_BIRD_ANIM;
        } else if (subj == 0u) {
            desired_class = P1S3_CLS_HUMAN;
            ring_flags = P1S3_PF_AF_EN | P1S3_PF_RING_HUMAN;
            check_human_ring = 1;
        }
        desired_mask = (desired_class != P1S3_CLS_NONE) ? (1u << desired_class) : 0u;
    } else if (g_menu_mode == MENU_BIRD || g_menu_mode == MENU_ANIMAL || g_menu_mode == MENU_HUMAN) {
        desired_class = menu_mode_to_p1_class(g_menu_mode);
        desired_mask  = (1u << desired_class);
        int same_as_stock = ((g_menu_mode == MENU_BIRD && subj == 3u) ||
                             (g_menu_mode == MENU_ANIMAL && subj == 2u) ||
                             (g_menu_mode == MENU_HUMAN && subj == 0u));
        ring_flags = P1S3_PF_AF_EN | ((subj == 0u) ? P1S3_PF_RING_HUMAN : P1S3_PF_RING_BIRD_ANIM);
        if (same_as_stock && g_menu_mode != MENU_HUMAN) ring_flags |= P1S3_PF_GUIDE_EN;
    } else {
        /* All subjects yield to the actual stock ring. */
        desired_class = menu_mode_to_p1_class(g_menu_mode);
        desired_mask  = (1u << desired_class);
        ring_flags = P1S3_PF_AF_EN |
                     ((subj == 0u) ? P1S3_PF_RING_HUMAN : P1S3_PF_RING_BIRD_ANIM);
        check_human_ring = (subj == 0u) ? 1 : 0;
    }

    /* Hot-swap model automatically if class changed (skip blocking card reads during S2 burst!) */
    int model_ready = (live_view && face_prio == 0u && desired_mask != 0u)
                      ? ensure_class_loaded(desired_class, (!shooting_now && !uprecap_is_busy())) : 0;
    int live_ok = (live_view && face_prio == 0u && model_ready);
    if (!live_ok) {
        h10_disarm_cp();
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        g_prev_y_valid = 0u;
        hud_publish_target(UHUD_MODE_HIDDEN, 320u, 213u, 0u, 0, 0u, 0, 0u, 0);
        return 0u;
    }

    /* Track A-v7.1 fix (7.578): DO NOT hard-kill main loop on track_exec == 1/3 (which fired 3,812 times
     * on real hardware during half-press S1 & Human mode!); keep pure read-only telemetry in track_exec_hist[]
     * and yield ONLY to real CP stock eye/face lock below! */
    if (track_exec == 1u || track_exec == 3u) {
        ++g_st.native_track_yields; /* diagnostic count of native tracking active ticks */
    }

    if (!read_cp_ro(P1S3_HDR_VA, (u8 *)&g_cp_snap, P1S3_HDR_SIZE)) {
        ++g_st.dma_errs;
        return 0u;
    }
    if (g_cp_snap.magic != P1S3_MAGIC || g_cp_snap.latest.seq == 0u) return 0u;

    /* Track A-v9 CP RT Tracking snapshot telemetry */
    if (g_cp_snap.rt.rt_area_mode) ++g_st.rt_area_ticks;
    if (g_cp_snap.rt.rt_active)    ++g_st.rt_active_ticks;
    g_st.rt_cp_af_applied  = g_cp_snap.rt.rt_af_applied;
    g_st.rt_cp_yc_applied  = g_cp_snap.rt.rt_yc_applied;
    g_st.rt_cp_yield_stock = g_cp_snap.rt.rt_yield_stock;
    g_st.rt_cp_rejects     = g_cp_snap.rt.rt_rejects;

    /* Retire a generation on an observed S1 release, even between source
     * frames. Never reissue for this generation after a fast re-press. */
    /* Match CP's physical stock source. Never report green on an eye yield. */
    int human_locks = !g_cp_snap.stock.human_clear;
    if (human_locks && g_rt_enabled && g_cp_snap.rt.rt_area_mode && (s1_now || shooting_now)) {
        human_locks = stock_human_owns_rt(&g_cp_snap);
    }
    int stock_locked = g_cp_snap.stock.valid &&
        (g_cp_snap.rt.rt_active ? (!g_cp_snap.stock.eye_clear || human_locks) :
         (check_human_ring ? human_locks : !g_cp_snap.stock.eye_clear));
    int manual=manual_cross(g_menu_mode,desired_class,subj) && g_cp_snap.stock.valid &&
        g_cp_snap.stock.human_valid!=~0u && g_cp_snap.stock.ring2_valid!=~0u &&
        g_cp_snap.stock.sec_eye_valid!=~0u;
    int native_busy=stock_locked;
    /* Continue detecting even while stock is busy. Ownership is decided AFTER observation. */
    if(manual && (!g_cp_snap.rt.rt_area_mode || g_rt_enabled)) stock_locked=0;
    if (stock_locked) g_cur_af_in_focus=0;
    u32 shot_edge=wide.shoot!=(u32)shooting_now;
    g_cur_af_in_focus=wide_poll(now_ns,g_cur_af_in_focus,s1_now||shooting_now,shooting_now,af_win,cp_foc_b1);
    pair_sample();
    shot_sample(now_ns,s1_now,shooting_now,af_win,cp_foc_b1,shot_edge,g_cur_af_in_focus);
    press_poll(s1_now || shooting_now, now_ns);
    lock_event=conflict_info=0;
    if (!(s1_now || shooting_now) || g_cp_snap.rt.rt_area_mode) hold.id=0;
    rt_reason=R_IDLE; rt_diag=bind_detail=0; rt_match_id=rt_match_seq=0;
    if (g_rt_pol.s1_generation && !s1_now && !shooting_now) {
        g_rt_pol.retired=g_rt_pol.s1_generation;
        g_rt_pol.s1_generation=0;
    }
    if (s1_now && g_cp_snap.rt.rt_active)
        g_rt_pol.s1_generation=g_cp_snap.rt.cp_generation;
    u32 old_native_ui = g_native_ui;
    g_native_ui = g_cp_snap.rt.rt_active ||
        (g_cp_snap.rt.rt_area_mode && (track_exec==3u || (!g_rt_enabled && (s1_now || shooting_now))));
    if (!g_rt_enabled && g_native_ui && g_prop_active_on_cp)
        send_cp_proposal(0,0,0,0,0,0,320,213,640,426);
    if (!s1_now && !shooting_now) g_s1_had_rt_active = 0u;
    else if (g_cp_snap.rt.rt_active) g_s1_had_rt_active = 1u;
    int h10_lost_rescue_ctx = (g_rt_enabled && g_cp_snap.rt.rt_area_mode &&
                               !g_cp_snap.rt.rt_active && s1_now &&
                               (track_exec == 4u || (track_exec == 0u && g_s1_had_rt_active)));
    if (!g_rt_enabled || !g_cp_snap.rt.rt_area_mode || (!g_cp_snap.rt.rt_active && !h10_lost_rescue_ctx))
        h10_disarm_cp();
    if (g_native_ui != old_native_ui && g_native_ui)
        hud_publish_target(UHUD_MODE_ARMED,320,213,0,0,0,0,0,0);
    if (g_rt_pol.down && (!g_rt_enabled || !g_cp_snap.rt.rt_area_mode || !g_cp_snap.rt.rt_active ||
        g_rt_pol.gen==g_rt_pol.retired || g_rt_pol.gen!=g_cp_snap.rt.cp_generation)) {
        rt_policy_reset();
        if (!h10_lost_rescue_ctx) h10_disarm_cp();
        if (g_prop_active_on_cp) send_cp_proposal(0,0,0,0,0,0,320,213,640,426);
        hud_publish_target(UHUD_MODE_ARMED,320,213,0,0,0,0,0,0);
    }
    const P1S3HistSlot *cur = &g_cp_snap.latest;
    u32 event_flags=(s1_now?F_S1:0)|(shooting_now?F_SHOOT:0);
    if(!g_cp_snap.rt.rt_area_mode)press_diag(subj,g_menu_mode,g_loaded_model_class,0,0,0,native_busy);
    if (stock_locked) {
        hold.id=hold.last=hold.competition=hold.doubt=0;
        rt_reason=R_STOCK;
        /* Do not let a different subject inherit the same generation after eye priority. */
        g_cur_rt_engaged=g_rt_pol.hits=g_rt_pol.subject=0;
        h10_disarm_cp();
        if (g_prop_active_on_cp) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        ++g_st.hud_eye_yields;
        hud_publish_target(HUD_MODE_EYE_LOCKED, 320u, 213u, 0u, 0, 0u, 0, 0u, 0);
        if (v10_begin(cur,g_cp_snap.rt.rt_area_mode!=0)) {
            shadow_stock(cur,shooting_now,desired_mask);
            v10_record(event_flags|F_STOCK,now_ns);
        }
        return 0u;
    }
    if (!g_native_ui && !g_cp_snap.rt.rt_area_mode)
        uhud_wide_focus(g_last_detect_ns,g_cur_af_in_focus?wide.until:0,g_test_mode);
    int from_stock=stock_since!=0;
    if (from_stock) {
        if (stock_epoch!=g_track_epoch || stock_id!=g_trk.trk_id ||
            cur->capture_tick-stock_obs>130000ull || cur->capture_tick-stock_since>600000ull)
            tracker_clear_soft();
        if (cur->seq==v10.seq) return 0u;
    }
    if (g_rt_pol.hits && (!g_cp_snap.rt.rt_stock_id || !rt_quality_good(&g_cp_snap) ||
            (!rt_pair_ok(g_cp_snap.rt.rt_stock_id,cur->seq) &&
             !rt_gap_candidate(cur->seq,g_cp_snap.rt.rt_stock_id)))) {
        int keep_nid0 = rt_prepolicy_keep_nid0(&g_cp_snap, cur->seq);
        g_cur_rt_engaged = 0u;
        if (!keep_nid0) g_rt_pol.hits = g_rt_pol.subject = 0u;
        if (g_prop_active_on_cp) send_cp_proposal(0,0,0,0,0,0,320,213,640,426);
        hud_publish_target(UHUD_MODE_ARMED,320,213,0,0,0,0,0,0);
    }
    if (cur->seq == g_last_inferred_seq) {
        /* Instant <4 ms White <-> Green HUD refresh when S1 focus state changes between H_MONI frames! */
        if (g_trk.active && g_prop_active_on_cp && (g_native_ui != old_native_ui || g_cur_af_in_focus != prev_af_in_focus)) {
            P1DetResult fdet;
            tracker_build_det(&fdet);
            u32 hmode = (g_trk.af_kind == P1S3_TGT_L0_EYE) ? HUD_MODE_AF_L0_EYE
                      : ((g_trk.af_kind == P1S3_TGT_HEAD) ? HUD_MODE_AF_HEAD : HUD_MODE_AF_BODY);
            hud_publish_target_ex(hmode, g_trk.l1_w, g_trk.l1_h,
                                  fdet.head_valid, fdet.head_box_l1,
                                  fdet.body_valid, fdet.body_box_l1,
                                  fdet.eye_valid, fdet.eye_box_l0,
                                  fdet.part_aux_valid, fdet.part_aux_box_l1);
        }
        return 0u;
    }

    if (cur->l1_phys < 0x100000000ull || (cur->l1_phys & 63ull) != 0ull ||
        cur->l1_w != 320u || (cur->l1_h != 213u && cur->l1_h != 180u) ||
        cur->l1_stride < 320u || cur->l1_stride > 1024u || (cur->l1_stride & 1u) != 0u) {
        return withdraw_untrusted();
    }
    u32 req_bytes = 2u * (u32)cur->l1_stride * (u32)cur->l1_h;
    u32 aligned_len = (req_bytes + 63u) & ~63u;
    if (aligned_len > ubus_dmm_size() || aligned_len > sizeof(g_yc_cur)) return withdraw_untrusted();

    u64 td0 = clock_ns(CLOCK_MONOTONIC);
    if (!ubus_dma_phys_to_buf(cur->l1_phys, g_yc_cur, req_bytes, aligned_len)) {
        ++g_st.dma_errs;
        return withdraw_untrusted();
    }
    u64 td1 = clock_ns(CLOCK_MONOTONIC);
    g_st.dma_us_last = (u32)((td1 - td0) / 1000ull);
    if (!v10_begin(cur,g_cp_snap.rt.rt_area_mode!=0)) return withdraw_untrusted();
    stock_since=0;
    roi_event=0;
    g_last_inferred_seq = cur->seq;
    if (v10.frame_us>150000u) {
        tracker_clear_soft();
        g_prev_y_valid=0;
        if (g_rt_pol.down) g_rt_pol.hits=g_rt_pol.subject=0;
    }

    u32 l0_w = (cur->l0_w >= 320u && cur->l0_w <= 1280u) ? (u32)cur->l0_w : (u32)cur->l1_w * 2u;
    u32 l0_h = (cur->l0_h >= 240u && cur->l0_h <= 960u)  ? (u32)cur->l0_h : (u32)cur->l1_h * 2u;
    refresh_cp_af_area(now_ns, l0_w, l0_h, (int)g_cp_snap.rt.rt_active);

    /* Step 1 (EVERY 60 Hz frame): Extract Y plane + 32x20 thumb + estimate global camera pan (gx, gy)! */
    nc_trace=0;
    int sticky_down=(s1_now || shooting_now) && !v10.mode;
    subject_begin(sticky_down);
    nc_ok=active_interp && cur->l1_stride==320 && cur->l1_w==320 && cur->l1_h==213;
    if(!nc_ok)photo.epoch=0;
    extract_luma_and_thumb(g_yc_cur, cur->l1_stride, cur->l1_w, cur->l1_h);
    i16 pan_gx = 0, pan_gy = 0;
    estimate_global_pan(cur->l1_w, cur->l1_h, &g_trk, &pan_gx, &pan_gy);

    int trk_class_ok = (g_trk.active && ((desired_mask & (1u << g_trk.class_id)) != 0u)) ? 1 : 0;

    /*
     * Dual-rate Track A-v7 pipeline:
     *   - Fast loop (~60 Hz): DMA L1 + global pan + <0.7 ms Y+U+V color FB-verified tracker + short-miss
     *     inertial coasting (15/18 wide, 4 RT) + 48-frame motion ring
     *   - Async 3T 4x16 NEON YOLO11n 192x128 thread (nice +10) with Sony-style L0 640x426 2x Virtual
     *     Teleconverter Cascade, aligned at kf_seq and propagated forward through the 48-frame ring to NOW!
     */
    int have_keyframe_res = 0;
    int kf_was_l0_tele = 0;
    int need_dispatch_async = 0;
    if(shooting_now)protect_until=now_ns+120000000ull;
    int protect=shooting_now || now_ns<protect_until;
    /* Prefer full L1 during identity uncertainty. Keep ordinary tiny-object
       search available after 600 ms without an observation. */
    if(sticky_down && (hold.doubt || g_trk.miss_keyframes ||
       (!g_trk.active && hold.last && v10.last_tick-hold.seen<=1200000ull))) protect=1;
    u32 mail_mode=profile|(interp<<2)|(g_rt_enabled<<3)|(g_cp_snap.rt.rt_area_mode?16u:0);
    u32 mail_state=0;
    int got_spec_local_async = 0, got_small=0;
    P1DetResult spec_local_det;
    u32 spec_local_bits = 0u;
    memset(&spec_local_det, 0, sizeof(spec_local_det));
    P1DetResult det;
    memset(&det, 0, sizeof(det));
    const u8 *kf_yc_ptr = g_yc_cur;
    u32 kf_l1_bytes = req_bytes;
    u32 kf_l1_stride = cur->l1_stride;
    u32 kf_seq = cur->seq;

    int late_review=0;
    if (g_infer_active && !g_test_mode) {
        u32 astate = __atomic_load_n(&g_async_state, __ATOMIC_ACQUIRE);
        mail_state=astate;
        int ready=mb_offer(cur->seq,cur->capture_tick,g_track_epoch,desired_mask,mail_mode,astate);
        if(astate==1 && mb_us(now_ns,mb.sent)>240000)++mb_log.late;
        if (astate == 2u) {
            u32 reason=mb_reason(g_track_epoch,desired_mask,mail_mode,cur->seq,cur->capture_tick);
            if(reason){event_flags|=F_STALE;}
            else if (g_infer_roi_subject && (!g_trk.active || g_trk.trk_id!=g_infer_roi_subject)) {
                reason=5;
                if (g_infer_is_spec_local==2) {
                    ++small_log.runs; ++small_log.rejected; ++perf11.local[L_SCORE]; roi_event=L_SCORE;
                }
                event_flags|=F_STALE;
                g_spec_local_burst_cnt=SPEC_LOCAL_BURST_MAX;
            } else if (!v10_fresh_result(cur,g_infer_is_spec_local) &&
                  !(late_review=review_allowed(sticky_down,g_infer_is_spec_local || g_infer_is_l0_tele,
                        cur->capture_tick-g_infer_cap_tick,cur->seq-g_infer_seq,
                        g_infer_cap_tick && !g_cp_snap.rt.rt_active) ||
                    rt_s2_late_review_ok(cur, (int)(g_infer_is_spec_local || g_infer_is_l0_tele), protect))) {
                reason=6;lock_event|=LOCK_LATE;
                if (g_infer_is_spec_local==2) { ++small_log.expired; ++perf11.local[L_AGE]; roi_event=L_AGE; }
                event_flags|=F_STALE;
                g_spec_local_burst_cnt=SPEC_LOCAL_BURST_MAX;
            }
            else if (g_infer_epoch == g_track_epoch && g_infer_mask == desired_mask) {
                if (g_infer_is_spec_local==2) got_small=1;
                else if (g_infer_is_spec_local) {
                    /* Fast ~10.5 ms locked L0 96x96 local eye refinement result! */
                    ++g_st.spec_local_burst_runs;
                    g_st.spec_local_us_last = g_infer_us;
                    spec_local_det = g_infer_res;
                    spec_local_bits = g_infer_local_refined;
                    got_spec_local_async = 1;
                } else {
                    det = g_infer_res;
                    kf_yc_ptr = g_infer_l1_snap;
                    kf_l1_bytes = g_infer_l1_bytes;
                    kf_l1_stride = g_infer_l1_stride;
                    kf_seq = g_infer_seq;
                    kf_was_l0_tele = (int)g_infer_is_l0_tele;
                    have_keyframe_res = 1;
                    ++g_st.frames_inferred;
                    if (p1_det_get_fmt() == P1_DET_FMT_A1SPEC6 || p1_det_get_fmt() == P1_DET_FMT_A1SPEC6_ALL)
                        ++g_st.spec_stage1_runs;
                    if (p1_det_is_fast()) ++g_st.fast_infer_frames;
                    g_st.infer_us_total += (u64)g_infer_us;
                    if (g_infer_us < g_st.infer_us_min) g_st.infer_us_min = g_infer_us;
                    if (g_infer_us > g_st.infer_us_max) g_st.infer_us_max = g_infer_us;
                    if (det.candidate_count >= 2u) ++g_st.yolo_multi_frames;
                    if (kf_was_l0_tele) {
                        ++g_st.l0_tele_runs;
                        if (det.body_valid || det.head_valid) ++g_st.l0_tele_hits;
                    }
                }
            }
            mb_record(reason,g_infer_is_spec_local|(g_infer_is_l0_tele<<2)|(shooting_now<<3),cur->capture_tick,clock_ns(CLOCK_MONOTONIC));
            __atomic_store_n(&g_async_state,0u,__ATOMIC_RELEASE);
            mail_state=0;
            need_dispatch_async = ready;
        } else if (astate == 0u) {
            need_dispatch_async = ready;
        }
    } else if (g_test_mode && g_test_async_sim_mode == 2 && g_test_delayed_ready) {
        /* COSIM deterministic test of 48-frame delayed YOLO keyframe delivery! */
        g_test_delayed_ready = 0;
        g_test_async_sim_mode = 0;
        if (!v10_fresh_result(cur,0) && !(late_review=review_allowed(sticky_down,g_infer_is_l0_tele,
             cur->capture_tick-g_infer_cap_tick,cur->seq-g_infer_seq,g_infer_cap_tick && !g_cp_snap.rt.rt_active))) event_flags|=F_STALE;
        else if (g_infer_epoch == g_track_epoch && g_infer_mask == desired_mask) {
            det = g_infer_res;
            kf_yc_ptr = g_infer_l1_snap;
            kf_l1_bytes = g_infer_l1_bytes;
            kf_l1_stride = g_infer_l1_stride;
            kf_seq = g_infer_seq;
            kf_was_l0_tele = (int)g_infer_is_l0_tele;
            have_keyframe_res = 1;
        }
    } else if (!g_test_force_track_only) {
        /* Synchronous path (COSIM or single-thread fallback):
         * First check Sony-style High-Frequency Locked L0 96x96 Local Eye Boost (~10.5 ms)! */
        int ran_sync_local = 0;
        if (g_test_async_sim_mode == 0 && can_run_spec_local_burst(cur, desired_class)) {
            P1DetResult loc_det;
            tracker_build_det(&loc_det);
            u32 sx = 0u, sy = 0u, lox = 0u, loy = 0u;
            compute_spec_local_seed_l0(&loc_det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sx, &sy);
            if (grab_l0_crop_uyvy(cur, sx, sy, g_l0_crop_buf, &lox, &loy)) {
                u32 loc_us = 0u;
                spec_local_bits = (u32)run_l0_crop_stage2(g_l0_crop_buf, lox, loy, l0_w, l0_h,
                                                          g_cam_orient, &loc_det, &loc_us);
                if (loc_us > 0u || spec_local_bits != 0u) {
                    g_st.spec_local_us_last = loc_us;
                    ++g_st.spec_local_burst_runs;
                    spec_local_det = loc_det;
                    got_spec_local_async = 1;
                    ran_sync_local = 1;
                }
            }
        }

        if (!ran_sync_local) {
            g_spec_local_burst_cnt = 0u;
            u32 tele_ox = 0u, tele_oy = 0u, band_bytes = 0u, l0_stride = 0u;
            int use_tele = select_l0_tele_roi(cur, l0_w, l0_h, &tele_ox, &tele_oy);
            const u8 *sync_in = g_yc_cur;
            u32 sync_bytes = req_bytes;
            u32 sync_stride = cur->l1_stride;
            if (use_tele && grab_l0_tele_band(cur, tele_oy, cur->l1_h, g_infer_yc, sizeof(g_infer_yc),
                                              &band_bytes, &l0_stride)) {
                sync_in = g_infer_yc + 2u * tele_ox;
                sync_bytes = band_bytes - 2u * tele_ox;
                sync_stride = l0_stride;
            } else {
                use_tele = 0;
            }
            last_key_tele=(u32)use_tele;
            ++g_tele_dispatch_cnt;

            u32 sync_rot = (g_cam_orient <= 3u) ? g_cam_orient : 0u;
            u16 sync_trk_cx = g_trk.active ? (u16)((g_trk.box[0] + g_trk.box[2]) / 2u) : 0u;
            u16 sync_roi_cx = g_area_roi.active ? (u16)(((u32)g_area_roi.cx_l0 * cur->l1_w) / l0_w) : 0u;
            u32 sync_wx0 = rot_select_win_x0(cur->l1_w, cur->l1_h, sync_rot, use_tele,
                                             (int)g_trk.active, sync_trk_cx,
                                             (int)g_area_roi.active, sync_roi_cx,
                                             g_rot_scan_cnt);
            if ((sync_rot == 1u || sync_rot == 3u) && !use_tele && !g_trk.active && !g_area_roi.active) {
                ++g_rot_scan_cnt;
            }
            int sync_rot_ok = 1;
            if (sync_rot != 0u) {
                sync_rot_ok = uyvy_rotate_rect(sync_in, sync_stride, cur->l1_w, cur->l1_h, sync_rot, sync_wx0, g_infer_rot_yc);
                if (sync_rot_ok) {
                    sync_in = g_infer_rot_yc;
                    sync_stride = cur->l1_w;
                    sync_bytes = (u32)cur->l1_w * (u32)cur->l1_h * 2u;
                }
            }

            next_job_rt=(mail_mode>>3)&1u; next_job_large=active_large && g_active_model_ptr==g_spec_body_buf && !g_spec_loaded_fast;
            if (sync_rot_ok && p1_det_prepare_l1_ex(g_active_model_ptr, sync_in, sync_bytes,
                                                    cur->l1_w, cur->l1_h, sync_stride, desired_mask) == 0) {
                u64 ti0 = clock_ns(CLOCK_MONOTONIC);
                run_model_frame();
                u64 ti1 = clock_ns(CLOCK_MONOTONIC);
                u32 infer_us = (u32)((ti1 - ti0) / 1000ull);
                ++g_st.frames_inferred;
                if (p1_det_get_fmt() == P1_DET_FMT_A1SPEC6 || p1_det_get_fmt() == P1_DET_FMT_A1SPEC6_ALL)
                    ++g_st.spec_stage1_runs;
                if (p1_det_is_fast()) ++g_st.fast_infer_frames;
                g_st.infer_us_total += (u64)infer_us;
                if (infer_us < g_st.infer_us_min) g_st.infer_us_min = infer_us;
                if (infer_us > g_st.infer_us_max) g_st.infer_us_max = infer_us;
                int has_prev = track_hint(trk_class_ok,use_tele);
                u16 pcx = has_prev ? (u16)((g_trk.box[0] + g_trk.box[2]) / 2u) : 0u;
                u16 pcy = has_prev ? (u16)((g_trk.box[1] + g_trk.box[3]) / 2u) : 0u;
                u32 pcls = has_prev ? g_trk.class_id : P1S3_CLS_NONE;
                if (use_tele && has_prev) {
                    i32 rx = (i32)((pcx * l0_w) / cur->l1_w) - (i32)tele_ox;
                    i32 ry = (i32)((pcy * l0_h) / cur->l1_h) - (i32)tele_oy;
                    if (rx >= 0 && rx < (i32)cur->l1_w && ry >= 0 && ry < (i32)cur->l1_h) {
                        pcx = (u16)rx;
                        pcy = (u16)ry;
                    } else {
                        has_prev = 0;
                    }
                }
                int sync_roi_on = 0;
                u16 srx0 = 0u, sry0 = 0u, srx1 = 0u, sry1 = 0u, srcx = 0u, srcy = 0u;
                map_area_roi_to_input(use_tele, tele_ox, tele_oy, l0_w, l0_h, cur->l1_w, cur->l1_h,
                                      &sync_roi_on, &srx0, &sry0, &srx1, &sry1, &srcx, &srcy);
                if (sync_rot != 0u) {
                    if (has_prev) rot_fwd_pt_rect(cur->l1_w, cur->l1_h, sync_rot, sync_wx0, pcx, pcy, &pcx, &pcy);
                    if (sync_roi_on) {
                        rot_fwd_box_rect(cur->l1_w, cur->l1_h, sync_rot, sync_wx0, srx0, sry0, srx1, sry1, &srx0, &sry0, &srx1, &sry1);
                        rot_fwd_pt_rect(cur->l1_w, cur->l1_h, sync_rot, sync_wx0, srcx, srcy, &srcx, &srcy);
                    }
                }
                p1_det_set_area_roi(sync_roi_on, srx0, sry0, srx1, sry1, srcx, srcy);
                p1_det_collect_l1_ex(desired_class, cur->l1_w, cur->l1_h, has_prev, pcls, pcx, pcy, &det);
                p1_det_set_area_roi(0, 0u, 0u, 0u, 0u, 0u, 0u);
                if (sync_rot != 0u) {
                    det_unrotate_l1(&det, cur->l1_w, cur->l1_h, sync_rot, sync_wx0);
                }
                if (use_tele) {
                    tele_filter(&det,tele_ox,tele_oy,cur->l1_h);
                    p1_det_remap_l0_crop_to_l1(&det, tele_ox, tele_oy, l0_w, l0_h, cur->l1_w, cur->l1_h);
                    ++g_st.l0_tele_runs;
                    if (det.body_valid || det.head_valid) ++g_st.l0_tele_hits;
                }
                if (det.candidate_count >= 2u) ++g_st.yolo_multi_frames;
                if (g_test_mode && g_test_async_sim_mode == 1) {
                    if (req_bytes <= sizeof(g_infer_l1_snap)) memcpy(g_infer_l1_snap, g_yc_cur, req_bytes);
                    g_infer_l1_bytes = req_bytes;
                    g_infer_l1_stride = cur->l1_stride;
                    g_infer_res = det;
                    g_infer_seq = cur->seq;
                    g_infer_cap_tick = cur->capture_tick;
                    g_infer_epoch = g_track_epoch;
                    g_infer_mask = desired_mask;
                    g_infer_is_l0_tele = (u32)use_tele;
                    g_test_delayed_ready = 1;
                    g_test_async_sim_mode = 0;
                } else {
                    kf_was_l0_tele = use_tele;
                    have_keyframe_res = 1;
                }
            }
        }
    }

    /* Step 2: Advance local 60 Hz Y+U+V tracker & record this frame in the 48-frame motion ring!
     * Fixes 7.548 single-frame blink bug:
     *   - Verified lock (+1): update box, zero miss_streak
     *   - Flat-sky hard reject (-1): soft-clear immediately (zero sky drift, does NOT kill in-flight YOLO!)
     *   - Transient miss (0): coast smoothly for up to 15/18 wide frames via pan + damped velocity, then soft-clear! */
    if(have_keyframe_res && !v10.mode) {
        i32 peak=det.body_score>det.head_score?det.body_score:det.head_score;
        press_diag(subj,g_menu_mode,g_loaded_model_class,1,det.candidate_count,peak>0?(u32)peak:0,0);
    }
    i16 trk_dx = 0, trk_dy = 0;
    int inter_ok = 0;
    int inter_coasted = 0;
    if (have_keyframe_res && !g_test_mode && g_infer_has_prev>1 &&
        !(sticky_down && hold.id && hold.gap && !trk_class_ok && !kf_was_l0_tele &&
          !g_infer_is_spec_local && det.body_valid && det.class_id==hold.cls && det.body_score>=550) &&
        (!trk_class_ok || g_trk.kf_hits<2 || g_trk.class_id!=g_infer_prev_cls || g_cp_snap.rt.rt_area_mode)) {
        /* Only a strong full-frame result may re-enter the strict recovery path. */
        have_keyframe_res=0;
        if(g_infer_active && mb_log.count)mb_log.row[(mb_log.count-1)%64].reason=7;
    }
    /* A lone distant challenger must beat an established wide anchor.
       Two consecutive lost observations release this additional margin. */
    if (have_keyframe_res && !hold.id && trk_class_ok && !g_cp_snap.rt.rt_area_mode &&
        g_trk.kf_hits>=2 && g_trk.miss_keyframes<2 && det.body_valid && !det.head_valid &&
        det.body_score < (i32)g_trk.score+120) {
        i32 bx=(g_trk.box[0]+g_trk.box[2])/2,by=(g_trk.box[1]+g_trk.box[3])/2;
        i32 radius=track_hint(1,0);
        if (det.class_id!=g_trk.class_id ||
            iabs_s32((i32)det.body_x-bx)>2*radius || iabs_s32((i32)det.body_y-by)>2*radius)
            memset(&det,0,sizeof(det));
    }
    if (have_keyframe_res) {
        v10.kf_seq=kf_seq;
        v10.kf_tick=kf_seq==cur->seq?cur->capture_tick:g_infer_cap_tick;
        event_flags|=F_KF;
    }
    /* Only a body detection can resolve a previous competition. */
    if (have_keyframe_res && det.body_valid && sticky_down &&
        (!hold.id || det.class_id==hold.cls)) hold.competition=det.pad_det>1;
    int empty_kf=have_keyframe_res && !det.head_valid && !det.body_valid && !det.eye_valid;
    if (trk_class_ok && (hold.id || !have_keyframe_res || empty_kf || kf_seq < cur->seq)) {
        L1Tracker saved=g_trk;
        int trc = tracker_step_interframe(cur->l1_w, cur->l1_h, pan_gx, pan_gy, 42u, &trk_dx, &trk_dy);
        if (trc>0 && !subject_accept(0,sticky_down)) {
            /* The match updated the adaptive template speculatively. Undo
               it and discard NCC state before testing a detector result. */
            g_trk=saved;photo.epoch=0;trk_dx=trk_dy=0;
            ++hold.doubt;
            trc=!(conflict_info&135u) && soft_conflict(hold.doubt,v10.last_tick-hold.seen)?0:-1;
        } else if (trc>0) hold.doubt=0;
        if (trc > 0) {
            event_flags|=F_MATCH;
            inter_ok = 1;
        } else if (from_stock) {
            tracker_clear_soft();trk_class_ok=0;
        } else if (trc < 0) {
            if (!(lock_event&(LOCK_REJECT|LOCK_TIMEOUT))) lock_event|=LOCK_BLANK;
            /* Flat-sky / uniform background hard reject -> clear immediately WITHOUT bumping g_track_epoch! */
            if (!have_keyframe_res) {
                tracker_clear_soft();
                trk_class_ok = 0;
            }
        } else if (!have_keyframe_res || empty_kf || hold.doubt || (hold.id && sticky_down)) {
            u32 max_coast=v10_coast_ok(&g_trk)?coast_limit(g_cp_snap.rt.rt_area_mode,g_trk.class_id):0;
            i32 px=((i32)g_trk.box[0]+g_trk.box[2])/2+pan_gx+v10_predict(g_trk.vx)/2;
            i32 py=((i32)g_trk.box[1]+g_trk.box[3])/2+pan_gy+v10_predict(g_trk.vy)/2;
            if ((lock_event&LOCK_BLANK) || (hold.doubt && !soft_conflict(hold.doubt,v10.last_tick-hold.seen))) max_coast=0;
            if (hold.id && (g_trk.inter_frames>=45u || v10.last_tick-hold.anchor>1500000ull)) max_coast=0;
            if (!v10.mode && !prediction_ok(sticky_down,g_trk.miss_streak,
                    px-((i32)g_trk.box[0]+g_trk.box[2])/2,
                    py-((i32)g_trk.box[1]+g_trk.box[3])/2,
                    g_trk.box[2]-g_trk.box[0],g_trk.box[3]-g_trk.box[1],
                    v10.last_tick-v10.observation)) max_coast=0;
            if ((u32)px<cur->l1_w && (u32)py<cur->l1_h && g_trk.miss_streak < max_coast) {
                ++g_trk.miss_streak;
                ++g_trk.inter_frames;
                ++g_st.trk_short_coasts;
                i32 cdx = (i32)pan_gx + v10_predict(g_trk.vx) / 2;
                i32 cdy = (i32)pan_gy + v10_predict(g_trk.vy) / 2;
                tracker_shift_box(&g_trk, cdx, cdy);
                g_trk.vx = (i16)((i32)g_trk.vx / 2);
                g_trk.vy = (i16)((i32)g_trk.vy / 2);
                trk_dx = (i16)cdx;
                trk_dy = (i16)cdy;
                inter_coasted = 1;
            } else {
                if (!have_keyframe_res || empty_kf) {
                    tracker_clear_soft();
                    trk_class_ok = 0;
                }
            }
        }
    }
    hist_ring_push(cur->seq, g_track_epoch, pan_gx, pan_gy, trk_dx, trk_dy, (u8)(inter_ok ? 1u : 0u));

    if (got_small) {
        local_consume(trk_class_ok && inter_ok && !inter_coasted,cur->seq);
        event_flags|=F_LOCAL;
    }
    if (got_spec_local_async && (!trk_class_ok || !inter_ok)) {
        got_spec_local_async=0;
        g_spec_local_burst_cnt=SPEC_LOCAL_BURST_MAX;
    }
    if (got_spec_local_async && trk_class_ok) {
        if (!eye_allowed(g_trk.class_id,g_trk.box[2]-g_trk.box[0],g_trk.box[3]-g_trk.box[1],
                         g_trk.score,spec_local_det.eye_score)) spec_local_bits&=~1u;
        apply_spec_local_result_to_tracker(&spec_local_det, spec_local_bits, cur->l1_w, cur->l1_h);
        if (spec_local_bits & 1u) {
            g_trk.miss_streak = 0u;
            inter_ok = 1;
        }
    }

    int have_target = 0;
    P1DetResult active_det;
    P1AfSelection sel;
    memset(&active_det, 0, sizeof(active_det));
    memset(&sel, 0, sizeof(sel));

    if (have_keyframe_res) {
        memcpy(g_st.last_pts, det.raw_pts, sizeof(g_st.last_pts));

        /* Stage-2 L0 96x96 eye refinement right after Stage-1 hit:
         *   - Track B-v6 A1SPEC6 eye classes (BIRD, future HUMAN/ANIMAL): 45.7 KB L0 96x96 refiner (72-87% eye accuracy!)
         *   - Legacy A1MOD2 fallback: EYE_*_V2.BIN */
        int want_stage2_spec = (p1_det_get_fmt() == P1_DET_FMT_A1SPEC6 && det.body_valid &&
                                p1_det_has_stage2() && p1_det_stage2_fmt() == P1_DET_FMT_A1SPEC6 &&
                                p1_det_stage2_class() == det.class_id && p1_det_class_has_eye(det.class_id) &&
                                rt_allow_stage2_spec());
        int want_stage2_v2   = (p1_det_get_fmt() == P1_DET_FMT_A1MOD2 && det.head_valid &&
                                ((p1_det_has_stage2() && p1_det_stage2_class() == det.class_id) || g_test_force_l0_crop));
        if ((!protect || !g_infer_active) && (want_stage2_spec || want_stage2_v2)) {
            u32 ox = 0u, oy = 0u, cx_l0 = 0u, cy_l0 = 0u;
            if (want_stage2_spec) {
                compute_spec_local_seed_l0(&det, cur->l1_w, cur->l1_h, l0_w, l0_h, &cx_l0, &cy_l0);
            } else {
                cx_l0 = ((u32)det.head_x * l0_w) / (u32)cur->l1_w;
                cy_l0 = ((u32)det.head_y * l0_h) / (u32)cur->l1_h;
            }
            if (grab_l0_crop_uyvy(cur, cx_l0, cy_l0, g_l0_crop_buf, &ox, &oy)) {
                if (p1_det_has_stage2() && p1_det_stage2_class() == det.class_id) {
                    u32 loc_us = 0u;
                    int rbits = run_l0_crop_stage2(g_l0_crop_buf, ox, oy, l0_w, l0_h,
                                                   g_cam_orient, &det, &loc_us);
                    if (want_stage2_spec && loc_us > 0u) g_st.spec_local_us_last = loc_us;
                    if ((rbits&1) && !eye_allowed(det.class_id,det.body_box_l1[2]-det.body_box_l1[0],
                        det.body_box_l1[3]-det.body_box_l1[1],det.body_score,det.eye_score)) {
                        det.eye_valid=0;rbits&=~1;
                    }
                    if (rbits & 1) {
                        ++g_st.l0_eye_hits;
                    }
                }
            }
        }

        if (det.head_valid) ++g_st.head_hits;
        if (det.body_valid) ++g_st.body_hits;
        if (det.head_valid && det.body_valid) ++g_st.both_hits;

        p1_det_select_af_target(&det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sel);

        int anchored=0;
        /* Late results are search hints only. Only a full history and a
           current YUV snap can create a fresh position, never a stale eye. */
        if(late_review) {
            int found=0;
            for(u32 j=0;j<HIST_RING_LEN;++j)
                if(g_hist_ring[j].valid && g_hist_ring[j].epoch==g_track_epoch && g_hist_ring[j].seq==kf_seq) found=1;
            if(!found || !det.body_valid || det.body_score<500 || v10.frame_us>150000)
                sel.af_kind=P1S3_TGT_NONE;
            else {
                det.eye_valid=det.part_aux_valid=det.head_valid=0;
                p1_det_select_af_target(&det,cur->l1_w,cur->l1_h,l0_w,l0_h,&sel);
            }
        }
        if (sel.af_kind != P1S3_TGT_NONE) {
            /* Do not accept a delayed positive on a now-empty frame. Preserve
             * an independently verified interframe track if the re-snap fails. */
            L1Tracker previous=g_trk;
            anchored=tracker_anchor_from_det(&det,&sel,kf_yc_ptr,kf_seq,cur->seq,
                                             kf_l1_stride,cur->l1_w,cur->l1_h);
            if (anchored && !subject_accept(1,sticky_down)) {
                photo.epoch=0;
                anchored=0;
            }
            if (!anchored) {
                g_trk=previous;
                event_flags|=F_RESNAP_FAIL;
            }
        }
        if (anchored) {
            hold.doubt=0;
            rt_anchor_id=g_trk.trk_id;
            rt_anchor_tick=v10.kf_tick;
            event_flags|=F_NEW_ANCHOR;
            if (kf_seq < cur->seq) {
                event_flags|=F_MATCH;
                tracker_build_det(&active_det);
                p1_det_select_af_target(&active_det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sel);
            } else {
                active_det = det;
            }
            have_target = 1;

            /* Record highest-scoring accepted keyframe PNG for telemetry */
            i32 rank = det.eye_valid ? (det.eye_score + 200000)
                     : (det.head_valid ? (det.head_score + 100000) : det.body_score);
            if (!g_st.best_valid || rank > g_st.best_rank_score) {
                g_st.best_valid      = 1u;
                g_st.best_moni_seq   = kf_seq;
                g_st.best_w          = cur->l1_w;
                g_st.best_h          = cur->l1_h;
                g_st.best_stride     = kf_l1_stride;
                g_st.best_bytes      = kf_l1_bytes;
                g_st.best_fnv32      = fnv1a_32(kf_yc_ptr, kf_l1_bytes);
                g_st.best_rank_score = rank;
                g_st.best_af_kind    = sel.af_kind;
                g_st.best_af_cx      = sel.af_cx;
                g_st.best_af_cy      = sel.af_cy;
                memcpy(g_st.best_pts, det.raw_pts, sizeof(g_st.best_pts));
                memcpy(g_best_yc, kf_yc_ptr, kf_l1_bytes);
            }
         } else if (trk_class_ok && ((v10.mode && g_rt_enabled && inter_ok && !inter_coasted &&
                    !g_trk.miss_keyframes && g_rt_pol.bound_subject==g_trk.trk_id &&
                    g_trk.kf_hits>=2 && g_trk.score>=500 && v10.last_tick-rt_anchor_tick<=800000ull) ||
                    can_hold_keyframe(!g_cp_snap.rt.rt_area_mode,g_trk.kf_hits,
                    g_trk.miss_keyframes,inter_ok,inter_coasted) ||
                    (inter_ok && !sticky_down && !v10.mode && hold.passive && g_trk.kf_hits>=2 &&
                     g_trk.miss_keyframes==2 && v10.last_tick-hold.anchor<=1000000ull) ||
                    (subject_continuous() && keep_verified(inter_ok,hold.doubt,
                       g_trk.miss_keyframes,v10.last_tick-hold.anchor,!!(event_flags&F_RESNAP_FAIL))) ||
                    (hold.id && hold.doubt && inter_coasted && soft_conflict(hold.doubt,v10.last_tick-hold.seen)))) {
            ++g_trk.miss_keyframes;
            ++g_st.tracker_coasts;
            tracker_build_det(&active_det);
            p1_det_select_af_target(&active_det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sel);
            have_target = (sel.af_kind != P1S3_TGT_NONE) ? 1 : 0;
        } else {
            tracker_clear_soft();
        }

        i32 pk_score = (p1_det_get_fmt() == P1_DET_FMT_A1SPEC6 || p1_det_get_fmt() == P1_DET_FMT_A1SPEC6_ALL ||
                        p1_det_get_fmt() == P1_DET_FMT_A1YOLO2_192 || p1_det_get_fmt() == P1_DET_FMT_A1YOLO1)
                       ? det.body_score : det.head_score;
        if (!g_peak_init || pk_score > g_st.peak_head_score) {
            g_peak_init          = 1;
            g_st.peak_valid      = 1u;
            g_st.peak_moni_seq   = kf_seq;
            g_st.peak_w          = cur->l1_w;
            g_st.peak_h          = cur->l1_h;
            g_st.peak_stride     = kf_l1_stride;
            g_st.peak_bytes      = kf_l1_bytes;
            g_st.peak_fnv32      = fnv1a_32(kf_yc_ptr, kf_l1_bytes);
            g_st.peak_head_score = pk_score;
            memcpy(g_st.peak_pts, det.raw_pts, sizeof(g_st.peak_pts));
            memcpy(g_peak_yc, kf_yc_ptr, kf_l1_bytes);
        }
    } else if (inter_ok || inter_coasted) {
        /* 60 Hz inter-frame YUV tracking (or bounded short-miss inertial coast) while YOLO runs! */
        tracker_build_det(&active_det);
        p1_det_select_af_target(&active_det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sel);
        have_target = (sel.af_kind != P1S3_TGT_NONE) ? 1 : 0;
    }

    u64 vision_done=clock_ns(CLOCK_MONOTONIC);
    wide_lead(have_target && inter_ok && !inter_coasted && !g_trk.miss_keyframes);
    if (lead_x || lead_y) ++small_log.lead;
    /* Only a live, in-bounds tracker result may drive either consumer.
     * Existing keyframe/FB/coast logic above owns loss decisions. */
    if (!have_target || !g_trk.active || !g_trk.trk_id || sel.af_kind==P1S3_TGT_NONE ||
        sel.af_x0>=sel.af_x1 || sel.af_y0>=sel.af_y1 || sel.af_x1>l0_w || sel.af_y1>l0_h)
        have_target=0;
    int verified_manual=manual && have_target && g_trk.class_id==desired_class &&
        g_trk.kf_hits>=2 && g_trk.score>=500 && !g_trk.miss_streak && !hold.doubt &&
        g_trk.miss_keyframes<=1 && rt_anchor_id==g_trk.trk_id && rt_anchor_tick &&
        v10.last_tick-rt_anchor_tick<=800000ull &&
        ((event_flags&F_NEW_ANCHOR) || (inter_ok && !inter_coasted && (event_flags&F_MATCH)));
    if(manual && native_busy && !verified_manual) { have_target=0; event_flags|=F_STOCK; }
    if (have_target) {
        g_last_detect_ns = now_ns;
        u32 act_cls = (active_det.class_id != P1S3_CLS_NONE) ? active_det.class_id : desired_class;
        g_st.active_class_id = act_cls;

        /* Guide the matching stock eye engine only. */
        u32 prop_flags = ring_flags;
        if(verified_manual && act_cls==desired_class) prop_flags|=P1S3_PF_OVERRIDE_STOCK;
        if (g_menu_mode == MENU_ALL) {
            int same_stock = ((act_cls == P1S3_CLS_BIRD   && subj == 3u) ||
                              (act_cls == P1S3_CLS_ANIMAL && subj == 2u) ||
                              (act_cls == P1S3_CLS_HUMAN  && subj == 0u));
            prop_flags = P1S3_PF_AF_EN | ((subj == 0u) ? P1S3_PF_RING_HUMAN : P1S3_PF_RING_BIRD_ANIM);
            if (same_stock) {
                if (act_cls == P1S3_CLS_BIRD || act_cls == P1S3_CLS_ANIMAL) prop_flags |= P1S3_PF_GUIDE_EN;
            }
        }

        /* Track A-v9 CP Real-Time Tracking H8/H9 permit policy (only active when M+0x818==1 && S1 RT active!) */
        P1S3RtExt rt_ext;
        if ((event_flags&F_MATCH) && inter_ok && !inter_coasted && g_cp_snap.rt.rt_active && g_cp_snap.rt.rt_stock_id &&
            rt_quality_good(&g_cp_snap) && g_rt_pol.bound_subject==g_trk.trk_id) {
            rt_match_seq=cur->seq;rt_match_id=g_trk.trk_id;
        }
        int rt_ok = rt_policy_step(&g_cp_snap.rt, cur->seq, (!inter_coasted || g_trk.miss_streak == 1u),
                                   act_cls, &sel, l0_w, l0_h, &rt_ext);
        g_cur_rt_engaged = rt_ok ? 1u : 0u;
        if (rt_ok) {
            prop_flags = (prop_flags | P1S3_PF_RT | P1S3_PF_AF_EN) & ~P1S3_PF_SUPPRESS_STOCK;
            /* When real Bird/Animal eye is clear and HumanRing fired off-face (!stock_human_owns_rt),
             * assert P1S3_PF_OVERRIDE_STOCK so untouched CP Page 1 H8/H9 do not D_EYE ping-pong while
             * AP/H10 keep tracking and pulling STAPLE onto the person (yields immediately once on-face). */
            if (g_cp_snap.stock.valid && g_cp_snap.stock.eye_clear &&
                !g_cp_snap.stock.human_clear && !stock_human_owns_rt(&g_cp_snap)) {
                prop_flags |= P1S3_PF_OVERRIDE_STOCK;
            }
        }

        if (g_cp_snap.rt.rt_area_mode && (g_cp_snap.rt.rt_active || (!g_rt_enabled && g_native_ui)) && !rt_ok) {
            if (g_prop_active_on_cp) send_cp_proposal(0,0,0,0,0,0,320,213,640,426);
        } else send_cp_proposal_ex(prop_flags, cur->seq, cur->capture_tick, act_cls,
                            &sel, &active_det, cur->l1_w, cur->l1_h, (u16)l0_w, (u16)l0_h,
                            rt_ok ? &rt_ext : 0);
        int h10_mode = (rt_ok && !inter_coasted) ? 1 :
                       ((!inter_coasted && h10_lost_rescue_ctx) ? (g_s1_had_rt_active ? 3 : 2) : 0);
        (void)h10_rt_reanchor_step(h10_mode, prop_flags, &g_cp_snap.rt,
                                   cur->seq, cur->capture_tick, &sel, l0_w, l0_h);

        u32 hud_mode = HUD_MODE_AF_BODY;
        if (sel.af_kind == P1S3_TGT_L0_EYE) hud_mode = HUD_MODE_AF_L0_EYE;
        else if (sel.af_kind == P1S3_TGT_HEAD) hud_mode = HUD_MODE_AF_HEAD;

        /* Non-blocking toast + Track A-v8 golden-amber auxiliary part reticle (cockpit/front/head)! */
        if (!g_native_ui && (g_prop_uncertain || !g_prop_active_on_cp))
            hud_publish_target(UHUD_MODE_ARMED,320,213,0,0,0,0,0,0);
        else hud_publish_target_ex(hud_mode, cur->l1_w, cur->l1_h,
                              active_det.head_valid, active_det.head_box_l1,
                              active_det.body_valid, active_det.body_box_l1,
                              active_det.eye_valid, active_det.eye_box_l0,
                              active_det.part_aux_valid, active_det.part_aux_box_l1);
    } else {
        P1S3RtExt rt_dummy;
        (void)rt_policy_step(&g_cp_snap.rt, cur->seq, 0, P1S3_CLS_NONE, 0, l0_w, l0_h, &rt_dummy);
        h10_disarm_cp();
        g_cur_rt_engaged = 0u;
        if (g_prop_active_on_cp)
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, cur->l1_w, cur->l1_h, (u16)l0_w, (u16)l0_h);
        wide_drop();
        g_cur_af_in_focus=0;
        hud_publish_target(UHUD_MODE_ARMED, cur->l1_w, cur->l1_h, 0u, 0, 0u, 0, 0u, 0);
    }

    if (got_spec_local_async) event_flags |= F_LOCAL;
    if (inter_coasted && !(event_flags&F_NEW_ANCHOR)) event_flags |= F_PREDICT;
    if (have_target) event_flags |= F_TARGET;
    else if (hold.id) lock_event|=LOCK_LOST;
    if (g_cp_snap.rt.rt_active && g_rt_enabled && have_target && !g_rt_pol.hits) event_flags |= F_CONFLICT;
    u64 post_done=clock_ns(CLOCK_MONOTONIC);
    u32 row=v10_log.count%256;
    v10_record(event_flags,now_ns);

    /* Save current Y plane & coarse thumbnail as previous frame for next 60 Hz step's global pan + FB check */
    u8 *spare=g_prev_y; g_prev_y=g_cur_y; g_cur_y=spare;
    memcpy(g_prev_thumb, g_cur_thumb, sizeof(g_prev_thumb));
    g_prev_y_valid = 1u;
    g_prev_y_w = cur->l1_w;
    g_prev_y_h = cur->l1_h;

    /* Dispatch next async 3T job AFTER finishing all reads of previous g_infer_yc! */
    if (need_dispatch_async && g_infer_active && !g_test_mode && mb.pending &&
        mb.latest.epoch==g_track_epoch && mb.latest.seq==cur->seq &&
        !__atomic_load_n(&g_ai_pause_req,__ATOMIC_ACQUIRE)) {
        next_job_rt=(mail_mode>>3)&1u; next_job_large=active_large && g_active_model_ptr==g_spec_body_buf && !g_spec_loaded_fast;
        int dispatched_local = 0;
        int small=p1_det_get_fmt()==P1_DET_FMT_A1SPEC6 && cur->l0_w==640 &&
            cur->l0_h==cur->l1_h*2u && local_eligible(desired_class);
        if(sticky_down && (hold.doubt || g_trk.miss_keyframes || (hold.id && !have_target))) protect=1;
        if (!protect && (small || can_run_spec_local_burst(cur, desired_class))) {
            P1DetResult loc_det;
            tracker_build_det(&loc_det);
            u32 sx = 0u, sy = 0u, lox = 0u, loy = 0u;
            if (small) {
                sx=g_trk.box[0]+g_trk.box[2]; sy=g_trk.box[1]+g_trk.box[3];
            } else compute_spec_local_seed_l0(&loc_det, cur->l1_w, cur->l1_h, l0_w, l0_h, &sx, &sy);
            if (grab_l0_crop_uyvy(cur, sx, sy, g_infer_l0_crop, &lox, &loy)) {
                if (small) {
                    ++small_log.issued; local_subject=g_trk.trk_id;
                    u32 w=g_trk.box[2]-g_trk.box[0],h=g_trk.box[3]-g_trk.box[1];
                    local_side=local_context(desired_class,w>h?w:h,lox,loy,l0_h);
                    if (local_side<96) ++perf11.issued_zoom;
                    lox+=(96-local_side)/2; loy+=(96-local_side)/2;
                }
                g_infer_is_spec_local = small?2u:1u;
                g_infer_roi_subject   = g_trk.trk_id;
                g_infer_is_l0_tele    = 0u;
                g_infer_local_ox      = lox;
                g_infer_local_oy      = loy;
                g_infer_tele_l0_w     = l0_w;
                g_infer_tele_l0_h     = l0_h;
                g_infer_res           = loc_det;
                g_infer_cls           = desired_class;
                g_infer_mask          = desired_mask;
                g_infer_seq           = cur->seq;
                g_infer_epoch         = g_track_epoch;
                g_infer_cap_tick      = cur->capture_tick;
                g_infer_orient        = g_cam_orient;
                dispatched_local      = 1;
            }
        }
        if (!dispatched_local) {
            g_spec_local_burst_cnt = 0u;
            g_infer_is_spec_local  = 0u;
            for(u32 row=0;row<cur->l1_h;row++)
                memcpy(g_infer_l1_snap+640*row,g_yc_cur+2*cur->l1_stride*row,640);
            g_infer_l1_bytes=640*cur->l1_h;
            g_infer_l1_stride=320;

            u32 tele_ox = 0u, tele_oy = 0u, band_bytes = 0u, l0_stride = 0u;
            int use_tele = !protect && select_l0_tele_roi(cur, l0_w, l0_h, &tele_ox, &tele_oy);
            if (use_tele && grab_l0_tele_band(cur, tele_oy, cur->l1_h, g_infer_yc, sizeof(g_infer_yc),
                                              &band_bytes, &l0_stride)) {
                ++small_log.tele;
                g_infer_is_l0_tele = 1u;
                g_infer_tele_ox    = tele_ox;
                g_infer_tele_oy    = tele_oy;
                g_infer_tele_l0_w  = l0_w;
                g_infer_tele_l0_h  = l0_h;
                g_infer_req_bytes  = band_bytes;
                g_infer_stride     = l0_stride;
            } else {
                memcpy(g_infer_yc, g_yc_cur, req_bytes);
                g_infer_is_l0_tele = 0u;
                g_infer_tele_ox    = 0u;
                g_infer_tele_oy    = 0u;
                g_infer_tele_l0_w  = l0_w;
                g_infer_tele_l0_h  = l0_h;
                g_infer_req_bytes  = req_bytes;
                g_infer_stride     = cur->l1_stride;
            }
            last_key_tele=g_infer_is_l0_tele;
            g_infer_roi_subject=last_key_tele && g_trk.active ? g_trk.trk_id : 0u;
            ++g_tele_dispatch_cnt;

            g_infer_w         = cur->l1_w;
            g_infer_h         = cur->l1_h;
            g_infer_cls       = desired_class;
            g_infer_mask      = desired_mask;
            g_infer_seq       = cur->seq;
            g_infer_epoch     = g_track_epoch;
            g_infer_cap_tick  = cur->capture_tick;
            g_infer_orient    = g_cam_orient;
            {
                u16 atrk_cx = g_trk.active ? (u16)((g_trk.box[0] + g_trk.box[2]) / 2u) : 0u;
                u16 aroi_cx = g_area_roi.active ? (u16)(((u32)g_area_roi.cx_l0 * cur->l1_w) / l0_w) : 0u;
                g_infer_rot_wx0 = rot_select_win_x0(cur->l1_w, cur->l1_h, g_cam_orient,
                                                    (int)g_infer_is_l0_tele,
                                                    (int)g_trk.active, atrk_cx,
                                                    (int)g_area_roi.active, aroi_cx,
                                                    g_rot_scan_cnt);
                if ((g_cam_orient == 1u || g_cam_orient == 3u) &&
                    !g_infer_is_l0_tele && !g_trk.active && !g_area_roi.active) {
                    ++g_rot_scan_cnt;
                }
            }
            g_infer_has_prev  = track_hint(g_trk.active && (desired_mask & (1u << g_trk.class_id)),g_infer_is_l0_tele);
            g_infer_prev_cls  = g_infer_has_prev ? g_trk.class_id : P1S3_CLS_NONE;
            g_infer_prev_cx   = g_infer_has_prev ? (u16)((g_trk.box[0] + g_trk.box[2]) / 2u) : 0u;
            g_infer_prev_cy   = g_infer_has_prev ? (u16)((g_trk.box[1] + g_trk.box[3]) / 2u) : 0u;
            if (g_infer_is_l0_tele && g_infer_has_prev) {
                i32 rx = (i32)((g_infer_prev_cx * l0_w) / cur->l1_w) - (i32)g_infer_tele_ox;
                i32 ry = (i32)((g_infer_prev_cy * l0_h) / cur->l1_h) - (i32)g_infer_tele_oy;
                if (rx >= 0 && rx < (i32)cur->l1_w && ry >= 0 && ry < (i32)cur->l1_h) {
                    g_infer_prev_cx = (u16)rx;
                    g_infer_prev_cy = (u16)ry;
                } else {
                    g_infer_has_prev = 0;
                }
            }
            map_area_roi_to_input((int)g_infer_is_l0_tele, g_infer_tele_ox, g_infer_tele_oy,
                                  l0_w, l0_h, cur->l1_w, cur->l1_h,
                                  &g_infer_area_roi_on, &g_infer_area_roi_x0, &g_infer_area_roi_y0,
                                  &g_infer_area_roi_x1, &g_infer_area_roi_y1,
                                  &g_infer_area_roi_cx, &g_infer_area_roi_cy);
        }
        if(!mb_send(mail_state,clock_ns(CLOCK_MONOTONIC)))return withdraw_untrusted();
        __atomic_store_n(&g_async_state, 1u, __ATOMIC_RELEASE);
        __atomic_fetch_add(&g_async_gen, 1u, __ATOMIC_RELEASE);
        futex_wake_all(&g_async_gen);
    }

    perf11.row[row].seq=cur->seq;
    perf11.row[row].score=g_trk.active ? g_trk.score : 0;
    perf11.row[row].hits=g_trk.active ? g_trk.kf_hits : 0;
    perf11.row[row].decision=rt_reason;
    perf11.row[row].pre_us=(u32)((td0-now_ns)/1000);
    perf11.row[row].dma_us=g_st.dma_us_last;
    perf11.row[row].vision_us=(u32)((vision_done-td1)/1000);
    perf11.row[row].post_us=(u32)((post_done-vision_done)/1000);
    perf11.row[row].roi=roi_event | (g_cp_snap.rt.rt_active ?
        (0x80000000u | ((g_cp_snap.quality_1516&0xffff00u)) |
         ((g_cp_snap.quality_48&1u)<<24) | (rt_diag<<25) | (bind_detail<<4)) :
        (0x40000000u | ((active_large?2u:g_fast_mode)<<8) | (active_interp<<7) | nc_trace));
    perf11.row[row].loop_us=(u32)((clock_ns(CLOCK_MONOTONIC)-now_ns)/1000);
    return 0u;
}

/* ==================== Unified AI Thread, Suspend Pause & Shutdown ==================== */

/* Start-to-start budget. Never spin or ask CP to wait for the coordinator. */
__attribute__((used,noinline)) static u32 pace_us(u32 models,u32 fresh,u64 elapsed) {
    if (!models) return 50000;
    if (!fresh) return 4000;
    return elapsed>=16167000ull ? 500u : 16667u-(u32)(elapsed/1000);
}
static void *uai_coord_thread(void *arg) {
    (void)arg;
    /* Short coordinator bursts take precedence over our nice +10 inference
       workers, while still yielding to normal camera threads. */
    if (!g_test_mode) (void)sc6(SYS_setpriority,0,0,5,0,0,0);
    u64 last_pub_ns = clock_ns(CLOCK_MONOTONIC);
    for (;;) {
        if (__atomic_load_n(&g_ai_stop_req, __ATOMIC_ACQUIRE)) break;
        if (__atomic_load_n(&g_ai_pause_req, __ATOMIC_ACQUIRE)) {
            if (!__atomic_load_n(&g_ai_paused_ack, __ATOMIC_ACQUIRE)) {
                wait_async_idle();
                if (g_prop_active_on_cp && ubus_dma_is_ready()) {
                    send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
                }
                tracker_reset();
                rt_policy_reset();
                __atomic_store_n(&g_ai_paused_ack, 1u, __ATOMIC_RELEASE);
            }
            sys_sleep_ms(15u);
            continue;
        }
        if (__atomic_load_n(&g_ai_paused_ack, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&g_ai_paused_ack, 0u, __ATOMIC_RELEASE);
        }

        u64 start=clock_ns(CLOCK_MONOTONIC);
        if (uptp_is_turbo_client_active(start)) {
            uptp_service_async_af();
            continue;
        }
        u32 prev=g_last_inferred_seq;
        (void)step3_step_once();
        u32 fresh=prev!=g_last_inferred_seq;

        u64 now = clock_ns(CLOCK_MONOTONIC);
        if (now - last_pub_ns >= 1000000000ull) {
            publish_status(0);
            last_pub_ns = now;
        }
        ubus_sleep_us(pace_us(g_ai_models_present,fresh,clock_ns(CLOCK_MONOTONIC)-start));
    }
    return 0;
}

void uai_start_thread(void) {
    if (g_test_mode || !g_ai_booted || g_ai_thread_running) return;
    pthread_create_fn pc = (pthread_create_fn)dlsym(RTLD_DEFAULT, "pthread_create");
    if (!pc) return;
    if (pc(&g_ai_coord_tid, 0, uai_coord_thread, 0) == 0) {
        g_ai_thread_running = 1u;
    }
}

void uai_pause_for_suspend(int include_status_dump) {
    if (!g_ai_booted) return;
    __atomic_store_n(&g_ai_pause_req, 1u, __ATOMIC_RELEASE);
    if (g_ai_thread_running && !g_test_mode) {
        for (u32 i = 0u; i < 60u; ++i) {
            if (__atomic_load_n(&g_ai_paused_ack, __ATOMIC_ACQUIRE)) break;
            sys_sleep_ms(5u);
        }
    } else {
        wait_async_idle();
        h10_disarm_cp();
        if (g_prop_active_on_cp && ubus_dma_is_ready()) {
            send_cp_proposal(0u, 0u, 0ull, 0u, 0, 0, 320u, 213u, 640u, 426u);
        }
        tracker_reset();
        rt_policy_reset();
        __atomic_store_n(&g_ai_paused_ack, 1u, __ATOMIC_RELEASE);
    }
    hud_publish_target(UHUD_MODE_HIDDEN, 320u, 213u, 0u, 0, 0u, 0, 0u, 0);
    if (include_status_dump && __atomic_load_n(&g_ai_paused_ack,__ATOMIC_ACQUIRE)) {
        if (ubus_dma_is_ready()) {
            (void)read_cp_ro(P1S3_HDR_VA, (u8 *)&g_cp_snap, P1S3_HDR_SIZE);
        }
        publish_status(1);
    }
}

void uai_resume_from_suspend(void) {
    if (!g_ai_booted) return;
    __atomic_add_fetch(&wake_request,1u,__ATOMIC_RELEASE);
    __atomic_store_n(&g_ai_reprobe_req, 1u, __ATOMIC_RELEASE);
    __atomic_add_fetch(&menu_generation,1,__ATOMIC_RELEASE);
    __atomic_store_n(&g_ai_pause_req, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_ai_paused_ack, 0u, __ATOMIC_RELEASE);
}

void uai_shutdown_all(u32 exit_reason) {
    if (!g_ai_booted) return;
    g_st.state = P1S3_ST_STOPPING;
    g_st.exit_reason = exit_reason;

    __atomic_store_n(&g_ai_stop_req, 1u, __ATOMIC_RELEASE);
    if (g_ai_thread_running) {
        pthread_join_fn pj = g_pjoin ? g_pjoin : (pthread_join_fn)dlsym(RTLD_DEFAULT, "pthread_join");
        if (pj) (void)pj(g_ai_coord_tid, 0);
        g_ai_thread_running = 0u;
    }

    hud_publish_target(UHUD_MODE_HIDDEN, 320u, 213u, 0u, 0, 0u, 0, 0u, 0);
    /* Workers cannot exit while the master owns their layer barrier. */
    wait_async_idle();
    pool_stop();
    if (!ubus_dma_is_ready()) (void)ubus_dma_setup();
    (void)ubus_uipc_setup(clock_ns(CLOCK_MONOTONIC));
    if (ubus_dma_is_ready()) {
        cp_uninstall_clean();
    }

    g_st.state = P1S3_ST_EXITED_STOCK;
    publish_status(1);
    g_ai_booted = 0u;
}

u32 uai_step_once_test(void) {
    return step3_step_once();
}

/* ==================== Offline Coexistence COSIM Test Exports ==================== */
__attribute__((visibility("default")))
u32 unified_test_ai_step(void) { return step3_step_once(); }
__attribute__((visibility("default")))
const P1S3StatusHeader *unified_test_ai_status(void) {
    uhud_get_stats(&g_st.hud_ui_ticks, &g_st.hud_draws, &g_st.hud_green_draws,
                   &g_st.hud_white_draws, &g_st.spec_part_hud_draws,
                   &g_st.hud_hides, &g_st.hud_rejects, &g_st.hud_invalidates,
                   &g_st.hud_canvas_wh);
    g_st.menu_opens        = umenu_get_opens();
    g_st.c3_press_count    = umenu_get_presses();
    g_st.fast_mode_enabled = uai_get_fast_mode()==1;
    g_st.fast_avail_mask   = g_fast_avail_mask;
    g_st.spec_avail_mask   = g_spec_avail_mask;
    g_st.avail_class_mask  = g_avail_class_mask;
    g_st.rt_enabled        = g_rt_enabled;
    g_st.ai_enabled        = g_ai_enabled;
    return &g_st;
}
__attribute__((visibility("default")))
u32 unified_test_ai_cp_mask(void) { return g_cp_installed_mask; }
__attribute__((visibility("default")))
u32 unified_test_h10_installed(void) { return g_cp_h10_installed; }
__attribute__((visibility("default")))
u32 unified_test_ftdmf_hooks_mask(void) { return g_cp_ftdmf_hooks_mask; }
__attribute__((visibility("default")))
u32 unified_test_h10_ap_reqs(void) { return g_h10_ap_reqs; }
__attribute__((visibility("default")))
int unified_test_h10_step(int rt_ok, u32 prop_flags, const P1S3RtState *rt,
                          u32 cur_seq, u64 cap_tick, const P1AfSelection *sel) {
    return h10_rt_reanchor_step(rt_ok, prop_flags, rt, cur_seq, cap_tick, sel, 640u, 426u);
}
__attribute__((visibility("default")))
u32 unified_test_ai_models_present(void) { return g_ai_models_present; }
__attribute__((visibility("default")))
void unified_test_ai_set_force_l0_tele(int mode) { g_test_force_l0_tele = mode; }
__attribute__((visibility("default")))
void unified_test_ai_set_track_only(int enable) { g_test_force_track_only = enable ? 1 : 0; }
__attribute__((visibility("default")))
void unified_test_ai_set_force_orient(int orient) { g_test_force_orient = orient; }
__attribute__((visibility("default")))
u32 unified_test_ai_get_orient(void) { return g_cam_orient; }

