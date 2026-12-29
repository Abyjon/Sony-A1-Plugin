#include "sticky.h"
/*
 * ILCE-1 (gen-1) Official 4.00 — Track A-v7 Accelerated YOLO11n 192x128 INT8 Engine.
 *
 * Based strictly on Codex 7.543 yolo11/original/engine_yolo.c (A1YOLO2, 156 nodes, 194.51M MACs),
 * kept inside a1-p1-live-step3-af/ so Codex's exclusive directories remain 100% untouched:
 *   1. Integrates Codex 7.573 Cortex-A35 4x16 dual-panel NEON micro-kernel (no sdot/udot;
 *      reuses broadcast input pairs across 2 adjacent OC panels, cutting 128-MAC loop
 *      instructions 74 -> 53 and halving ld1r loads with bit-exact 0-diff INT32 results).
 *   2. Relaxes a1y_prepare() tail byte check to 2 * (stride * (h - 1) + w) to support
 *      zero-copy L0 640x426 2x Virtual Teleconverter ROI crops at any even X in [0..320].
 */
#include "engine_yolo.h"
#include "schema.h"
_Static_assert(YA==A1Y_ARENA && YB==A1Y_BYTES,"schema mismatch");
static inline int clip(int a,int l,int h){return a<l?l:(a>h?h:a);}
static inline int min2(int a,int b){return a<b?a:b;}
static inline int max2(int a,int b){return a>b?a:b;}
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
    /* Two signed products fit i16 because exported weights exclude -128. */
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
    int k=0;
