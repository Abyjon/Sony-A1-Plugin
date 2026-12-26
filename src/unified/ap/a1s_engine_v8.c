#include "sticky.h"
/*
 * Track A-v8 A1SPEC6 Cortex-A35 Pure-C 3T Engine (derived read-only from Codex 7.583 engine.c).
 *   - Bit-for-bit identical math & 4x16 NEON vmull_s8/vmlal_s8 micro-kernel (0 sdot/udot, 0 malloc)
 *   - Extended cleanly for future HUMAN_V6 (class_id=2) & ANIMAL_V6 (class_id=3) 2-channel eye peaks
 *     and all 7 classes (1..7) hot-plugging from card A1MODELS/ with ZERO resident recompilation!
 */
#include "specialist.h"
typedef uint8_t  u8;
typedef int8_t   i8;
typedef uint32_t u32;
typedef int64_t  i64;
typedef uint64_t u64;

#define H(j) ((const A1S_Header*)((j)->model))
#define GRAPH(j) ((const u32 (*)[16])((j)->model+256))
#define YN (H(j)->layers)
#define A11_W (H(j)->width)
#define A11_H (H(j)->height)
#define tables ((const u32*)(j->model+H(j)->sigmoid))

static inline int clip(int a,int l,int h){return a<l?l:(a>h?h:a);}
static inline int min2(int a,int b){return a<b?a:b;}
static inline int max2(int a,int b){return a>b?a:b;}
static inline int cls_has_eye(u32 cid){return cid==1u || cid==2u || cid==3u;}

#ifdef __aarch64__
#include <arm_neon.h>
typedef struct {int32x4_t a,b;} Acc;
static inline Acc zero(void){return (Acc){vdupq_n_s32(0),vdupq_n_s32(0)};}
static inline void widen(Acc *a,int16x8_t p){
    a->a=vaddw_s16(a->a,vget_low_s16(p));a->b=vaddw_s16(a->b,vget_high_s16(p));
}
static inline int32x4_t scale4(int32x4_t a,const int *bias,const int *mul){
    a=vaddq_s32(a,vld1q_s32(bias));
    int32x4_t m=vld1q_s32(mul);
    return vcombine_s32(vrshrn_n_s64(vmull_s32(vget_low_s32(a),vget_low_s32(m)),24),
                        vrshrn_n_s64(vmull_high_s32(a,m),24));
}
static inline void finish(Acc a,const int *b,const int *m,i8 *o,int act){
    int8x8_t v=vqmovn_s16(vcombine_s16(vqmovn_s32(scale4(a.a,b,m)),vqmovn_s32(scale4(a.b,b+4,m+4))));
    vst1_s8(o,act?vmax_s8(v,vdup_n_s8(0)):v);
}
static inline void pair(Acc *a,int8x8_t w,int8x8_t v,const i8 *x){
    widen(a,vmlal_s8(vmull_s8(w,vdup_n_s8(x[0])),v,vdup_n_s8(x[1])));
}
#else
typedef i8 V8 __attribute__((vector_size(8),aligned(1)));
typedef int Acc __attribute__((vector_size(32)));
static inline Acc load8(const i8 *p){return __builtin_convertvector(*(const V8*)p,Acc);}
static inline Acc zero(void){return (Acc){0};}
static inline void finish(Acc a,const int *b,const int *m,i8 *o,int act){
    for(int j=0;j<8;j++)o[j]=clip(((i64)(a[j]+b[j])*m[j]+(1<<23))>>24,act?0:-128,127);
}
#endif

