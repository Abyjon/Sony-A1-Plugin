/*
 * Decoupled Detector Adapter for ILCE-1 4.00 Track A-v8 Final Edition:
 *   - Track B-v6 A1SPEC6 Single-Class Specialists (PLANE / BIRD / CAR / INSECT + future HUMAN/ANIMAL/TRAIN)
 *       + Paired Stage-2 L0 96x96 local eye/part refiners (45.7 KB, 12.46M MACs, ~10.5 ms)
 *   - Track B-v4 Official Full-Width YOLO11n 192x128 INT8 (A1YOLO2) resident ALL 6-class automatic fallback
 *   - Track B A1MOD2 fallback preserved
 *
 * ZERO dynamic allocation; ZERO libc/math dependencies; single shared aligned arena.
 */

#include <stdint.h>
#include "detector_adapter.h"
#include "engine_yolo.h"
#include "engine_v2.h"
#include "specialist.h"

enum {
    JOB_KIND_NONE       = 0u,
    JOB_KIND_A1MOD2_S1  = 2u,
    JOB_KIND_A1MOD2_S2  = 3u,
    JOB_KIND_A1YOLO2    = 4u,
    JOB_KIND_A1SPEC6_S1 = 5u,
    JOB_KIND_A1SPEC6_S2 = 6u,
};

static uint32_t g_det_fmt          = P1_DET_FMT_NONE;
static uint32_t g_det_stage1_cls   = P1S3_CLS_NONE;
static uint32_t g_det_stage1_fast  = 0u;
static uint32_t g_det_has_refiner  = 0u;
static uint32_t g_det_stage2_cls   = P1S3_CLS_NONE;
static uint32_t g_det_stage2_fmt   = P1_DET_FMT_NONE;
static const uint8_t *g_refiner_ptr = 0;
static uint32_t g_active_job_kind  = JOB_KIND_NONE;

static A1YoloJob g_a1y_job;
static A1Job     g_a1v2_s1_job;
static A1Job     g_a1v2_s2_job;
static A1S_Job   g_a1s_s1_job;
static A1S_Job   g_a1s_s2_job;

/* Shared aligned arena reused serially by A1SPEC6 (215 KB / 73.7 KB), A1YOLO2_192 (233 KB), and A1MOD2 (1.03 MB) */
__attribute__((aligned(64))) static i8 g_det_arena[A1V2_ARENA + 4096u];

typedef char chk_arena_yolo[sizeof(g_det_arena) >= A1Y_ARENA ? 1 : -1];
typedef char chk_arena_spec[sizeof(g_det_arena) >= A1S_ARENA_CAP ? 1 : -1];

static void zero_mem(void *p, uint32_t n) {
    uint8_t *b = (uint8_t *)p;
    for (uint32_t i = 0; i < n; ++i) b[i] = 0u;
}

static uint16_t clamp_u16(int32_t v, int32_t lo, int32_t hi) {
    if (v < lo) return (uint16_t)lo;
    if (v > hi) return (uint16_t)hi;
    return (uint16_t)v;
}

static int32_t iabs32(int32_t v) { return (v < 0) ? -v : v; }

static void make_box_u16(uint16_t cx, uint16_t cy, uint16_t half_w, uint16_t half_h,
                         uint32_t max_w, uint32_t max_h, uint16_t out[4]) {
    int32_t x0 = (int32_t)cx - (int32_t)half_w;
    int32_t y0 = (int32_t)cy - (int32_t)half_h;
    int32_t x1 = (int32_t)cx + (int32_t)half_w;
    int32_t y1 = (int32_t)cy + (int32_t)half_h;
    if (x0 < 0) { x1 -= x0; x0 = 0; }
    if (y0 < 0) { y1 -= y0; y0 = 0; }
    if (x1 > (int32_t)max_w) { x0 -= (x1 - (int32_t)max_w); x1 = (int32_t)max_w; }
    if (y1 > (int32_t)max_h) { y0 -= (y1 - (int32_t)max_h); y1 = (int32_t)max_h; }
    out[0] = clamp_u16(x0, 0, (int32_t)max_w - 2);
    out[1] = clamp_u16(y0, 0, (int32_t)max_h - 2);
    out[2] = clamp_u16(x1, (int32_t)out[0] + 2, (int32_t)max_w);
    out[3] = clamp_u16(y1, (int32_t)out[1] + 2, (int32_t)max_h);
}

static void enforce_min_box_l0(uint16_t cx, uint16_t cy,
                               uint16_t *x0, uint16_t *y0, uint16_t *x1, uint16_t *y1,
                               uint32_t min_w, uint32_t min_h,
                               uint32_t max_w, uint32_t max_h) {
    int32_t lx0 = (int32_t)(*x0), ly0 = (int32_t)(*y0);
    int32_t lx1 = (int32_t)(*x1), ly1 = (int32_t)(*y1);
    if (lx1 - lx0 < (int32_t)min_w) {
        int32_t half = (int32_t)(min_w / 2u);
        lx0 = (int32_t)cx - half;
        lx1 = lx0 + (int32_t)min_w;
    }
    if (ly1 - ly0 < (int32_t)min_h) {
        int32_t half = (int32_t)(min_h / 2u);
        ly0 = (int32_t)cy - half;
        ly1 = ly0 + (int32_t)min_h;
    }
    if (lx0 < 0) { lx1 -= lx0; lx0 = 0; }
    if (ly0 < 0) { ly1 -= ly0; ly0 = 0; }
    if (lx1 > (int32_t)max_w) { lx0 -= (lx1 - (int32_t)max_w); lx1 = (int32_t)max_w; }
    if (ly1 > (int32_t)max_h) { ly0 -= (ly1 - (int32_t)max_h); ly1 = (int32_t)max_h; }
    *x0 = clamp_u16(lx0, 0, (int32_t)max_w - 4);
    *y0 = clamp_u16(ly0, 0, (int32_t)max_h - 4);
    *x1 = clamp_u16(lx1, (int32_t)(*x0) + 4, (int32_t)max_w);
    *y1 = clamp_u16(ly1, (int32_t)(*y0) + 4, (int32_t)max_h);
}

/* Map Codex Track B class IDs (1=BIRD,2=HUMAN,3=ANIMAL,4=INSECT,5=PLANE,6=CAR,7=TRAIN)
 * <-> Track A P1S3_CLS_* ABI IDs (1=BIRD,2=ANIMAL,3=INSECT,4=PLANE,5=CAR,6=TRAIN,7=HUMAN). */
static uint32_t map_codex_class_to_p1s3(uint32_t c_cls) {
    switch (c_cls) {
    case 1u: return P1S3_CLS_BIRD;
    case 2u: return P1S3_CLS_HUMAN;
    case 3u: return P1S3_CLS_ANIMAL;
    case 4u: return P1S3_CLS_INSECT;
    case 5u: return P1S3_CLS_PLANE;
    case 6u: return P1S3_CLS_CAR;
    case 7u: return P1S3_CLS_TRAIN;
    default: return P1S3_CLS_NONE;
    }
}

