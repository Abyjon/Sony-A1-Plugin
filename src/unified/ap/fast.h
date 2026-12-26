#ifndef A1_FAST7_H
#define A1_FAST7_H
/* ILCE-1 4.00. Caller owns model, frame, aligned arena and worker pool.
 * Never change model/ROI while any worker or result reader is active. */
#include <stdint.h>
#if defined(_WIN32) && !defined(__aarch64__)
#define FAPI __declspec(dllexport)
#else
#define FAPI __attribute__((visibility("hidden")))
#endif
#define A1F_MODEL_CAP 2500000u
#define A1F_ARENA_CAP 256000u
#define A1F_REFINE_CAP 2500000u
#define A1F_REFINE_ARENA 256000u
#define A1F_BIT(id) (1u<<(id))
typedef struct {
    uint8_t magic[8];
    uint32_t version,bytes,layers,arena,macs,width,height,sigmoid,exp2,cut[6],point;
    uint32_t class_id,arch,stage,body_min,part_min,eye_min;
    uint8_t sha256[32],reserved[128];
} A1F_Header;
typedef struct {
    const uint8_t *model;
    int8_t *arena;
    const uint8_t *uyvy;
    uint32_t width,height,stride_px,class_mask;
    uint32_t done[3];
    uint32_t valid;
} A1F_Job;
typedef struct {
    uint32_t class_id,score,x0,y0,x1,y1;
    uint32_t part_valid,part_x,part_y,part_score;
    uint32_t eye_valid,eye_x,eye_y,eye_score;
} A1F_Result;
_Static_assert(sizeof(A1F_Header)==256 && sizeof(A1F_Job)==56 && sizeof(A1F_Result)==56,"LP64 ABI");
/* 0 on success. Check every candidate before publishing its immutable pointer. */
FAPI int a1f_check(const uint8_t *model,uint32_t bytes);
FAPI int a1f_prepare(A1F_Job *j,const uint8_t *model,int8_t *arena,uint32_t cap,
    const uint8_t *uyvy,uint32_t bytes,uint32_t w,uint32_t h,uint32_t stride_px,uint32_t mask);
FAPI void a1f_worker(A1F_Job *j,uint32_t tid);
FAPI void a1f_serial(A1F_Job *j);
FAPI uint32_t a1f_results(const A1F_Job *j,A1F_Result out[8],uint32_t limit);
#endif