static inline void tile(const i8 *x[4],const i8 *wt,int n,int count,i8 *out,int oc,
                        const int *bias,const int *mul,int act){
    if(oc==4||oc==1){
        for(int t=0;t<count;t++)for(int k=0;k<oc;k++){
            int sum=bias[k];
            for(int j=0;j<n;j++)sum+=x[t][j]*wt[oc*j+k];
            out[t*oc+k]=clip(((i64)sum*mul[k]+(1<<23))>>24,-128,127);
        }
        return;
    }
    int k=0;
#if defined(__aarch64__) && !defined(A1Y_BASE_KERNEL)
    if(!(n&1))for(;k+16<=oc;k+=16){
        Acc a[4]={zero(),zero(),zero(),zero()},b[4]={zero(),zero(),zero(),zero()};
        const i8 *w=wt+k*n,*q=w+8*n;
        for(int j=0;j<n;j+=2){
            int8x16_t u=vld1q_s8(w+j*8),v=vld1q_s8(q+j*8);
#pragma clang loop unroll(full)
            for(int t=0;t<4;t++){
                int8x8_t l=vdup_n_s8(x[t][j]),h=vdup_n_s8(x[t][j+1]);
                widen(a+t,vmlal_s8(vmull_s8(vget_low_s8(u),l),vget_high_s8(u),h));
                widen(b+t,vmlal_s8(vmull_s8(vget_low_s8(v),l),vget_high_s8(v),h));
            }
        }
        for(int t=0;t<count;t++){
            finish(a[t],bias+k,mul+k,out+t*oc+k,act);
            finish(b[t],bias+k+8,mul+k+8,out+t*oc+k+8,act);
        }
    }
#endif
    for(;k<oc;k+=8){
        Acc a[4]={zero(),zero(),zero(),zero()};
        const i8 *w=wt+k*n;
#ifdef __aarch64__
        int j=0;
        for(;j+1<n;j+=2){
            int8x8_t u=vld1_s8(w+j*8),v=vld1_s8(w+j*8+8);
            pair(a,u,v,x[0]+j);pair(a+1,u,v,x[1]+j);pair(a+2,u,v,x[2]+j);pair(a+3,u,v,x[3]+j);
        }
        if(j<n)for(int t=0;t<4;t++)widen(a+t,vmull_s8(vld1_s8(w+j*8),vdup_n_s8(x[t][j])));
#else
        for(int j=0;j<n;j++){
            Acc v=load8(w+j*8);
            for(int t=0;t<4;t++)a[t]+=v*(int)x[t][j];
        }
#endif
        for(int t=0;t<count;t++)finish(a[t],bias+k,mul+k,out+t*oc+k,act);
    }
}

static inline void pixels(const A1S_Job*j,i8 *out,int start,int end){
    const int w=j->width,h=j->height;
    for(int p=start;p<end;p++){
        int x=((p%A11_W)*2+1)*w/(2*A11_W),y=((p/A11_W)*2+1)*h/(2*A11_H);
        const u8 *a=j->uyvy+2*(y*j->stride_px+(x&~1));
        int u=a[0]-128,v=a[2]-128,l=a[1+2*(x&1)]-128;
        out[3*p]=(clip(l+((359*v+128)>>8),-128,127)+128)>>1;
        out[3*p+1]=(clip(l-((88*u+183*v+128)>>8),-128,127)+128)>>1;
        out[3*p+2]=(clip(l+((454*u+128)>>8),-128,127)+128)>>1;
    }
}

static inline int rescale(int a,int m){return (int)(((i64)a*m+(1<<19))>>20);}

#include "packed_profile.h"
/* Research format. Offline interleave two 8-OC runs for each IC pair.
   4 spatial lanes, 16 outputs, 16 int32 vector accumulators. */
