#ifndef A1_UNIFIED_SHARED_H
#define A1_UNIFIED_SHARED_H

#include <stdint.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef int16_t  i16;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

/*
 * ILCE-1 (gen-1) official 4.00 — Unified All-in-One Card-Loaded Plugin:
 *   1) 30 fps Rolling Pre-Capture V1.67 (CP BOOT_GAP Page 0: 0x0010A000, Data: 0x0010C000..0x001112FF)
 *   2) Movie Animal/Bird Eye AF Unlock (Phase 2 pure-RAM CP + AP FeatureManager key 7)
 *   3) AI Subject Recognition Track A-v9 (CP BOOT_GAP Page 1: 0x0010B000, Data: 0x00112000..0x00112FFF)
 *      - Dual-resident 6.2 Hz V6/A1YOLO2 + ~12 Hz Fast ALL_160/P4 + 9-hook H8/H9 RT Tracking Correction!
 *   4) Single unassigned C-key (C3/C1/C2/C4) toggles pre-capture. Settings live in Sony's native menu.
 */

/* Stable setting IDs for option availability */
enum {
    UM_PC_STEP    = 0u,  /* Cycle Pre-Capture window: 0.1 -> 0.3 -> 0.5 -> 0.7 -> 1.0 s (and turn ON) */
    UM_PC_TOGGLE  = 1u,  /* Toggle Pre-Capture ON <-> OFF (PCOF / PCON) */
    UM_AI_TOGGLE  = 2u,  /* Toggle AI Recognition ON <-> OFF (AIOF / AION) */
    UM_AI_ALL     = 3u,  /* AI 6-class Automatic */
    UM_AI_AUTO    = 4u,  /* AI mirrors Sony Subject Detection */
    UM_AI_BIRD    = 5u,
    UM_AI_HUMAN   = 6u,
    UM_AI_ANIMAL  = 7u,
    UM_AI_INSECT  = 8u,
    UM_AI_PLANE   = 9u,
    UM_AI_CAR     = 10u,
    UM_AI_TRAIN   = 11u,
    UM_AI_FAST    = 12u, /* Toggle ~12 Hz Fast vs 6.2 Hz HQ (FAST / NORM) */
    UM_AI_RT      = 13u, /* Toggle CP H8/H9 Real-Time Tracking Correction (RTOF / RTON) */
    UM_ITEM_COUNT = 14u,
};

/* Unified HUD modes (compatible with Track A-v9) */
enum {
    UHUD_MODE_HIDDEN     = 0u,
    UHUD_MODE_ARMED      = 1u,
    UHUD_MODE_AF_HEAD    = 2u,
    UHUD_MODE_AF_BODY    = 3u,
    UHUD_MODE_AF_L0_EYE  = 4u,
    UHUD_MODE_EYE_LOCKED = 5u,
    UHUD_MODE_MENU       = 6u,
    UHUD_MODE_TOAST      = 7u,
};

/* ==================== Shared CP DMA / UIPC Bus (unified_bus.c) ==================== */
u64  ubus_clock_ns(i32 clk_id);
void ubus_sleep_us(u32 us);
u64  ubus_fnv1a_64(const u8 *b, u32 n);

int  ubus_dma_setup(void);
void ubus_dma_teardown(void);
int  ubus_dma_is_ready(void);
u32  ubus_dmm_size(void);
int  ubus_uipc_setup(u64 t0);

/* Thread-safe (mutex-protected) CP RAM / PCIe DMA / UIPC operations */
int  ubus_read_cp_ro(u32 cp_va, u8 *dst, u32 count);
int  ubus_read_cp_u32(u32 cp_va, u32 *out);
int  ubus_dma_phys_to_buf(u64 src_phys, u8 *dst, u32 copy_bytes, u32 aligned_len);
int  ubus_dma_phys_to_buf_off(u64 src_phys, u32 lead, u8 *dst, u32 copy_bytes, u32 aligned_len);
int  ubus_dma_l0_crop_rows(u64 dma_base, u32 lead, u32 aligned_len, u32 col_off, u32 row_bytes, u32 crop_row_bytes, u32 crop_h, u8 *out_crop);
int  ubus_uipc_send_v4(u32 dst_va, const u8 *data, u32 size, u32 *out_res);
int  ubus_uipc_send_raw(const u8 *data, u32 size);
int  ubus_uipc_cas_u32(u32 dst_va, u32 old_val, u32 new_val, u32 *out_res);
int  ubus_uipc_write_buf(u32 dst_va, const u8 *src, u32 len);
int  ubus_uipc_zero_range(u32 base_va, u32 total_len, u32 *out_chunks_sent);
int  ubus_count_nonzero_range(u32 base_va, u32 total_len, u32 *out_nz);
int  ubus_verify_cp_identity_and_stage1(u32 *out_l2_ro, u32 *out_s2, u32 *out_s3);

