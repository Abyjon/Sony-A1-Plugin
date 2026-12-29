#ifndef A1_YOLO_H
#define A1_YOLO_H
typedef unsigned char u8;
typedef signed char i8;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef long long i64;
#define A1Y_ALL 0xfeu
#define A1Y_BIT(id) (1u<<(id))
#include "sizes.h"
typedef struct {
    u8 magic[8];
    u32 version,bytes,layers,arena,macs,width,height,sigmoid,exp,heads[6],score_min[7];
    u8 digest[32],reserved[128];
} A1YoloHeader;
typedef struct {
    u32 class_id,score,x0,y0,x1,y1,head_valid,head_x,head_y;
} A1YoloBox;
typedef struct {
    const u8 *model;
    i8 *arena;
    const u8 *uyvy;
    u32 width,height,stride_px,class_mask;
    u32 done[3];
    u32 valid;
} A1YoloJob;
_Static_assert(sizeof(A1YoloHeader)==256 && sizeof(A1YoloBox)==36 && sizeof(A1YoloJob)==56,"LP64 ABI");
#endif
