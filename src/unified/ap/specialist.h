#ifndef A1_SPECIALIST_H
#define A1_SPECIALIST_H
/* ILCE-1 4.00. Caller owns model, frame, aligned arena and worker pool.
 * Never change model/ROI while any worker or result reader is active. */
#include <stdint.h>
#if defined(_WIN32) && !defined(__aarch64__)
#define SAPI __declspec(dllexport)
#else
#define SAPI __attribute__((visibility("default")))
#endif
#define A1S_MODEL_CAP 2500000u
#define A1S_ARENA_CAP 256000u
#define A1S_REFINE_CAP 400000u
#define A1S_REFINE_ARENA 128000u
#define A1S_BIT(id) (1u<<(id))
typedef struct {
    uint8_t magic[8];
    uint32_t version,bytes,layers,arena,macs,width,height,sigmoid,exp,heads[6],point;
    uint32_t class_id,reg_max,assignment,body_min,part_min,eye_min;
    uint8_t sha256[32],reserved[128];
} A1S_Header;
typedef struct {
    const uint8_t *model;
    int8_t *arena;
    const uint8_t *uyvy;
    uint32_t width,height,stride_px,class_mask;
    uint32_t done[3];
    uint32_t valid;
} A1S_Job;
typedef struct {
    uint32_t class_id,score,x0,y0,x1,y1;
    uint32_t part_valid,part_x,part_y,part_score;
    uint32_t eye_valid,eye_x,eye_y,eye_score;
} A1S_Result;
_Static_assert(sizeof(A1S_Header)==256 && sizeof(A1S_Job)==56 && sizeof(A1S_Result)==56,"LP64 ABI");
/* 0 on success. Check every candidate before publishing its immutable pointer. */
SAPI int a1s_check(const uint8_t *model,uint32_t bytes);
SAPI int a1s_prepare(A1S_Job *j,const uint8_t *model,int8_t *arena,uint32_t cap,
    const uint8_t *uyvy,uint32_t bytes,uint32_t w,uint32_t h,uint32_t stride_px,uint32_t mask);
SAPI void a1s_worker(A1S_Job *j,uint32_t tid);
SAPI void a1s_serial(A1S_Job *j);
SAPI uint32_t a1s_results(const A1S_Job *j,A1S_Result out[8],uint32_t limit);
/* L0 crop origin for a stage-1 L1 point. Returns -1 on invalid input. */
SAPI int a1s_roi(uint32_t x,uint32_t y,uint32_t l1_height,uint32_t *left,uint32_t *top);
/* Pure result fusion in native L0 coordinates. policy bits select refinement.
 * Never infer model IDs from menu enum values. A lens state change or a mode
 * switch requires a new epoch. The caller defines nonzero per-capture tokens. */
#define A1S_PART 1u
#define A1S_EYE  2u
typedef struct {
    A1S_Result l0;
    uint32_t frame_id, epoch, height, left, top, requested, refined, count;
} A1S_Focus;
_Static_assert(sizeof(A1S_Focus)==88,"focus ABI");
SAPI uint32_t a1s_track_class(uint32_t specialist_id);
SAPI uint32_t a1s_track_mask(uint32_t track_mask);
/* 0 success, negative error. zoom 1 for full L1, 2 for a 1:1 L0 crop.
 * Read requested before reuse of the Stage-1 arena. A failed refinement
 * retains the originating result but cannot be reused for a new frame. */
SAPI int a1s_focus(const A1S_Job *j,uint32_t index,uint32_t frame_id,uint32_t epoch,
                   uint32_t zoom,uint32_t ox,uint32_t oy,uint32_t policy,A1S_Focus *out);
/* Returns refined bits on success or a negative error. One submission per crop. */
SAPI int a1s_merge(A1S_Focus *result,const A1S_Job *local,uint32_t frame_id,
                   uint32_t epoch,uint32_t left,uint32_t top);
#endif