typedef struct {Acc lo,hi;} Row;
static __attribute__((always_inline)) inline void kernel8(Row*r,const i8**x,const i8*w,int ic){
 u64 off=0;
 __asm__ volatile(
 "1:\n"
 "ldr d6,[%[a0],%18]\n"
 "ldr d7,[%[a1],%18]\n"
 "ldr d8,[%[a2],%18]\n"
 "ldr d9,[%[a3],%18]\n"
 "ldp q0,q1,[%16,#0]\n"
 "dup v2.8b,v6.b[0]\n"
 "dup v3.16b,v6.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[0]\n"
 "dup v3.16b,v7.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[0]\n"
 "dup v3.16b,v8.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[0]\n"
 "dup v3.16b,v9.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#32]\n"
 "dup v2.8b,v6.b[2]\n"
 "dup v3.16b,v6.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[2]\n"
 "dup v3.16b,v7.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[2]\n"
 "dup v3.16b,v8.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[2]\n"
 "dup v3.16b,v9.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#64]\n"
 "dup v2.8b,v6.b[4]\n"
 "dup v3.16b,v6.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[4]\n"
 "dup v3.16b,v7.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[4]\n"
 "dup v3.16b,v8.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[4]\n"
 "dup v3.16b,v9.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#96]\n"
 "dup v2.8b,v6.b[6]\n"
 "dup v3.16b,v6.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[6]\n"
 "dup v3.16b,v7.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[6]\n"
 "dup v3.16b,v8.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[6]\n"
 "dup v3.16b,v9.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "add %18,%18,#8\n"
 "add %16,%16,#128\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].lo.a),"+&w"(r[0].lo.b),"+&w"(r[0].hi.a),"+&w"(r[0].hi.b),"+&w"(r[1].lo.a),"+&w"(r[1].lo.b),"+&w"(r[1].hi.a),"+&w"(r[1].hi.b),"+&w"(r[2].lo.a),"+&w"(r[2].lo.b),"+&w"(r[2].hi.a),"+&w"(r[2].hi.b),"+&w"(r[3].lo.a),"+&w"(r[3].lo.b),"+&w"(r[3].hi.a),"+&w"(r[3].hi.b),"+&r"(w),"+&r"(ic),"+&r"(off)
 :[a0]"r"(x[0]),[a1]"r"(x[1]),[a2]"r"(x[2]),[a3]"r"(x[3])
 :"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7","v8","v9");
}
static __attribute__((always_inline)) inline void kernelRows(Row*r,const i8**x,const i8*w,int ic){
 u64 off=0;
 const i8 *second=w+6*ic*16;
 __asm__ volatile(
 "1:\n"
 "ldr d6,[%[a0],%18]\n"
 "ldr d7,[%[a1],%18]\n"
 "ldr d8,[%[a2],%18]\n"
 "ldr d9,[%[a3],%18]\n"
 "ldr d10,[%[a4],%18]\n"
 "ldr d11,[%[a5],%18]\n"
 "ldp q0,q1,[%16,#0]\n"
 "dup v2.8b,v6.b[0]\n"
 "dup v3.16b,v6.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[0]\n"
 "dup v3.16b,v7.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[0]\n"
 "dup v3.16b,v8.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[0]\n"
 "dup v3.16b,v9.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#32]\n"
 "dup v2.8b,v6.b[2]\n"
 "dup v3.16b,v6.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[2]\n"
 "dup v3.16b,v7.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[2]\n"
 "dup v3.16b,v8.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[2]\n"
 "dup v3.16b,v9.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#64]\n"
 "dup v2.8b,v6.b[4]\n"
 "dup v3.16b,v6.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[4]\n"
 "dup v3.16b,v7.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[4]\n"
 "dup v3.16b,v8.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[4]\n"
 "dup v3.16b,v9.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%16,#96]\n"
 "dup v2.8b,v6.b[6]\n"
 "dup v3.16b,v6.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v7.b[6]\n"
 "dup v3.16b,v7.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v8.b[6]\n"
 "dup v3.16b,v8.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v9.b[6]\n"
 "dup v3.16b,v9.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%19,#0]\n"
 "dup v2.8b,v8.b[0]\n"
 "dup v3.16b,v8.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v9.b[0]\n"
 "dup v3.16b,v9.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v10.b[0]\n"
 "dup v3.16b,v10.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v11.b[0]\n"
 "dup v3.16b,v11.b[1]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%19,#32]\n"
 "dup v2.8b,v8.b[2]\n"
 "dup v3.16b,v8.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v9.b[2]\n"
 "dup v3.16b,v9.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v10.b[2]\n"
 "dup v3.16b,v10.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v11.b[2]\n"
 "dup v3.16b,v11.b[3]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%19,#64]\n"
 "dup v2.8b,v8.b[4]\n"
 "dup v3.16b,v8.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v9.b[4]\n"
 "dup v3.16b,v9.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v10.b[4]\n"
 "dup v3.16b,v10.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v11.b[4]\n"
 "dup v3.16b,v11.b[5]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "ldp q0,q1,[%19,#96]\n"
 "dup v2.8b,v8.b[6]\n"
 "dup v3.16b,v8.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %0.4s,%0.4s,v4.4h\n"
 "saddw2 %1.4s,%1.4s,v4.8h\n"
 "saddw %2.4s,%2.4s,v5.4h\n"
 "saddw2 %3.4s,%3.4s,v5.8h\n"
 "dup v2.8b,v9.b[6]\n"
 "dup v3.16b,v9.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %4.4s,%4.4s,v4.4h\n"
 "saddw2 %5.4s,%5.4s,v4.8h\n"
 "saddw %6.4s,%6.4s,v5.4h\n"
 "saddw2 %7.4s,%7.4s,v5.8h\n"
 "dup v2.8b,v10.b[6]\n"
 "dup v3.16b,v10.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %8.4s,%8.4s,v4.4h\n"
 "saddw2 %9.4s,%9.4s,v4.8h\n"
 "saddw %10.4s,%10.4s,v5.4h\n"
 "saddw2 %11.4s,%11.4s,v5.8h\n"
 "dup v2.8b,v11.b[6]\n"
 "dup v3.16b,v11.b[7]\n"
 "smull v4.8h,v0.8b,v2.8b\n"
 "smull v5.8h,v1.8b,v2.8b\n"
 "smlal2 v4.8h,v0.16b,v3.16b\n"
 "smlal2 v5.8h,v1.16b,v3.16b\n"
 "saddw %12.4s,%12.4s,v4.4h\n"
 "saddw2 %13.4s,%13.4s,v4.8h\n"
 "saddw %14.4s,%14.4s,v5.4h\n"
 "saddw2 %15.4s,%15.4s,v5.8h\n"
 "add %19,%19,#128\n"
 "add %18,%18,#8\n"
 "add %16,%16,#128\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].lo.a),"+&w"(r[0].lo.b),"+&w"(r[0].hi.a),"+&w"(r[0].hi.b),"+&w"(r[1].lo.a),"+&w"(r[1].lo.b),"+&w"(r[1].hi.a),"+&w"(r[1].hi.b),"+&w"(r[2].lo.a),"+&w"(r[2].lo.b),"+&w"(r[2].hi.a),"+&w"(r[2].hi.b),"+&w"(r[3].lo.a),"+&w"(r[3].lo.b),"+&w"(r[3].hi.a),"+&w"(r[3].hi.b),"+&r"(w),"+&r"(ic),"+&r"(off),"+&r"(second)
 :[a0]"r"(x[0]),[a1]"r"(x[1]),[a2]"r"(x[2]),[a3]"r"(x[3]),[a4]"r"(x[4]),[a5]"r"(x[5])
 :"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7","v8","v9","v10","v11");
}
static inline int8x8_t narrow8(Acc a,const int*b,const int*m){
 return vqmovn_s16(vcombine_s16(vqmovn_s32(scale4(a.a,b,m)),vqmovn_s32(scale4(a.b,b+4,m+4))));
}
static inline void emit16(Row a,const int*b,const int*m,i8*o,const i8*lut,int mode){
 int8x16_t v=vcombine_s8(narrow8(a.lo,b,m),narrow8(a.hi,b+8,m+8));
 if(mode==1){
  uint8x16_t idx=veorq_u8(vreinterpretq_u8_s8(v),vdupq_n_u8(128));
  v=vqtbl4q_s8(vld1q_s8_x4(lut),idx);
  for(int i=64;i<256;i+=64){
   idx=vsubq_u8(idx,vdupq_n_u8(64));
   v=vqtbx4q_s8(v,vld1q_s8_x4(lut+i),idx);
  }
 }else if(mode==2)v=vmaxq_s8(v,vdupq_n_s8(0));
 vst1q_s8(o,v);
}
static inline const i8* tap(const i8*a,int y,int x,int ih,int iw,int ic,const i8*z){
 return (unsigned)y<(unsigned)ih&&(unsigned)x<(unsigned)iw?a+(y*iw+x)*ic:z;
}
static inline void direct2(Row*r,const i8*a,int y,int x,int ih,int iw,int ic,const i8*w,const i8*z){
 // Vertical 2x2 stride-2. The middle row supplies both ky=0 and ky=2.
 for(int dx=-1;dx<=1;dx++){
  const i8* p[6];
  for(int t=0;t<6;t++)p[t]=tap(a,y-1+2*(t/2),x+dx+2*(t%2),ih,iw,ic,z);
  const i8*q=w+(dx+1)*ic*16;
  kernelRows(r,p,q,ic);
  for(int t=0;t<4;t++)p[t]=tap(a,y+2*(t/2),x+dx+2*(t%2),ih,iw,ic,z);
  kernel8(r,p,q+3*ic*16,ic);
 }
}
static int fast(const A1S_Job*j,int idx,int tid,int threads){
 const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
 int h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],k=d[14],iw=src[4],ih=src[3];
 if(d[0]!=1||c%16||!ic||ic%8||(k!=1&&ic>256))return 0;
 int groups=c/16,tiles=(h*w+3)/4,n=tiles*groups;
 const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
 const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
 i8 *o=j->arena+d[13];
 static const i8 pad[256]={0};
 for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
  int tile=t/groups,oc=16*(t%groups),p=tile*4,count=min2(4,h*w-p);
  int at[4]={p,p+1,p+2,p+3};
  Row r[4]={0};
  const i8*q=wt+oc*ic*k*k,*x[4];
  if(k==1){
   for(int l=0;l<4;l++)x[l]=a+(l<count?at[l]:p)*src[5];
   kernel8(r,x,q,ic);
  }else if(s==2&&!((h|w)&1)){
   int y=2*(tile/(w/2)),col=2*(tile%(w/2));
   for(int l=0;l<4;l++)at[l]=(y+l/2)*w+col+l%2;
   direct2(r,a,2*y,2*col,ih,iw,ic,q,pad);
  }else{
   for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
    for(int l=0;l<4;l++)x[l]=l<count?tap(a,(at[l]/w)*s+dy,(at[l]%w)*s+dx,ih,iw,ic,pad):pad;
    kernel8(r,x,q,ic);q+=16*ic;
   }
  }

  int8x16_t v[4];
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
  if(d[9]){
   uint8x16_t ix[4];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
   for(int l=0;l<4;l++){
    ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
    v[l]=vqtbl4q_s8(table,ix[l]);
   }
#pragma clang loop unroll(full)
   for(int off=64;off<256;off+=64){
    table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
    for(int l=0;l<4;l++){
     ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));v[l]=vqtbx4q_s8(v[l],table,ix[l]);
    }
   }
  }
