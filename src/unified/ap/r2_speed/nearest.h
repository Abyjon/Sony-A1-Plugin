/* Isolated ILCE-1 RT834 numerical trial. Use only after the existing prepare().
 * src is an immutable UYVY view, stride in pixels, even width >= 16.
 * No packed parameters, thresholds, ABI or resampling phases are changed. */
#ifndef R3_NEAREST_H
#define R3_NEAREST_H
#include <arm_neon.h>
#include <stdint.h>

typedef struct {
    uint8x16_t iy;
    uint16_t base;
} R3Map;

typedef struct {uint8x16_t r,g,b;} R3RGB;
typedef struct {uint8x16_t r,g,b,y;} R3RGBY;

/* Work with unsigned luma Y, and u,v in [-128,127].
 * 359v = 256v + 103v. 88u+183v = 256v + 88u-73v. 454u = 512u-58u.
 * Before rounding all three residuals fit in [-20608,20608].
 * The green residual must be rounded BEFORE subtracting, including half ties. */
static inline R3RGB r3_convert(uint8x16_t y,uint8x16_t u,uint8x16_t v){
    int16x8_t a[2],b[2],l[2];
    a[0]=vreinterpretq_s16_u16(vsubl_u8(vget_low_u8(u),vdup_n_u8(128)));
    a[1]=vreinterpretq_s16_u16(vsubl_u8(vget_high_u8(u),vdup_n_u8(128)));
    b[0]=vreinterpretq_s16_u16(vsubl_u8(vget_low_u8(v),vdup_n_u8(128)));
    b[1]=vreinterpretq_s16_u16(vsubl_u8(vget_high_u8(v),vdup_n_u8(128)));
    l[0]=vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(y)));
    l[1]=vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(y)));
    uint8x8_t red[2],green[2],blue[2];
#pragma clang loop unroll(full)
    for(int i=0;i<2;i++){
        int16x8_t r=vmulq_n_s16(b[i],103);
        int16x8_t g=vmlsq_n_s16(vmulq_n_s16(a[i],88),b[i],73);
        int16x8_t c=vmulq_n_s16(a[i],-58);
        red[i]=vqmovun_s16(vrsraq_n_s16(vaddq_s16(l[i],b[i]),r,8));
        green[i]=vqmovun_s16(vsubq_s16(vsubq_s16(l[i],b[i]),vrshrq_n_s16(g,8)));
        blue[i]=vqmovun_s16(vrsraq_n_s16(vaddq_s16(l[i],vshlq_n_s16(a[i],1)),c,8));
    }
    return (R3RGB){vcombine_u8(red[0],red[1]),vcombine_u8(green[0],green[1]),vcombine_u8(blue[0],blue[1])};
}

/* One exact offset vector per 16 output pixels. The final load is shifted
 * back inside the live row: no assumption about padding on the last row. */
static inline int r3_map(R3Map *map,int sw,int w){
    if(sw<32 || (sw&1) || sw>640 || sw>2*w || w<16 || (w&15) || w>256)return 0;
    for(int i=0;i<w;i+=16){
        int base=(((2*i+1)*sw)/(2*w))&~1;
        if(base>sw-32)base=sw-32;
        uint8_t y[16];
        for(int t=0;t<16;t++){
            int x=((2*(i+t)+1)*sw)/(2*w);
            if((unsigned)(x-base)>=32u)return 0;
            y[t]=(uint8_t)(2*(x-base)+1);
        }
        map[i/16].base=(uint16_t)(2*base);
        map[i/16].iy=vld1q_u8(y);
    }
    return 1;
}
static inline R3RGB r3_gather(const uint8_t*row,const R3Map*map){
    uint8x16x4_t a=vld1q_u8_x4(row+map->base);
    uint8x16_t yy=map->iy,uu=vandq_u8(yy,vdupq_n_u8(0xfc));
    return r3_convert(vqtbl4q_u8(a,yy),vqtbl4q_u8(a,uu),vqtbl4q_u8(a,vaddq_u8(uu,vdupq_n_u8(2))));
}
static inline R3RGBY r3_luma(R3RGB a){
    uint16x8_t lo=vmull_u8(vget_low_u8(a.r),vdup_n_u8(77));
    uint16x8_t hi=vmull_u8(vget_high_u8(a.r),vdup_n_u8(77));
    lo=vmlal_u8(lo,vget_low_u8(a.g),vdup_n_u8(150)); hi=vmlal_u8(hi,vget_high_u8(a.g),vdup_n_u8(150));
    lo=vmlal_u8(lo,vget_low_u8(a.b),vdup_n_u8(29)); hi=vmlal_u8(hi,vget_high_u8(a.b),vdup_n_u8(29));
    uint8x16_t y=vcombine_u8(vrshrn_n_u16(lo,8),vrshrn_n_u16(hi,8)),m=vdupq_n_u8(128);
    return (R3RGBY){veorq_u8(a.r,m),veorq_u8(a.g,m),veorq_u8(a.b,m),veorq_u8(y,m)};
}
static inline uint32x4x2_t r3_pair(uint8x16_t a,uint8x16_t b){
    uint16x8x2_t p=vzipq_u16(vreinterpretq_u16_u8(a),vreinterpretq_u16_u8(b));
    return (uint32x4x2_t){{vreinterpretq_u32_u16(p.val[0]),vreinterpretq_u32_u16(p.val[1])}};
}
/* Caller may pass an arbitrarily short span. The two partial groups at each
 * lane boundary continue to use the exact scalar function of its own engine. */
