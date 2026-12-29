#pragma once
typedef unsigned char u8;
typedef signed char i8;
typedef unsigned u32;
typedef unsigned long long u64;
typedef long long i64;
enum { A1V2_BIRD=1,A1V2_HUMAN,A1V2_ANIMAL,A1V2_INSECT,A1V2_PLANE,A1V2_CAR,A1V2_TRAIN };
enum { A1V2_PRIMARY=1,A1V2_BODY,A1V2_EYE };
enum { A1V2_FULL=1,A1V2_CROP=2,A1V2_ARENA=1027808,A1V2_CROP_ARENA=213024 };
typedef struct {
    u8 magic[8];
    u32 version,header_bytes,bytes,layers,parts,arena,macs,map,head,peak,w,h,input,stage,class_id;
    u32 reserved[7];
    u8 digest[32];
} A1Mod2;
typedef struct { int class_id,part_id,channel,on,cut,width,height,score_scale; } A1Slot;
typedef struct { int class_id,part_id,score,accepted,x,y,bx,by,bw,bh; } A1Result;
_Static_assert(sizeof(A1Mod2)==128 && sizeof(A1Slot)==32 && sizeof(A1Result)==40,"ABI");