static uint32_t map_p1s3_mask_to_codex(uint32_t p1_mask) {
    uint32_t ym = 0u;
    if (p1_mask & (1u << P1S3_CLS_BIRD))   ym |= (1u << 1u);
    if (p1_mask & (1u << P1S3_CLS_HUMAN))  ym |= (1u << 2u);
    if (p1_mask & (1u << P1S3_CLS_ANIMAL)) ym |= (1u << 3u);
    if (p1_mask & (1u << P1S3_CLS_INSECT)) ym |= (1u << 4u);
    if (p1_mask & (1u << P1S3_CLS_PLANE))  ym |= (1u << 5u);
    if (p1_mask & (1u << P1S3_CLS_CAR))    ym |= (1u << 6u);
    if (p1_mask & (1u << P1S3_CLS_TRAIN))  ym |= (1u << 7u);
    return ym;
}

uint32_t p1_det_get_fmt(void) {
    return g_det_fmt;
}

uint32_t p1_det_is_fast(void) {
    return g_det_stage1_fast;
}

int p1_det_probe_a1spec_all(const uint8_t *model_buf, uint32_t model_len) {
    if (!model_buf || model_len < 256u) return -1;
    int rc = a1s_check(model_buf, model_len);
    if (rc != 0) return rc;
    const A1S_Header *hdr = (const A1S_Header *)model_buf;
    if (hdr->class_id != 0u || hdr->assignment == 0u) return -34;
    return 0;
}

int p1_det_class_has_eye(uint32_t p1_cls) {
    return (p1_cls == P1S3_CLS_BIRD || p1_cls == P1S3_CLS_HUMAN || p1_cls == P1S3_CLS_ANIMAL) ? 1 : 0;
}

int p1_det_init_stage1(const uint8_t *model_buf, uint32_t model_len,
                       uint32_t *out_fmt, uint32_t *out_class_id) {
    g_det_fmt = P1_DET_FMT_NONE;
    g_det_stage1_cls = P1S3_CLS_NONE;
    g_det_stage1_fast = 0u;
    g_active_job_kind = JOB_KIND_NONE;
    if (out_fmt) *out_fmt = P1_DET_FMT_NONE;
    if (out_class_id) *out_class_id = P1S3_CLS_NONE;
    if (!model_buf || model_len < 256u) return -1;

    /* Track B-v6/v7 A1SPEC6 Specialist or 6-Class Fast ALL_160 ("A1SPEC6\0") */
    if (model_buf[0] == 'A' && model_buf[1] == '1' && model_buf[2] == 'S' &&
        model_buf[3] == 'P' && model_buf[4] == 'E' && model_buf[5] == 'C' &&
        model_buf[6] == '6' && model_buf[7] == '\0') {
        int rc = a1s_check(model_buf, model_len);
        if (rc != 0) return rc;
        const A1S_Header *hdr = (const A1S_Header *)model_buf;
        if (hdr->assignment == 0u) return -30; /* local 96x96 refiner is Stage-2, not Stage-1! */
        g_det_stage1_fast = (hdr->macs <= 130000000u) ? 1u : 0u;
        if (hdr->class_id == 0u) {
            g_det_fmt = P1_DET_FMT_A1SPEC6_ALL;
            g_det_stage1_cls = P1S3_CLS_NONE;
            if (out_fmt) *out_fmt = P1_DET_FMT_A1SPEC6_ALL;
            if (out_class_id) *out_class_id = P1S3_CLS_NONE;
            return 0;
        }
        uint32_t p1_cls = map_codex_class_to_p1s3(hdr->class_id);
        if (p1_cls == P1S3_CLS_NONE) return -31;
        g_det_fmt = P1_DET_FMT_A1SPEC6;
        g_det_stage1_cls = p1_cls;
        if (out_fmt) *out_fmt = P1_DET_FMT_A1SPEC6;
        if (out_class_id) *out_class_id = p1_cls;
        return 0;
    }

    /* Track B-v4 Official Full-Width YOLO11n 192x128 ("A1YOLO2\0") unified 6-class COCO package */
    if (model_buf[0] == 'A' && model_buf[1] == '1' && model_buf[2] == 'Y' &&
        model_buf[3] == 'O' && model_buf[4] == 'L' && model_buf[5] == 'O' &&
        model_buf[6] == '2' && model_buf[7] == '\0') {
        int rc = a1y_check(model_buf, model_len);
        if (rc != 0) return rc;
        g_det_fmt = P1_DET_FMT_A1YOLO2_192;
        g_det_stage1_cls = P1S3_CLS_BIRD;
        if (out_fmt) *out_fmt = P1_DET_FMT_A1YOLO2_192;
        if (out_class_id) *out_class_id = P1S3_CLS_BIRD;
        return 0;
    }

    if (model_len < 384u) return -1;

    /* Fallback: Codex Track B A1MOD2 ("A1MOD2\0\0") Stage-1 */
    if (model_buf[0] == 'A' && model_buf[1] == '1' && model_buf[2] == 'M' &&
        model_buf[3] == 'O' && model_buf[4] == 'D' && model_buf[5] == '2') {
        int rc = a1v2_check(model_buf, model_len);
        if (rc != 0) return rc;
        const A1Mod2 *hdr = (const A1Mod2 *)model_buf;
        if (hdr->stage != A1V2_FULL) return -20;
        uint32_t p1_cls = map_codex_class_to_p1s3(hdr->class_id);
        if (p1_cls == P1S3_CLS_NONE) return -21;
        g_det_fmt = P1_DET_FMT_A1MOD2;
        g_det_stage1_cls = p1_cls;
        if (out_fmt) *out_fmt = P1_DET_FMT_A1MOD2;
        if (out_class_id) *out_class_id = p1_cls;
        return 0;
    }

    return -2;
}

void p1_det_clear_stage2(void) {
    g_det_has_refiner = 0u;
    g_det_stage2_cls  = P1S3_CLS_NONE;
    g_det_stage2_fmt  = P1_DET_FMT_NONE;
    g_refiner_ptr     = 0;
}