#pragma clang loop unroll(full)
  for(int l=0;l<4;l++)if(l<count)vst1q_s8(o+at[l]*c+oc,v[l]);
 }
 return 1;
}


static void layer(const A1S_Job*j,int idx,int tid,int threads){
    const u32 *d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int op=d[0],h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],iw=src[4],ih=src[3],pitch=src[5];
    i8 *o=j->arena+d[13];
    const i8 *a=j->arena+src[13],*b=j->arena+GRAPH(j)[d[2]][13];
    const i8 *wt=(const i8*)j->model+d[10];
    const int *bias=(const int*)(j->model+d[11]),*mult=(const int*)(j->model+d[12]);
    int tiles=(h*w+3)/4;
    int lo=4*(tiles*tid/threads),hi=min2(w*h,4*(tiles*(tid+1)/threads));
    if(!op){pixels(j,o,lo,hi);return;}
    const i8 *lut=(const i8*)j->model+d[15];
    if(j->model==packed && fast(j,idx,tid,threads))return;
    if(op==1){
        for(int p=lo;p<hi;p+=4){
            i8 patch[4][9*256];
            const i8 *x[4];
            int count=min2(4,hi-p);
            for(int t=0;t<count;t++){
                int at=p+t;
                if(d[14]==1)x[t]=a+at*pitch;
                else{
                    int r=(at/w)*s,col=(at%w)*s,k=0;
                    for(int y=r-1;y<=r+1;y++)for(int v=col-1;v<=col+1;v++){
                        if(y>=0&&v>=0&&y<ih&&v<iw){
                            const i8 *srcp=a+(y*iw+v)*ic;
                            int l=0;
#ifdef __aarch64__
                            for(;l+16<=ic;l+=16)vst1q_s8(patch[t]+k+l,vld1q_s8(srcp+l));
#endif
                            for(;l<ic;l++)patch[t][k+l]=srcp[l];
                            k+=ic;
                        }else for(int l=0;l<ic;l++)patch[t][k++]=0;
                    }
                    x[t]=patch[t];
                }
            }
            for(int t=count;t<4;t++)x[t]=x[0];
            tile(x,wt,ic*d[14]*d[14],count,o+p*c,c,bias,mult,0);
            if(d[9])for(int t=p*c;t<(p+count)*c;t++)o[t]=lut[o[t]+128];
        }
        return;
    }
    for(int p=lo;p<hi;p++){
        int r=p/w,col=p%w;
        i8 *dst=o+p*c;
        if(op==2){
            for(int k=0;k<c;k+=8){
                Acc acc=zero();
                for(int y=max2(0,r-1);y<=min2(r+1,ih-1);y++)for(int x=max2(0,col-1);x<=min2(col+1,iw-1);x++){
                    const i8 *v=a+(y*iw+x)*pitch+k;
                    int z=((y-r+1)*3+x-col+1)*c+k;
#ifdef __aarch64__
                    widen(&acc,vmull_s8(vld1_s8(v),vld1_s8(wt+z)));
#else
                    acc+=load8(v)*load8(wt+z);
#endif
                }
                finish(acc,bias+k,mult+k,dst+k,0);
            }
            if(d[9])for(int k=0;k<c;k++)dst[k]=lut[dst[k]+128];
        }else if(op==3){
            for(int k=0;k<c;k++)dst[k]=-128;
            for(int y=max2(0,r-2);y<=min2(r+2,ih-1);y++)for(int x=max2(0,col-2);x<=min2(col+2,iw-1);x++)
                for(int k=0;k<c;k++)dst[k]=max2(dst[k],a[(y*iw+x)*c+k]);
        }else if(op==4){
            for(int k=0;k<pitch;k++)dst[k]=clip(rescale(a[p*pitch+k],mult[0]),-128,127);
            for(int k=0;k<c-pitch;k++)dst[pitch+k]=clip(rescale(b[p*(c-pitch)+k],mult[1]),-128,127);
        }else if(op==5){
            for(int k=0;k<c;k++)dst[k]=clip(rescale(a[p*c+k],mult[0])+rescale(b[p*c+k],mult[1]),-128,127);
        }else if(op==6||op==7){
            int start=op==6?((r/2)*iw+col/2)*c:p*pitch+(int)d[7];
            for(int k=0;k<c;k++)dst[k]=a[start+k];
        }else if(op==8){
            int dim=c/(int)d[7];
            for(int lane=0;lane<c;lane+=dim){
                const i8 *qkv=a+2*lane;
                int scores[40],peak=-2147483647,den=0;
                for(int t=0;t<h*w;t++){
                    int dot=0;
                    for(int k=0;k<dim/2;k++)dot+=qkv[p*pitch+k]*qkv[t*pitch+dim/2+k];
                    scores[t]=rescale(dot,mult[0]);peak=max2(peak,scores[t]);
                }
                for(int t=0;t<h*w;t++){
                    scores[t]=tables[256+min2(255,peak-scores[t])];den+=scores[t];
                }
                for(int k=0;k<dim;k++){
                    int v=0;
                    for(int t=0;t<h*w;t++)v+=scores[t]*qkv[t*pitch+dim+k];
                    dst[lane+k]=v<0?-((-v+den/2)/den):(v+den/2)/den;
                }
            }
        }
    }
}