#define R3_RGB_RUN(JOB) \
static __attribute__((noinline)) void pixels(const JOB*j,i8*out,int start,int end){ \
    int w=A11_W,h=A11_H;R3Map map[16]; \
    if(start>=end)return; \
    if(!r3_map(map,j->width,w)){pixels_ref(j,out,start,end);return;} \
    int p=(start+15)&~15; \
    if(start<p)pixels_ref(j,out,start,p<end?p:end); \
    while(p+16<=end){ \
        int y=((2*(p/w)+1)*j->height)/(2*h),x=p%w; \
        const uint8_t*row=j->uyvy+2*y*j->stride_px; \
        int n=(w-x)<(end-p)?w-x:end-p; \
        for(int a=0;a+16<=n;a+=16){ \
            R3RGB v=r3_gather(row,map+(x+a)/16); \
            uint8x16x3_t q={{vshrq_n_u8(v.r,1),vshrq_n_u8(v.g,1),vshrq_n_u8(v.b,1)}}; \
            vst3q_u8((uint8_t*)out+3*p,q);p+=16; \
        } \
    } \
    if(p<end)pixels_ref(j,out,p,end); \
}
#ifdef R3_FOLD
static __attribute__((noinline)) void pixels(const A1F_Job*j,i8*out,int start,int end){
    int w=A11_W,h=A11_H;R3Map map[6];
    if(start>=end)return;
    if(w!=96 || h!=96 || ((uintptr_t)out&3u) || !r3_map(map,j->width,w)){
        pixels_ref(j,out,start,end);return;
    }
    int p=(start+7)&~7;
    if(start<p)pixels_ref(j,out,start,p<end?p:end);
    while(p+8<=end){
        int k=2*(p/48),x=p%48;
        int y0=((2*k+1)*j->height)/192,y1=((2*k+3)*j->height)/192;
        const uint8_t*row0=j->uyvy+2*y0*j->stride_px,*row1=j->uyvy+2*y1*j->stride_px;
        int n=(48-x)<(end-p)?48-x:end-p;
        for(int a=0;a+8<=n;a+=8){
            R3RGBY t=r3_luma(r3_gather(row0,map+(x+a)/8));
            R3RGBY u=r3_luma(r3_gather(row1,map+(x+a)/8));
            uint32x4x2_t r=r3_pair(t.r,u.r),g=r3_pair(t.g,u.g),b=r3_pair(t.b,u.b),y=r3_pair(t.y,u.y);
#pragma clang loop unroll(full)
            for(int l=0;l<2;l++){
                uint32x4x4_t d={{r.val[l],g.val[l],b.val[l],y.val[l]}};
                vst4q_u32((uint32_t*)(out+16*p+64*l),d);
            }
            p+=8;
        }
    }
    if(p<end)pixels_ref(j,out,p,end);
}
#else
R3_RGB_RUN(R3_JOB)
#endif
#undef R3_RGB_RUN
#endif