int p1_det_init_stage2(const uint8_t *refiner_buf, uint32_t refiner_len) {
    p1_det_clear_stage2();
    if (!refiner_buf || refiner_len < 256u) return -1;

    /* Track B-v6 A1SPEC6 Stage-2 L0 96x96 local refiner ("A1SPEC6\0", assignment==0) */
    if (refiner_buf[0] == 'A' && refiner_buf[1] == '1' && refiner_buf[2] == 'S' &&
        refiner_buf[3] == 'P' && refiner_buf[4] == 'E' && refiner_buf[5] == 'C' &&
        refiner_buf[6] == '6' && refiner_buf[7] == '\0') {
        int rc = a1s_check(refiner_buf, refiner_len);
        if (rc != 0) return rc;
        const A1S_Header *hdr = (const A1S_Header *)refiner_buf;
        if (hdr->assignment != 0u || hdr->width != 96u || hdr->height != 96u) return -32;
        uint32_t p1_cls = map_codex_class_to_p1s3(hdr->class_id);
        if (p1_cls == P1S3_CLS_NONE) return -33;
        g_det_has_refiner = 1u;
        g_det_stage2_cls  = p1_cls;
        g_det_stage2_fmt  = P1_DET_FMT_A1SPEC6;
        g_refiner_ptr     = refiner_buf;
        return 0;
    }

    if (refiner_len < 384u) return -1;
    if (refiner_buf[0] != 'A' || refiner_buf[1] != '1' || refiner_buf[2] != 'M' ||
        refiner_buf[3] != 'O' || refiner_buf[4] != 'D' || refiner_buf[5] != '2') {
        return -2;
    }
    int rc = a1v2_check(refiner_buf, refiner_len);
    if (rc != 0) return rc;
    const A1Mod2 *hdr = (const A1Mod2 *)refiner_buf;
    if (hdr->stage != A1V2_CROP) return -22;
    uint32_t p1_cls = map_codex_class_to_p1s3(hdr->class_id);
    if (p1_cls == P1S3_CLS_NONE) return -23;
    g_det_has_refiner = 1u;
    g_det_stage2_cls  = p1_cls;
    g_det_stage2_fmt  = P1_DET_FMT_A1MOD2;
    g_refiner_ptr     = refiner_buf;
    return 0;
}

int p1_det_has_stage2(void) {
    return (int)g_det_has_refiner;
}

uint32_t p1_det_stage2_class(void) {
    return g_det_stage2_cls;
}

uint32_t p1_det_stage2_fmt(void) {
    return g_det_stage2_fmt;
}

int p1_det_prepare_l1_ex(const uint8_t *model_buf, const uint8_t *l1_uyvy, uint32_t l1_bytes,
                         uint32_t l1_w, uint32_t l1_h, uint32_t l1_stride,
                         uint32_t p1_class_mask) {
    if (g_det_fmt == P1_DET_FMT_A1SPEC6 || g_det_fmt == P1_DET_FMT_A1SPEC6_ALL) {
        uint32_t masked = (g_det_fmt == P1_DET_FMT_A1SPEC6_ALL) ? (p1_class_mask & P1_ALL160_AVAIL_MASK) : p1_class_mask;
        uint32_t cmask = map_p1s3_mask_to_codex(masked);
        if (cmask == 0u) return -5;
        extern const uint8_t *next_layout(const uint8_t*,uint32_t);
        extern uint32_t next_job_large;
        int rc = a1s_prepare(&g_a1s_s1_job, next_layout(model_buf,next_job_large), g_det_arena, (uint32_t)sizeof g_det_arena,
                             l1_uyvy, l1_bytes, l1_w, l1_h, l1_stride, cmask);
        if (rc == 0) g_active_job_kind = JOB_KIND_A1SPEC6_S1;
        return rc;
    }
    if (g_det_fmt == P1_DET_FMT_A1YOLO2_192) {
        uint32_t ymask = map_p1s3_mask_to_codex(p1_class_mask & P1_YOLO2_AVAIL_MASK);
        if (ymask == 0u) return -5;
        extern const uint8_t *next_layout(const uint8_t*,uint32_t);
        int rc = a1y_prepare(&g_a1y_job, next_layout(model_buf,0), g_det_arena, A1Y_ARENA,
                             l1_uyvy, l1_bytes, l1_w, l1_h, l1_stride, ymask);
        if (rc == 0) g_active_job_kind = JOB_KIND_A1YOLO2;
        return rc;
    }
    if (g_det_fmt == P1_DET_FMT_A1MOD2) {
        int rc = a1v2_prepare(&g_a1v2_s1_job, model_buf, g_det_arena, A1V2_ARENA,
                              l1_uyvy, l1_bytes, l1_w, l1_h, l1_stride);
        if (rc == 0) g_active_job_kind = JOB_KIND_A1MOD2_S1;
        return rc;
    }
    return -1;
}

int p1_det_prepare_l1(const uint8_t *model_buf, const uint8_t *l1_uyvy, uint32_t l1_bytes,
                      uint32_t l1_w, uint32_t l1_h, uint32_t l1_stride) {
    return p1_det_prepare_l1_ex(model_buf, l1_uyvy, l1_bytes, l1_w, l1_h, l1_stride, P1_YOLO2_AVAIL_MASK);
}

typedef struct {
    uint16_t halo[640], peaks[640];
    uint32_t active, total[3][2], enabled, relaxed;
} R2Plan;
typedef struct { R2Plan plan; uint8_t spare[28]; } R2Lane;
_Static_assert(sizeof(R2Plan) == 2596, "R2Plan ABI");
_Static_assert(sizeof(R2Lane) == 2624, "R2Lane ABI");
static R2Lane g_r2_plans[3] __attribute__((aligned(64)));
extern int r2s_worker(A1S_Job *, R2Plan *, uint32_t, uint32_t);
extern int r2s_serial(A1S_Job *, R2Plan *, uint32_t);
extern int r2y_worker(A1YoloJob *, R2Plan *, uint32_t, uint32_t);
extern int r2y_serial(A1YoloJob *, R2Plan *, uint32_t);
extern const uint8_t *r2_bind_local(const uint8_t *);
void p1_det_worker(uint32_t tid) {
    if (g_active_job_kind == JOB_KIND_A1SPEC6_S1) {
        if (tid < 3u) (void)r2s_worker(&g_a1s_s1_job, &g_r2_plans[tid].plan, tid, 1u);
    } else if (g_active_job_kind == JOB_KIND_A1SPEC6_S2) {
        a1s_worker(&g_a1s_s2_job, tid);
    } else if (g_active_job_kind == JOB_KIND_A1YOLO2) {
        if (tid < 3u) (void)r2y_worker(&g_a1y_job, &g_r2_plans[tid].plan, tid, 1u);
    } else if (g_active_job_kind == JOB_KIND_A1MOD2_S1) {
        a1v2_worker(&g_a1v2_s1_job, tid);
    } else if (g_active_job_kind == JOB_KIND_A1MOD2_S2) {
        a1v2_worker(&g_a1v2_s2_job, tid);
    }
}

void p1_det_serial(void) {
    if (g_active_job_kind == JOB_KIND_A1SPEC6_S1) {
        (void)r2s_serial(&g_a1s_s1_job, &g_r2_plans[0].plan, 1u);
    } else if (g_active_job_kind == JOB_KIND_A1SPEC6_S2) {
        a1s_serial(&g_a1s_s2_job);
    } else if (g_active_job_kind == JOB_KIND_A1YOLO2) {
        (void)r2y_serial(&g_a1y_job, &g_r2_plans[0].plan, 1u);
    } else if (g_active_job_kind == JOB_KIND_A1MOD2_S1) {
        a1v2_serial(&g_a1v2_s1_job);
    } else if (g_active_job_kind == JOB_KIND_A1MOD2_S2) {
        a1v2_serial(&g_a1v2_s2_job);
    }
}