#define READY 0x31594f4cu

SAPI int a1s_prepare(A1S_Job*j,const u8*m,i8*arena,u32 cap,const u8*y,u32 bytes,u32 w,u32 h,u32 stride,u32 mask){
    if(!j)return -1;
    j->valid=0;
    if(!m||!arena||!y||((u64)m&3))return -2;
    const A1S_Header *v=(const A1S_Header*)m;
    const u32 *u=(const u32*)m;
    if(u[0]!=0x50533141||u[1]!=0x00364345||v->version!=6||!v->layers||v->layers>200||
       v->arena>cap||v->class_id>=8||
       (v->class_id?(!(mask&A1S_BIT(v->class_id))||(mask&~254u)):(!mask||(mask&~126u))))return -3;
    if(v->assignment ? (w!=320||(h!=213&&h!=180)) : (w!=96||h!=96))return -4;
    if(stride<w||stride>4096||(stride&1)||bytes<2*(stride*(h-1)+w))return -5;
    j->model=m;j->arena=arena;j->uyvy=y;j->stride_px=stride;j->width=w;j->height=h;j->class_mask=mask;
    j->done[0]=j->done[1]=j->done[2]=0;j->valid=READY;
    return 0;
}

SAPI void a1s_worker(A1S_Job*j,u32 tid){
    if(!j||tid>=3||j->valid!=READY)return;
    for(u32 i=0;i<YN;i++){
        layer(j,i,tid,3);
        __atomic_store_n(&j->done[tid],i+1,__ATOMIC_RELEASE);
        for(int k=0;k<3;k++)while(__atomic_load_n(&j->done[k],__ATOMIC_ACQUIRE)<i+1){
#ifdef __aarch64__
            __asm__ volatile("yield");
#else
            __asm__ volatile("pause");
#endif
        }
    }
}

