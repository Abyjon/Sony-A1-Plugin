#ifndef ENGINE_YOLO_H
#define ENGINE_YOLO_H
#include "a1_yolo.h"
#if defined(_WIN32) && !defined(__aarch64__)
#define YAPI __declspec(dllexport)
#else
#define YAPI __attribute__((visibility("default")))
#endif
/* Check each immutable, aligned package once before preparing frames. */
YAPI int a1y_check(const u8 *model,u32 bytes);
YAPI int a1y_prepare(A1YoloJob *job,const u8 *model,i8 *arena,u32 cap,
    const u8 *uyvy,u32 bytes,u32 width,u32 height,u32 stride_px,u32 class_mask);
YAPI void a1y_worker(A1YoloJob *job,u32 tid);
YAPI void a1y_serial(A1YoloJob *job);
/* Pixel boxes are half-open. Run only after completion of all three workers. */
YAPI u32 a1y_results(const A1YoloJob *job,A1YoloBox out[8],u32 max_out);
#endif