#include "sticky.h"
uint32_t a1s_locked(const A1S_Job*j,A1S_Result out[8],uint32_t limit,const Stick*s);
uint32_t a1y_locked(const A1YoloJob*j,A1YoloBox out[8],uint32_t limit,const Stick*s);

static int      g_area_roi_on = 0;
static uint16_t g_area_roi_x0 = 0u, g_area_roi_y0 = 0u, g_area_roi_x1 = 0u, g_area_roi_y1 = 0u;
static uint16_t g_area_roi_cx = 0u, g_area_roi_cy = 0u;
void p1_det_set_area_roi(int active, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,
                         uint16_t cx, uint16_t cy) {
    g_area_roi_on = (active && x1 > x0 && y1 > y0) ? 1 : 0;
    g_area_roi_x0 = x0; g_area_roi_y0 = y0;
    g_area_roi_x1 = x1; g_area_roi_y1 = y1;
    g_area_roi_cx = cx; g_area_roi_cy = cy;
}
__attribute__((used,noinline)) static int sticky_rank(const Stick*s,unsigned cls,unsigned x,unsigned y,unsigned score,unsigned min) {
    if (!eligible(s,cls,x,y,score,min)) return -1000000;
    return (int)score+(near_lock(s,cls,x,y)?420:0);
}
void p1_det_collect_l1_ex(uint32_t class_id, uint32_t l1_w, uint32_t l1_h,
                          int has_prev_track, uint32_t prev_cls, uint16_t prev_cx, uint16_t prev_cy,
                          P1DetResult *out) {
    zero_mem(out, sizeof(*out));
    out->class_id = class_id;
    const Stick lock={prev_cls<=7?map_p1s3_mask_to_codex(1u<<prev_cls):0,
                      prev_cx,prev_cy,has_prev_track>1?(uint32_t)has_prev_track:0};
    if (g_det_fmt == P1_DET_FMT_A1SPEC6 || g_det_fmt == P1_DET_FMT_A1SPEC6_ALL) {
        A1S_Result boxes[8];
        zero_mem(boxes, sizeof(boxes));
        uint32_t n = a1s_locked(&g_a1s_s1_job, boxes, 8u, &lock);
        out->candidate_count = (uint16_t)n;
        if (n == 0u) return;

        uint32_t best_idx = 0u;
        int found = 0;
        int32_t best_rank = -1000000;
        int32_t img_cx = g_area_roi_on ? (int32_t)g_area_roi_cx : (int32_t)(l1_w / 2u);
        int32_t img_cy = g_area_roi_on ? (int32_t)g_area_roi_cy : (int32_t)(l1_h / 2u);

        for (uint32_t i = 0; i < n; ++i) {
            const A1S_Result *b = &boxes[i];
            if (b->x1 <= b->x0 || b->y1 <= b->y0 || b->x1 > l1_w || b->y1 > l1_h) continue;
            if (g_area_roi_on &&
                (b->x1 <= g_area_roi_x0 || b->x0 >= g_area_roi_x1 ||
                 b->y1 <= g_area_roi_y0 || b->y0 >= g_area_roi_y1)) continue;
            uint32_t b_p1_cls = map_codex_class_to_p1s3(b->class_id);
            int32_t cx = (int32_t)((b->x0 + b->x1) / 2u);
            int32_t cy = (int32_t)((b->y0 + b->y1) / 2u);
            int32_t rank = sticky_rank(&lock,b->class_id,cx,cy,b->score,0);
            if (has_prev_track) {
                int32_t dist = iabs32(cx - (int32_t)prev_cx) + iabs32(cy - (int32_t)prev_cy);
                if (dist < 56) rank += (260 - dist * 4);
                else if (dist < 104) rank += (48 - (dist - 56));
                if (prev_cls != P1S3_CLS_NONE && b_p1_cls == prev_cls) rank += 70;
            } else {
                int32_t cdist = iabs32(cx - img_cx) + iabs32(cy - img_cy);
                rank -= (cdist / 6);
            }
            if (rank > best_rank) {
                best_rank = rank;
                best_idx = i;
                found = 1;
            }
        }
        if (!found) return;

        const A1S_Result *p = &boxes[best_idx];
        uint32_t p1_cls = map_codex_class_to_p1s3(p->class_id);
        if (p1_cls == P1S3_CLS_NONE) p1_cls = class_id;
        out->class_id = p1_cls;
        out->pad_det = 0;
        for (uint32_t j=0;j<n;++j)
            out->pad_det += boxes[j].class_id == p->class_id;

        uint16_t bx0 = clamp_u16((int32_t)p->x0, 0, (int32_t)l1_w - 2);
        uint16_t by0 = clamp_u16((int32_t)p->y0, 0, (int32_t)l1_h - 2);
        uint16_t bx1 = clamp_u16((int32_t)p->x1, (int32_t)bx0 + 2, (int32_t)l1_w);
        uint16_t by1 = clamp_u16((int32_t)p->y1, (int32_t)by0 + 2, (int32_t)l1_h);
        uint16_t bcx = (uint16_t)((bx0 + bx1) / 2u);
        uint16_t bcy = (uint16_t)((by0 + by1) / 2u);

        out->body_valid = 1u;
        out->body_score = (int32_t)p->score;
        out->body_x = bcx;
        out->body_y = bcy;
        out->body_box_l1[0] = bx0;
        out->body_box_l1[1] = by0;
        out->body_box_l1[2] = bx1;
        out->body_box_l1[3] = by1;

        /* Stage-1 auxiliary part point (cockpit / car-front / bird-head / insect-head):
         *   - Shown as a compact golden-amber auxiliary reticle on HUD for visual inspection!
         *   - Also seeds Stage-2 L0 96x96 eye refinement & CP H2 eye guidance on BIRD/HUMAN/ANIMAL.
         *   - Leaves head_valid=0 so Active AF stays anchored on the rock-solid specialist body box
         *     unless Stage-2 L0 96x96 refines a confirmed eye (per Codex 7.583 TRACK_A_V8_HANDOFF.md)! */
        if (p->part_valid && p->part_x >= bx0 && p->part_x < bx1 &&
            p->part_y >= by0 && p->part_y < by1) {
            out->part_aux_valid = 1u;
            out->part_aux_score = (int32_t)p->part_score;
            out->part_aux_l1_x  = (uint16_t)p->part_x;
            out->part_aux_l1_y  = (uint16_t)p->part_y;
            make_box_u16(out->part_aux_l1_x, out->part_aux_l1_y, 7u, 7u, l1_w, l1_h, out->part_aux_box_l1);
        }

        if (p1_cls == P1S3_CLS_BIRD || p1_cls == P1S3_CLS_ANIMAL || p1_cls == P1S3_CLS_HUMAN) {
            out->guide_hint_valid = 1u;
            if (out->part_aux_valid) {
                out->guide_hint_l1_x = out->part_aux_l1_x;
                out->guide_hint_l1_y = out->part_aux_l1_y;
            } else if (p->eye_valid && p->eye_x >= bx0 && p->eye_x < bx1 &&
                       p->eye_y >= by0 && p->eye_y < by1) {
                out->guide_hint_l1_x = (uint16_t)p->eye_x;
                out->guide_hint_l1_y = (uint16_t)p->eye_y;
            } else {
                out->guide_hint_l1_x = bcx;
                out->guide_hint_l1_y = (uint16_t)(by0 + ((by1 - by0) / 3u));
            }
        }

        /* Diagnostic raw_pts[16]: slot 1 = BODY, slot 0 = PART (cockpit/front/head) */
        out->raw_pts[8]  = (int32_t)p1_cls;
        out->raw_pts[9]  = 2;
        out->raw_pts[10] = (int32_t)p->score;
        out->raw_pts[11] = 1;
        out->raw_pts[12] = (int32_t)bcx;
        out->raw_pts[13] = (int32_t)bcy;
        out->raw_pts[14] = (int32_t)(bx1 - bx0);
        out->raw_pts[15] = (int32_t)(by1 - by0);

        out->head_score = (int32_t)p->score;
        out->raw_pts[0] = (int32_t)p1_cls;
        out->raw_pts[1] = 1;
        out->raw_pts[2] = (int32_t)(out->part_aux_valid ? out->part_aux_score : (int32_t)p->part_score);
        out->raw_pts[3] = (int32_t)out->part_aux_valid;
        out->raw_pts[4] = (int32_t)(out->part_aux_valid ? out->part_aux_l1_x : bcx);
        out->raw_pts[5] = (int32_t)(out->part_aux_valid ? out->part_aux_l1_y : bcy);
        out->raw_pts[6] = 14;
        out->raw_pts[7] = 14;
        return;
    }

    if (g_det_fmt == P1_DET_FMT_A1YOLO2_192) {
        A1YoloBox boxes[8];
        zero_mem(boxes, sizeof(boxes));
        uint32_t n = a1y_locked(&g_a1y_job, boxes, 8u, &lock);
        out->candidate_count = (uint16_t)n;
        if (n == 0u) return;

        uint32_t best_idx = 0u;
        int found = 0;
        int32_t best_rank = -1000000;
        int32_t img_cx = g_area_roi_on ? (int32_t)g_area_roi_cx : (int32_t)(l1_w / 2u);
        int32_t img_cy = g_area_roi_on ? (int32_t)g_area_roi_cy : (int32_t)(l1_h / 2u);

        for (uint32_t i = 0; i < n; ++i) {
            const A1YoloBox *b = &boxes[i];
            if (b->x1 <= b->x0 || b->y1 <= b->y0 || b->x1 > l1_w || b->y1 > l1_h) continue;
            if (g_area_roi_on &&
                (b->x1 <= g_area_roi_x0 || b->x0 >= g_area_roi_x1 ||
                 b->y1 <= g_area_roi_y0 || b->y0 >= g_area_roi_y1)) continue;
            uint32_t b_p1_cls = map_codex_class_to_p1s3(b->class_id);
            int32_t cx = (int32_t)((b->x0 + b->x1) / 2u);
            int32_t cy = (int32_t)((b->y0 + b->y1) / 2u);
            int32_t rank = sticky_rank(&lock,b->class_id,cx,cy,b->score,0);
            if (has_prev_track) {
                int32_t dist = iabs32(cx - (int32_t)prev_cx) + iabs32(cy - (int32_t)prev_cy);
                if (dist < 56) rank += (260 - dist * 4);
                else if (dist < 104) rank += (48 - (dist - 56));
                if (prev_cls != P1S3_CLS_NONE && b_p1_cls == prev_cls) rank += 70;
            } else {
                int32_t cdist = iabs32(cx - img_cx) + iabs32(cy - img_cy);
                rank -= (cdist / 6);
            }
            if (rank > best_rank) {
                best_rank = rank;
                best_idx = i;
                found = 1;
            }
        }
        if (!found) return;

        const A1YoloBox *p = &boxes[best_idx];
        uint32_t p1_cls = map_codex_class_to_p1s3(p->class_id);
        if (p1_cls == P1S3_CLS_NONE) p1_cls = class_id;
        out->class_id = p1_cls;
        out->pad_det = 0;
        for (uint32_t j=0;j<n;++j)
            out->pad_det += boxes[j].class_id == p->class_id;

        uint16_t bx0 = clamp_u16((int32_t)p->x0, 0, (int32_t)l1_w - 2);
        uint16_t by0 = clamp_u16((int32_t)p->y0, 0, (int32_t)l1_h - 2);
        uint16_t bx1 = clamp_u16((int32_t)p->x1, (int32_t)bx0 + 2, (int32_t)l1_w);
        uint16_t by1 = clamp_u16((int32_t)p->y1, (int32_t)by0 + 2, (int32_t)l1_h);
        uint16_t bcx = (uint16_t)((bx0 + bx1) / 2u);
        uint16_t bcy = (uint16_t)((by0 + by1) / 2u);

        out->body_valid = 1u;
        out->body_score = (int32_t)p->score;
        out->body_x = bcx;
        out->body_y = bcy;
        out->body_box_l1[0] = bx0;
        out->body_box_l1[1] = by0;
        out->body_box_l1[2] = bx1;
        out->body_box_l1[3] = by1;

        if (p1_cls == P1S3_CLS_BIRD || p1_cls == P1S3_CLS_ANIMAL) {
            out->guide_hint_valid = 1u;
            if (p->head_valid && p->head_x >= bx0 && p->head_x < bx1 &&
                p->head_y >= by0 && p->head_y < by1) {
                out->guide_hint_l1_x = (uint16_t)p->head_x;
                out->guide_hint_l1_y = (uint16_t)p->head_y;
            } else {
                out->guide_hint_l1_x = bcx;
                out->guide_hint_l1_y = (uint16_t)(by0 + ((by1 - by0) / 3u));
            }
        }

        out->raw_pts[8]  = (int32_t)p1_cls;
        out->raw_pts[9]  = 2;
        out->raw_pts[10] = (int32_t)p->score;
        out->raw_pts[11] = 1;
        out->raw_pts[12] = (int32_t)bcx;
        out->raw_pts[13] = (int32_t)bcy;
        out->raw_pts[14] = (int32_t)(bx1 - bx0);
        out->raw_pts[15] = (int32_t)(by1 - by0);

        out->head_score = (int32_t)p->score;
        out->raw_pts[0] = (int32_t)p1_cls;
        out->raw_pts[1] = 1;
        out->raw_pts[2] = (int32_t)p->score;
        out->raw_pts[3] = 0;
        out->raw_pts[4] = (int32_t)(p->head_valid ? p->head_x : bcx);
        out->raw_pts[5] = (int32_t)(p->head_valid ? p->head_y : bcy);
        out->raw_pts[6] = (int32_t)(bx1 - bx0);
        out->raw_pts[7] = (int32_t)(by1 - by0);
        return;
    }

    if (g_det_fmt == P1_DET_FMT_A1MOD2) {
        A1Result res[2];
        zero_mem(res, sizeof(res));
        a1v2_results(&g_a1v2_s1_job, res);

        for (uint32_t p = 0; p < 2u; ++p) {
            out->raw_pts[p * 8u + 0u] = (int32_t)map_codex_class_to_p1s3((uint32_t)res[p].class_id);
            out->raw_pts[p * 8u + 1u] = (int32_t)res[p].part_id;
            out->raw_pts[p * 8u + 2u] = (int32_t)res[p].score;
            out->raw_pts[p * 8u + 3u] = (int32_t)res[p].accepted;
            out->raw_pts[p * 8u + 4u] = (int32_t)res[p].x;
            out->raw_pts[p * 8u + 5u] = (int32_t)res[p].y;
            out->raw_pts[p * 8u + 6u] = (int32_t)res[p].bw;
            out->raw_pts[p * 8u + 7u] = (int32_t)res[p].bh;
        }

        out->head_score = res[0].score;
        out->body_score = res[1].score;
        if (res[0].accepted && res[0].x >= 0 && (uint32_t)res[0].x < l1_w &&
            res[0].y >= 0 && (uint32_t)res[0].y < l1_h) {
            out->head_valid = 1u;
            out->head_x = (uint16_t)res[0].x;
            out->head_y = (uint16_t)res[0].y;
            int32_t x0 = res[0].bx, y0 = res[0].by;
            int32_t x1 = res[0].bx + res[0].bw, y1 = res[0].by + res[0].bh;
            out->head_box_l1[0] = clamp_u16(x0, 0, (int32_t)l1_w - 2);
            out->head_box_l1[1] = clamp_u16(y0, 0, (int32_t)l1_h - 2);
            out->head_box_l1[2] = clamp_u16(x1, (int32_t)out->head_box_l1[0] + 2, (int32_t)l1_w);
            out->head_box_l1[3] = clamp_u16(y1, (int32_t)out->head_box_l1[1] + 2, (int32_t)l1_h);
        }
        if (res[1].accepted && res[1].x >= 0 && (uint32_t)res[1].x < l1_w &&
            res[1].y >= 0 && (uint32_t)res[1].y < l1_h) {
            out->body_valid = 1u;
            out->body_x = (uint16_t)res[1].x;
            out->body_y = (uint16_t)res[1].y;
            int32_t x0 = res[1].bx, y0 = res[1].by;
            int32_t x1 = res[1].bx + res[1].bw, y1 = res[1].by + res[1].bh;
            out->body_box_l1[0] = clamp_u16(x0, 0, (int32_t)l1_w - 2);
            out->body_box_l1[1] = clamp_u16(y0, 0, (int32_t)l1_h - 2);
            out->body_box_l1[2] = clamp_u16(x1, (int32_t)out->body_box_l1[0] + 2, (int32_t)l1_w);
            out->body_box_l1[3] = clamp_u16(y1, (int32_t)out->body_box_l1[1] + 2, (int32_t)l1_h);
        }
        return;
    }
}