/* ==================== Unified Single-GOT-Hook HUD (unified_bus.c) ==================== */
int  uhud_init_symbols(u64 appfw_base, u64 libobj_base);
int  uhud_install_hook(void);
void uhud_teardown_clean(int test_mode);
int  uhud_is_hooked(void);
int  uhud_is_visible(void);
int  uhud_is_constructed(void);
void uhud_test_draw_tick(void *gfx_engine);
void uhud_test_request_teardown(void);

typedef struct {
    u32 mode;
    u32 l1_w;
    u32 l1_h;
    u32 head_on;
    u16 head_box[4];
    u32 body_on;
    u16 body_box[4];
    u32 eye_on;
    u16 eye_box[4];
    u32 aux_on;
    u16 aux_box[4];
    u32 box_is_primary;
    u32 af_in_focus;
    u32 fast_on;
    u32 rt_recognized;  /* associated with native RT, no focus claim */
    u32 face_prio_warn;
    u32 source_seq;
    u32 cam_rot;       /* 0=0deg, 1=90CW, 2=180deg, 3=270CW (ILCE-1 4.00 0x030D display_orientation_information) */
    u64 wide_until_ns; /* latest confirmed wide ownership expiry */
    u64 rt_observed_ns; /* monotonic time of last validated tracker update */
} UnifiedHudAiOverlay;

u32 uhud_v10_sample(void);
void uhud_wide_focus(u64 observed,u64 until,int test_mode);
void uhud_publish_ai(const UnifiedHudAiOverlay *ov, int test_mode);
void uhud_show_toast4(const char lbl4[4], u32 is_off_style, u64 now_ns, int test_mode);
void uhud_clear_toast(void);
void uhud_refresh_visibility(int live_view, int test_mode);
void uhud_get_stats(u32 *ui_ticks, u32 *draws, u32 *green_draws, u32 *white_draws,
                    u32 *aux_draws, u32 *hides, u32 *rejects, u32 *invalidates, u32 *canvas_wh);

/* ==================== Native Settings and Pre-Capture Shortcut (unified_bus.c) ==================== */
void umenu_reset(void);
void umenu_detach(void);
void uprecap_on_menu_set(u32 win);
int  umenu_is_open(void);
void umenu_force_close(void);
void umenu_poll(int s1, int s2, int c_key, int live_view, int shooting_now,
                u32 cur_subj, u64 now_ns, int test_mode);
u32  umenu_get_opens(void);
u32  umenu_get_presses(void);

/* ==================== Pre-Capture <-> AI Coordination Callbacks ==================== */
/* Provided by unified_precap.c */
u32  uprecap_get_enabled(void);
u32  uprecap_get_win_ms(void);
u32  uprecap_next_win_ms(u32 cur);
void uprecap_on_menu_step_win(u64 now_ns);
void uprecap_on_menu_toggle(u64 now_ns);
int  uprecap_is_busy(void);
int  uprecap_is_card_mode(void);

/* Provided by copyback_ap.c: writes the plugin back after a format while Keep Ext on Format is On */
void a1_copyback_start(void);

/* Provided by unified_ai.c */
int  uai_boot_init(u64 appfw_base, u64 libobj_base, int card_mode, int test_mode);
int  uai_cp_ensure_installed(void);
void uai_cp_uninstall_clean(void);
void uai_pause_for_suspend(int include_status_dump);
void uai_resume_from_suspend(void);
void uai_start_thread(void);
void uai_shutdown_all(u32 exit_reason);
u32  uai_step_once_test(void);

u32  uai_get_enabled(void);
u32  uai_get_menu_mode(void); /* 0=ALL .. 8=TRAIN */
u32  uai_get_avail_mask(void);
int  uai_has_all_model(void);
u32  uai_get_fast_avail_mask(void);
u32  uai_get_fast_mode(void);
void uai_request_profile(u32 value);
void uai_cycle_profile(int forward);
int uai_has_large(void);
u32 uai_get_interp(void);
void uai_toggle_interp(void);
u32  uai_get_ftdmf_enabled(void);
void uai_set_ftdmf_enabled(u32 on);
u32  uai_get_rt_enabled(void);
u32  uai_get_face_prio_warn(void);
int  uai_needs_dma_bus(void);
void uai_probe_card_now(void);
void uai_on_menu_toggle_ai(u64 now_ns);
void uai_on_menu_select_mode(u32 ai_mode_0_to_8, u32 cur_subj, u64 now_ns);
void uai_on_menu_toggle_fast(u64 now_ns);
void uai_on_menu_toggle_rt(u64 now_ns);
void uai_on_sony_subj_conflict_check(u32 cur_subj, u64 now_ns);

#endif /* A1_UNIFIED_SHARED_H */