SAPI void a1s_serial(A1S_Job*j){
    if(!j||j->valid!=READY)return;
    for(u32 i=0;i<YN;i++)layer(j,(int)i,0,1);
    for(int k=0;k<3;k++)__atomic_store_n(j->done+k,YN,__ATOMIC_RELEASE);
}

static int rnd(int a,int b){return a<0?-((-a+b/2)/b):(a+b/2)/b;}

static int edge(const A1S_Job*j,const i8 *z,int base,int step,int limit,int side){
    int width=limit==320?A11_W:A11_H;
    if(H(j)->reg_max==1){
        int q=base*12+side*(int)z[0]*256;
        return clip(rnd(q*step*limit,12*256*width),0,limit);
    }
    int mx=-128,sum=0,dist=0;
    for(int i=0;i<16;i++)mx=max2(z[i],mx);
    for(int i=0;i<16;i++){
        int p=tables[256+mx-z[i]];
        sum+=p;dist+=i*p;
    }
    return clip(rnd((base+side*rnd(dist*256,sum))*step*limit,256*width),0,limit);
}

static int overlap(const A1S_Result*a,const A1S_Result*b){
    int w=min2(a->x1,b->x1)-max2(a->x0,b->x0);
    int h=min2(a->y1,b->y1)-max2(a->y0,b->y0);
    if(w<=0||h<=0)return 0;
    int sum=(a->x1-a->x0)*(a->y1-a->y0)+(b->x1-b->x0)*(b->y1-b->y0);
    return 100*w*h>45*(sum-w*h);
}