void p1_det_collect_l1(uint32_t class_id, uint32_t l1_w, uint32_t l1_h, P1DetResult *out) {
    p1_det_collect_l1_ex(class_id, l1_w, l1_h, 0, P1S3_CLS_NONE, 0u, 0u, out);
}

void p1_det_remap_l0_crop_to_l1(P1DetResult *det,
                                uint32_t ox, uint32_t oy,
                                uint32_t l0_w, uint32_t l0_h,
                                uint32_t l1_w, uint32_t l1_h) {
    if (!det || l0_w == 0u || l0_h == 0u || l1_w == 0u || l1_h == 0u) return;
    if (det->body_valid) {
        int32_t lx0 = (int32_t)(((ox + (uint32_t)det->body_box_l1[0]) * l1_w) / l0_w);
        int32_t ly0 = (int32_t)(((oy + (uint32_t)det->body_box_l1[1]) * l1_h) / l0_h);
        int32_t lx1 = (int32_t)(((ox + (uint32_t)det->body_box_l1[2]) * l1_w + l0_w - 1u) / l0_w);
        int32_t ly1 = (int32_t)(((oy + (uint32_t)det->body_box_l1[3]) * l1_h + l0_h - 1u) / l0_h);
        uint16_t bx0 = clamp_u16(lx0, 0, (int32_t)l1_w - 4);
        uint16_t by0 = clamp_u16(ly0, 0, (int32_t)l1_h - 4);
        uint16_t bx1 = clamp_u16(lx1, (int32_t)bx0 + 4, (int32_t)l1_w);
        uint16_t by1 = clamp_u16(ly1, (int32_t)by0 + 4, (int32_t)l1_h);
        uint16_t bcx = (uint16_t)((bx0 + bx1) / 2u);
        uint16_t bcy = (uint16_t)((by0 + by1) / 2u);
        det->body_box_l1[0] = bx0;
        det->body_box_l1[1] = by0;
        det->body_box_l1[2] = bx1;
        det->body_box_l1[3] = by1;
        det->body_x = bcx;
        det->body_y = bcy;
        det->raw_pts[12] = (int32_t)bcx;
        det->raw_pts[13] = (int32_t)bcy;
        det->raw_pts[14] = (int32_t)(bx1 - bx0);
        det->raw_pts[15] = (int32_t)(by1 - by0);
        if (!det->part_aux_valid) {
            det->raw_pts[4] = (int32_t)bcx;
            det->raw_pts[5] = (int32_t)bcy;
            det->raw_pts[6] = (int32_t)(bx1 - bx0);
            det->raw_pts[7] = (int32_t)(by1 - by0);
        }
    }
    if (det->part_aux_valid) {
        det->part_aux_l1_x = clamp_u16((int32_t)(((ox + (uint32_t)det->part_aux_l1_x) * l1_w) / l0_w), 0, (int32_t)l1_w - 1);
        det->part_aux_l1_y = clamp_u16((int32_t)(((oy + (uint32_t)det->part_aux_l1_y) * l1_h) / l0_h), 0, (int32_t)l1_h - 1);
        make_box_u16(det->part_aux_l1_x, det->part_aux_l1_y, 7u, 7u, l1_w, l1_h, det->part_aux_box_l1);
        det->raw_pts[4] = (int32_t)det->part_aux_l1_x;
        det->raw_pts[5] = (int32_t)det->part_aux_l1_y;
    }
    if (det->guide_hint_valid) {
        det->guide_hint_l1_x = clamp_u16((int32_t)(((ox + (uint32_t)det->guide_hint_l1_x) * l1_w) / l0_w), 0, (int32_t)l1_w - 1);
        det->guide_hint_l1_y = clamp_u16((int32_t)(((oy + (uint32_t)det->guide_hint_l1_y) * l1_h) / l0_h), 0, (int32_t)l1_h - 1);
    }
}

