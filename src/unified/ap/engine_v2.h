#pragma once
#include "a1_mod2.h"
typedef struct {
    const u8 *model;
    i8 *arena;
    const u8 *yc;
    u32 height,stride,bytes,canvas_w,canvas_h;
    u32 done[3],width,layers;
} A1Job;
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
/* Check once on load. Pass only a checked, aligned, immutable package to prepare.
   Storage for job, weights, YC, arena and results must be disjoint. */
API int a1v2_check(const u8 *model,u32 bytes);
API int a1v2_prepare(A1Job*,const u8*,i8*,u32,const u8*,u32,u32 width,u32 height,u32 stride_pixels);
API void a1v2_serial(A1Job*);
API void a1v2_worker(A1Job*,u32 tid);
API void a1v2_results(const A1Job*,A1Result out[2]);
API void a1v2_features(A1Job*);