static void points_min(const A1S_Job*j,A1S_Result*b,u32 pm,u32 em){
    const A1S_Header *v=H(j);
    const u32 *d=GRAPH(j)[v->point];
    const i8 *a=j->arena+d[13];
    int step=v->assignment?8:4;
    for(int k=0;k<(cls_has_eye(v->class_id)?2:1);k++){
        int best=-129,ox=0,oy=0;
        for(int t=0;t<(int)(d[3]*d[4]);t++){
            const i8 *z=a+8*t;
            if(z[k]<=best)continue;
            int gx=(t%(int)d[4])*64+32+clip(z[2+k*2],-48,48);
            int gy=(t/(int)d[4])*64+32+clip(z[3+k*2],-48,48);
            int x=rnd(gx*step*(int)j->width,(int)v->width*64);
            int y=rnd(gy*step*(int)j->height,(int)v->height*64);
            if(x<(int)b->x0||x>=(int)b->x1||y<(int)b->y0||y>=(int)b->y1)continue;
            best=z[k];ox=x;oy=y;
        }
        u32 score=best<-128?0:tables[128+best];
        if(!k){
            b->part_score=score;
            if(score>=pm){b->part_valid=1;b->part_x=ox;b->part_y=oy;}
        }else{
            b->eye_score=score;
            if(score>=em){b->eye_valid=1;b->eye_x=ox;b->eye_y=oy;}
        }
    }
}