int p1_det_prepare_l0_crop(const uint8_t *crop_uyvy, uint32_t crop_w, uint32_t crop_h) {
    if (!g_det_has_refiner || !g_refiner_ptr || !crop_uyvy) return -1;
    uint32_t bytes = crop_w * crop_h * 2u;
    if (g_det_stage2_fmt == P1_DET_FMT_A1SPEC6) {
        uint32_t cmask = map_p1s3_mask_to_codex(1u << g_det_stage2_cls);
        if (cmask == 0u) return -2;
        int rc = a1s_prepare(&g_a1s_s2_job, r2_bind_local(g_refiner_ptr), g_det_arena, A1S_REFINE_ARENA,
                             crop_uyvy, bytes, crop_w, crop_h, crop_w, cmask);
        if (rc == 0) g_active_job_kind = JOB_KIND_A1SPEC6_S2;
        return rc;
    }
    int rc = a1v2_prepare(&g_a1v2_s2_job, g_refiner_ptr, g_det_arena, A1V2_CROP_ARENA,
                          crop_uyvy, bytes, crop_w, crop_h, crop_w);
    if (rc == 0) g_active_job_kind = JOB_KIND_A1MOD2_S2;
    return rc;
}

int p1_det_collect_l0_crop(uint32_t crop_origin_x, uint32_t crop_origin_y,
                           uint32_t l0_w, uint32_t l0_h,
                           P1DetResult *inout_det) {
    if (!g_det_has_refiner || !inout_det) return 0;

    if (g_active_job_kind == JOB_KIND_A1SPEC6_S2) {
        A1S_Result loc[8];
        zero_mem(loc, sizeof(loc));
        if (a1s_results(&g_a1s_s2_job, loc, 1u) == 0u) return 0;

        /* Enforce containment inside current L0 body box (if body_valid) per Codex 7.583 a1s_merge rule */
        int32_t bx0 = 0, by0 = 0, bx1 = (int32_t)l0_w, by1 = (int32_t)l0_h;
        if (inout_det->body_valid && l0_w >= 320u && l0_h >= 240u) {
            bx0 = (int32_t)inout_det->body_box_l1[0] * 2;
            by0 = (int32_t)inout_det->body_box_l1[1] * 2;
            bx1 = (int32_t)inout_det->body_box_l1[2] * 2;
            by1 = (int32_t)inout_det->body_box_l1[3] * 2;
        }

        int refined_bits = 0;
        if (loc[0].part_valid) {
            int32_t px = (int32_t)crop_origin_x + (int32_t)loc[0].part_x;
            int32_t py = (int32_t)crop_origin_y + (int32_t)loc[0].part_y;
            if (px >= bx0 && px < bx1 && py >= by0 && py < by1 &&
                px >= 0 && px < (int32_t)l0_w && py >= 0 && py < (int32_t)l0_h) {
                uint32_t l1_w = l0_w / 2u, l1_h = l0_h / 2u;
                inout_det->part_aux_valid = 1u;
                inout_det->part_aux_score = (int32_t)loc[0].part_score;
                inout_det->part_aux_l1_x  = clamp_u16(px / 2, 0, (int32_t)l1_w - 1);
                inout_det->part_aux_l1_y  = clamp_u16(py / 2, 0, (int32_t)l1_h - 1);
                make_box_u16(inout_det->part_aux_l1_x, inout_det->part_aux_l1_y, 7u, 7u,
                             l1_w, l1_h, inout_det->part_aux_box_l1);
                if (p1_det_class_has_eye(inout_det->class_id)) {
                    inout_det->guide_hint_valid = 1u;
                    inout_det->guide_hint_l1_x  = inout_det->part_aux_l1_x;
                    inout_det->guide_hint_l1_y  = inout_det->part_aux_l1_y;
                }
                refined_bits |= 2;
            }
        }

        if (p1_det_class_has_eye(inout_det->class_id) && loc[0].eye_valid) {
            int32_t ex = (int32_t)crop_origin_x + (int32_t)loc[0].eye_x;
            int32_t ey = (int32_t)crop_origin_y + (int32_t)loc[0].eye_y;
            if (ex >= bx0 && ex < bx1 && ey >= by0 && ey < by1 &&
                ex >= 0 && ex < (int32_t)l0_w && ey >= 0 && ey < (int32_t)l0_h) {
                inout_det->eye_valid = 1u;
                inout_det->eye_score = (int32_t)loc[0].eye_score;
                inout_det->eye_l0_x  = (uint16_t)ex;
                inout_det->eye_l0_y  = (uint16_t)ey;
                make_box_u16((uint16_t)ex, (uint16_t)ey, 12u, 12u, l0_w, l0_h, inout_det->eye_box_l0);
                refined_bits |= 1;
            }
        }
        return refined_bits;
    }

    if (g_active_job_kind != JOB_KIND_A1MOD2_S2) return 0;
    A1Result res[2];
    zero_mem(res, sizeof(res));
    a1v2_results(&g_a1v2_s2_job, res);

    inout_det->eye_score = res[0].score;
    if (res[0].accepted && res[0].part_id == A1V2_EYE) {
        int32_t ex = (int32_t)crop_origin_x + res[0].x;
        int32_t ey = (int32_t)crop_origin_y + res[0].y;
        if (ex >= 0 && ex < (int32_t)l0_w && ey >= 0 && ey < (int32_t)l0_h) {
            inout_det->eye_valid = 1u;
            inout_det->eye_l0_x  = (uint16_t)ex;
            inout_det->eye_l0_y  = (uint16_t)ey;
            int32_t bx0 = (int32_t)crop_origin_x + res[0].bx;
            int32_t by0 = (int32_t)crop_origin_y + res[0].by;
            int32_t bx1 = bx0 + ((res[0].bw >= 12) ? res[0].bw : 24);
            int32_t by1 = by0 + ((res[0].bh >= 12) ? res[0].bh : 24);
            inout_det->eye_box_l0[0] = clamp_u16(bx0, 0, (int32_t)l0_w - 8);
            inout_det->eye_box_l0[1] = clamp_u16(by0, 0, (int32_t)l0_h - 8);
            inout_det->eye_box_l0[2] = clamp_u16(bx1, (int32_t)inout_det->eye_box_l0[0] + 8, (int32_t)l0_w);
            inout_det->eye_box_l0[3] = clamp_u16(by1, (int32_t)inout_det->eye_box_l0[1] + 8, (int32_t)l0_h);
            return 1;
        }
    }
    return 0;
}