#if defined(__aarch64__) && !defined(A1Y_BASE_KERNEL)
    /* Two adjacent OC panels reuse the same four pairs of broadcast input bytes.
       Even K is guaranteed for all layers except the 3-channel RGB stem. */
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
static inline void pixels_ref(const A1YoloJob*j,i8 *out,int start,int end){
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
#ifdef __aarch64__
#define R3_JOB A1YoloJob
#include "nearest.h"
#undef R3_JOB
#else
#define pixels pixels_ref
#endif
static inline int rescale(int a,int m){return (int)(((i64)a*m+(1<<19))>>20);}
/* Hook point for offline verification before the next layer reuses storage. */
__attribute__((noinline,used)) void a1y_observe(u32 idx,u32 lane,u32 threads){
    __asm__ volatile(""::"r"(idx),"r"(lane),"r"(threads):"memory");
}
static void layer(const A1YoloJob*j,int idx,int tid,int threads){
    const u32 *d=graph[idx],*src=graph[d[1]];
    int op=d[0],h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],iw=src[4],ih=src[3],pitch=src[5];
    i8 *o=j->arena+d[13];
    const i8 *a=j->arena+src[13],*b=j->arena+graph[d[2]][13];
    const i8 *wt=(const i8*)j->model+d[10];
    const int *bias=(const int*)(j->model+d[11]),*mult=(const int*)(j->model+d[12]);
    int tiles=(h*w+3)/4;
    int lo=4*(tiles*tid/threads),hi=min2(w*h,4*(tiles*(tid+1)/threads));
    if(!op){pixels(j,o,lo,hi);return;}
    const i8 *lut=(const i8*)j->model+d[15];
    extern int v2_yolo_fast(const u8*,i8*,int,int,int);
    if(v2_yolo_fast(j->model,j->arena,idx,tid,threads))return;
    if(op==1){
        /* Compact fallback. A 1x1 bypasses patch storage entirely.
           For 3x3 choose 4, 2 or 1 positions so 9*IC*step <= 2304.
           Each lane keeps the original [lo,hi) interval. */
        int step=d[14]==1||ic<=64?4:ic<=128?2:1;
        for(int p=lo;p<hi;p+=step){
            i8 patch[9*256];
            const i8 *x[4];
            int count=min2(step,hi-p);
            for(int t=0;t<count;t++){
                int at=p+t;
                if(d[14]==1)x[t]=a+at*pitch;
                else{
                    int r=(at/w)*s,col=(at%w)*s,k=0;
                    i8 *window=patch+t*(9*ic);
                    for(int y=r-1;y<=r+1;y++)for(int v=col-1;v<=col+1;v++){
                        if(y>=0&&v>=0&&y<ih&&v<iw){
                            const i8 *srcp=a+(y*iw+v)*ic;
                            int l=0;
#ifdef __aarch64__
                            for(;l+16<=ic;l+=16)vst1q_s8(window+k+l,vld1q_s8(srcp+l));
#endif
                            for(;l<ic;l++)window[k+l]=srcp[l];
                            k+=ic;
                        }else for(int l=0;l<ic;l++)window[k++]=0;
                    }
                    x[t]=window;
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
            /* Each PSA head has at most 40 keys. Q14 exp LUT. */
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
YAPI int a1y_prepare(A1YoloJob*j,const u8*m,i8*arena,u32 cap,const u8*y,u32 bytes,u32 w,u32 h,u32 stride,u32 mask){
    if(!j)return -1;
    j->valid=0;
    if(!m||!arena||!y||((u64)m&3)||cap<YA||w!=320||(h!=213&&h!=180)||stride<w||stride>4096||(stride&1)
        ||bytes<2*(stride*(h-1)+w)||(mask&~A1Y_ALL))return -2;
    const u32 *u=(const u32*)m;
    if(u[0]!=0x4f593141||u[1]!=0x00324f4c||u[3]!=YB||u[4]!=YN||u[5]!=YA)return -3;
    j->model=m;j->arena=arena;j->uyvy=y;j->stride_px=stride;j->width=w;j->height=h;j->class_mask=mask;
    j->done[0]=j->done[1]=j->done[2]=0;j->valid=READY;
    return 0;
}
YAPI void a1y_worker(A1YoloJob*j,u32 tid){
    if(!j||tid>=3||j->valid!=READY)return;
    for(u32 i=0;i<YN;i++){
        layer(j,i,tid,3);a1y_observe(i,tid,3);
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
YAPI void a1y_serial(A1YoloJob*j){
    if(!j||j->valid!=READY)return;
    for(int i=0;i<YN;i++){layer(j,i,0,1);a1y_observe(i,0,1);}
    for(int k=0;k<3;k++)__atomic_store_n(j->done+k,YN,__ATOMIC_RELEASE);
}
/* Candidates use stable scale / cell / class order for equal scores. */
static inline int divround(int a,int b){return a<0?-((-a+b/2)/b):(a+b/2)/b;}
static int edge(const i8 *z,int base,int step,int limit,int side){
    int mx=-128;
    for(int i=0;i<16;i++)mx=max2(z[i],mx);
    int sum=0,dist=0;
    for(int i=0;i<16;i++){
        int p=tables[256+mx-z[i]];
        sum+=p;dist+=i*p;
    }
    /* Q8 grid units; 15 * 16 * 16384 * 256 fits a signed 32-bit word. */
    int q=base+side*divround(dist*256,sum);
    return clip(divround(q*step*(limit==320?320:limit),256*(limit==320?A11_W:A11_H)),0,limit);
}
static inline int overlap(const A1YoloBox*a,const A1YoloBox*b){
    /* Suppress near-identical competing labels in multi-class mode. */
    int threshold=a->class_id==b->class_id?45:65;
    int w=min2(a->x1,b->x1)-max2(a->x0,b->x0);
    int h=min2(a->y1,b->y1)-max2(a->y0,b->y0);
    if(w<=0||h<=0)return 0;
    int sum=(a->x1-a->x0)*(a->y1-a->y0)+(b->x1-b->x0)*(b->y1-b->y0);
    return 100*w*h>threshold*(sum-w*h);
}
YAPI u32 a1y_locked(const A1YoloJob*j,A1YoloBox out[8],uint32_t limit,const Stick*s){
    if(!j||!out||j->valid!=READY||!limit)return 0;
    for(int i=0;i<3;i++)if(__atomic_load_n(j->done+i,__ATOMIC_ACQUIRE)!=YN)return 0;
    if(limit>8)limit=8;
    const A1YoloHeader *m=(const A1YoloHeader*)j->model;
    typedef struct {u32 score,cls,level,pos;} Peak;
    Peak peaks[96];int n=0;
    for(int level=0;level<3;level++){
        const u32*d=graph[header[9+2*level]];
        const i8 *a=j->arena+d[13];
        for(u32 pos=0;pos<d[3]*d[4];pos++){
            for(int cl=1;cl<=7;cl++)if(j->class_mask&A1Y_BIT(cl)){
                /* Official COCO row indices, no INSECT supervision. */
                static const u8 ids[7][9]={{14},{0},{15,16,17,18,19,20,21,22,23},{0},{4},{2,3,5,7},{6}};
                static const u8 num[7]={1,1,9,0,1,4,1};
                if(!num[cl-1])continue;
                int val=-128;
                for(int j2=0;j2<num[cl-1];j2++)val=max2(val,a[pos*80+ids[cl-1][j2]]);
                u32 score=tables[val+128];

                if(score<((s && s->radius && (s->mask&(1u<<cl)))?keep_min(m->score_min[cl-1]):m->score_min[cl-1])||(n==96&&peaks[95].score>=score))continue;
                int i=n<96?n++:95;
                while(i&&peaks[i-1].score<score){peaks[i]=peaks[i-1];i--;}
                peaks[i]=(Peak){score,cl,level,pos};
            }
        }
    }
    u32 count=0;
    for(int i=0;i<n&&count<limit;i++){
        Peak p=peaks[i];int l=p.level,st=8<<l;
        const u32 *d=graph[header[9+2*l]];
        const i8 *z=j->arena+graph[header[10+2*l]][13]+64*p.pos;
        int x=(p.pos%d[4])*256+128,y=(p.pos/d[4])*256+128;
        A1YoloBox b;
        b.class_id=p.cls;b.score=p.score;
        b.x0=edge(z,x,st,j->width,-1);b.x1=edge(z+32,x,st,j->width,1);
        b.y0=edge(z+16,y,st,j->height,-1);b.y1=edge(z+48,y,st,j->height,1);
        if(b.x1<=b.x0+1||b.y1<=b.y0+1)continue;
        if (!eligible(s,b.class_id,(b.x0+b.x1)/2,(b.y0+b.y1)/2,b.score,m->score_min[b.class_id-1])) continue;
        int veto=0;
        for(u32 k=0;k<count;k++)if(overlap(&b,&out[k])){veto=1;break;}
        if(veto)continue;
        b.head_valid=0;b.head_x=0;b.head_y=0;
        out[count++]=b;
    }
    return count;
}

YAPI u32 a1y_results(const A1YoloJob*j,A1YoloBox out[8],u32 limit){return a1y_locked(j,out,limit,0);}

#define R2_SPEC 0
#include "sparse.h"