SAPI u32 a1s_locked(const A1S_Job*j,A1S_Result out[8],uint32_t limit,const Stick*s){
    if(!j||!out||j->valid!=READY||!limit)return 0;
    for(int i=0;i<3;i++)if(__atomic_load_n(j->done+i,__ATOMIC_ACQUIRE)!=YN)return 0;
    if(limit>8)limit=8;
    const A1S_Header *v=H(j);
    if(!v->assignment){
        A1S_Result b={.class_id=v->class_id,.x1=96,.y1=96};
        points_min(j,&b,v->part_min,v->eye_min);
        if(!b.part_valid&&!b.eye_valid)return 0;
        b.score=b.eye_valid?b.eye_score:b.part_score;out[0]=b;return 1;
    }
    typedef struct {u32 score,level,pos,cid;} Peak;
    Peak peaks[96];int n=0;
    for(int l=0;l<3;l++){
        const u32 *d=GRAPH(j)[v->heads[2*l]];
        const i8 *a=j->arena+d[13];
        for(u32 pos=0;pos<d[3]*d[4];pos++)for(u32 k=0;k<(v->class_id?1u:6u);k++){
            u32 cid=v->class_id?v->class_id:k+1u;
            if(!(j->class_mask&A1S_BIT(cid)))continue;
            u32 score=tables[a[pos*d[5]+k]+128];
            if(score<((s && s->radius && (s->mask&(1u<<cid)))?keep_min(v->body_min):v->body_min)||(n==96&&peaks[95].score>=score))continue;
            int i=n<96?n++:95;
            while(i&&peaks[i-1].score<score){peaks[i]=peaks[i-1];i--;}
            peaks[i]=(Peak){score,l,pos,cid};
        }
    }
    u32 count=0;
    for(int i=0;i<n&&count<limit;i++){
        Peak p=peaks[i];int l=p.level,st=8<<l,reg=v->reg_max;
        const u32 *d=GRAPH(j)[v->heads[2*l+1]];
        const i8 *z=j->arena+d[13]+4*reg*p.pos;
        int x=(p.pos%d[4])*256+128,y=(p.pos/d[4])*256+128;
        A1S_Result b={.class_id=p.cid,.score=p.score};
        b.x0=edge(j,z,x,st,j->width,-1);b.x1=edge(j,z+2*reg,x,st,j->width,1);
        b.y0=edge(j,z+reg,y,st,j->height,-1);b.y1=edge(j,z+3*reg,y,st,j->height,1);
        if(b.x1<=b.x0+1||b.y1<=b.y0+1)continue;
        if (!eligible(s,b.class_id,(b.x0+b.x1)/2,(b.y0+b.y1)/2,b.score,v->body_min)) continue;
        int veto=0;
        if(v->assignment==2)for(u32 k=0;k<count;k++)if(overlap(&b,&out[k])){veto=1;break;}
        if(veto)continue;
        points_min(j,&b,v->part_min,v->eye_min);out[count++]=b;
    }
    return count;
}

SAPI int a1s_roi(u32 x,u32 y,u32 h,u32 *left,u32 *top){
    if(!left||!top||left==top||x>=320||y>=h||(h!=213&&h!=180))return -1;
    *left=clip((int)x*2-48,0,544);
    *top=clip((int)y*2+1-48,0,2*(int)h-96);
    return 0;
}

SAPI u32 a1s_results(const A1S_Job*j,A1S_Result out[8],u32 limit){return a1s_locked(j,out,limit,0);}

int v2_yolo_fast(const u8*m,i8*a,int i,int t,int n){
 if(m!=packed)return 0;
 A1S_Job j={.model=m,.arena=a};
 return fast(&j,i,t,n);
}