static uint16_t norm_score_u16(int32_t raw_score) {
    int32_t s;
    if (g_det_fmt == P1_DET_FMT_A1SPEC6 || g_det_fmt == P1_DET_FMT_A1SPEC6_ALL ||
        g_det_fmt == P1_DET_FMT_A1YOLO2_192 || g_det_fmt == P1_DET_FMT_A1YOLO1) {
        s = raw_score;
    } else if (g_det_fmt == P1_DET_FMT_A1MOD2) {
        s = 120 + raw_score * 7;
    } else {
        s = 50 + (raw_score / 64);
    }
    if (s < 50) s = 50;
    if (s > 999) s = 999;
    return (uint16_t)s;
}

void p1_det_select_af_target(const P1DetResult *det,
                             uint32_t l1_w, uint32_t l1_h,
                             uint32_t l0_w, uint32_t l0_h,
                             P1AfSelection *out) {
    zero_mem(out, sizeof(*out));
    if (!det || l1_w == 0u || l1_h == 0u || l0_w == 0u || l0_h == 0u) return;

    /* H2 (0x0074AAC4) eye search guidance: Stage-2 eye > Stage-1 head > auxiliary part/upper-subject hint */
    if (det->eye_valid) {
        out->guide_valid = 1u;
        out->guide_l1_x = clamp_u16((int32_t)((det->eye_l0_x * l1_w) / l0_w), 0, (int32_t)l1_w - 1);
        out->guide_l1_y = clamp_u16((int32_t)((det->eye_l0_y * l1_h) / l0_h), 0, (int32_t)l1_h - 1);
    } else if (det->head_valid) {
        out->guide_valid = 1u;
        out->guide_l1_x = det->head_x;
        out->guide_l1_y = det->head_y;
    } else if (det->guide_hint_valid) {
        out->guide_valid = 1u;
        out->guide_l1_x = clamp_u16((int32_t)det->guide_hint_l1_x, 0, (int32_t)l1_w - 1);
        out->guide_l1_y = clamp_u16((int32_t)det->guide_hint_l1_y, 0, (int32_t)l1_h - 1);
    }

    /*
     * Priority ladder for Active AF (H3-H6 Virtual Ring2 / HumanRing):
     *   Priority 1: Stage-2 L0 local high-res refined eye (enforced >= 24x24 L0)
     *   Priority 2: Stage-1 Head (A1MOD2 only; enforced >= 48x48 L0)
     *   Priority 3: Stage-1 Full Subject Box (A1SPEC6 & A1YOLO2 primary! enforced >= 48x48 L0)
     */
    if (det->eye_valid && det->eye_l0_x < l0_w && det->eye_l0_y < l0_h) {
        out->af_kind  = P1S3_TGT_L0_EYE;
        out->af_score = norm_score_u16(det->eye_score);
        out->af_cx    = det->eye_l0_x;
        out->af_cy    = det->eye_l0_y;
        uint16_t x0 = det->eye_box_l0[0], y0 = det->eye_box_l0[1];
        uint16_t x1 = det->eye_box_l0[2], y1 = det->eye_box_l0[3];
        if (x1 <= x0 + 6u || y1 <= y0 + 6u) {
            uint16_t box[4];
            make_box_u16(out->af_cx, out->af_cy, 16u, 16u, l0_w, l0_h, box);
            x0 = box[0]; y0 = box[1]; x1 = box[2]; y1 = box[3];
        }
        enforce_min_box_l0(out->af_cx, out->af_cy, &x0, &y0, &x1, &y1, 24u, 24u, l0_w, l0_h);
        out->af_x0 = x0; out->af_y0 = y0; out->af_x1 = x1; out->af_y1 = y1;
        return;
    }

    if (det->head_valid) {
        out->af_kind  = P1S3_TGT_HEAD;
        out->af_score = norm_score_u16(det->head_score);
        out->af_cx    = clamp_u16((int32_t)((det->head_x * l0_w) / l1_w), 2, (int32_t)l0_w - 3);
        out->af_cy    = clamp_u16((int32_t)((det->head_y * l0_h) / l1_h), 2, (int32_t)l0_h - 3);
        uint16_t x0 = clamp_u16((int32_t)((det->head_box_l1[0] * l0_w) / l1_w), 0, (int32_t)l0_w - 8);
        uint16_t y0 = clamp_u16((int32_t)((det->head_box_l1[1] * l0_h) / l1_h), 0, (int32_t)l0_h - 8);
        uint16_t x1 = clamp_u16((int32_t)((det->head_box_l1[2] * l0_w) / l1_w), (int32_t)x0 + 8, (int32_t)l0_w);
        uint16_t y1 = clamp_u16((int32_t)((det->head_box_l1[3] * l0_h) / l1_h), (int32_t)y0 + 8, (int32_t)l0_h);
        enforce_min_box_l0(out->af_cx, out->af_cy, &x0, &y0, &x1, &y1,
                           P1_AF_MIN_BOX_W_L0, P1_AF_MIN_BOX_H_L0, l0_w, l0_h);
        out->af_x0 = x0; out->af_y0 = y0; out->af_x1 = x1; out->af_y1 = y1;
        return;
    }

    if (det->body_valid) {
        out->af_kind  = P1S3_TGT_BODY;
        out->af_score = norm_score_u16(det->body_score);
        out->af_cx    = clamp_u16((int32_t)((det->body_x * l0_w) / l1_w), 2, (int32_t)l0_w - 3);
        out->af_cy    = clamp_u16((int32_t)((det->body_y * l0_h) / l1_h), 2, (int32_t)l0_h - 3);
        uint16_t x0 = clamp_u16((int32_t)((det->body_box_l1[0] * l0_w) / l1_w), 0, (int32_t)l0_w - 16);
        uint16_t y0 = clamp_u16((int32_t)((det->body_box_l1[1] * l0_h) / l1_h), 0, (int32_t)l0_h - 16);
        uint16_t x1 = clamp_u16((int32_t)((det->body_box_l1[2] * l0_w) / l1_w), (int32_t)x0 + 16, (int32_t)l0_w);
        uint16_t y1 = clamp_u16((int32_t)((det->body_box_l1[3] * l0_h) / l1_h), (int32_t)y0 + 16, (int32_t)l0_h);
        enforce_min_box_l0(out->af_cx, out->af_cy, &x0, &y0, &x1, &y1,
                           P1_AF_MIN_BOX_W_L0, P1_AF_MIN_BOX_H_L0, l0_w, l0_h);
        out->af_x0 = x0; out->af_y0 = y0; out->af_x1 = x1; out->af_y1 = y1;
        return;
    }
}
