/* Cortex-A35 kernel and SHA routines adapted locally from Track B-v5. */
#include "fast.h"
typedef uint8_t u8;
typedef int8_t i8;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;

#define H(j) ((const A1F_Header*)((j)->model))
#define GRAPH(j) ((const u32 (*)[16])((j)->model+256))
#define YN (H(j)->layers)
#define A11_W (H(j)->width)
#define A11_H (H(j)->height)
#define tables ((const u32*)(j->model+H(j)->sigmoid))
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
#ifdef __aarch64__
    /* Two adjacent OC panels reuse the same four pairs of broadcast input
       bytes. All approved convolutions have K and OC divisible by 16. */
    for(;k+16<=oc;k+=16){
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
#else
    for(;k<oc;k+=8){
        Acc a[4]={zero(),zero(),zero(),zero()};
        const i8 *w=wt+k*n;
        for(int j=0;j<n;j++){
            Acc v=load8(w+j*8);
            for(int t=0;t<4;t++)a[t]+=v*(int)x[t][j];
        }
        for(int t=0;t<count;t++)finish(a[t],bias+k,mul+k,out+t*oc+k,act);
    }
#endif
}
/* NN resample the actual UYVY view and fold 2x2 RGBY into 16 aligned channels. */
static inline void pixels(const A1F_Job*j,i8 *out,int start,int end){
    int W=A11_W,Ht=A11_H;
    for(int p=start;p<end;p++)for(int t=0;t<4;t++){
        int i=(p%(W/2))*2+t%2, k=(p/(W/2))*2+t/2;
        int x=((2*i+1)*j->width)/(2*W),y=((2*k+1)*j->height)/(2*Ht);
        const u8 *a=j->uyvy+2*(y*j->stride_px+(x&~1));
        int l=a[1+2*(x&1)]-128,u=a[0]-128,v=a[2]-128;
        int r=clip(l+((359*v+128)>>8),-128,127);
        int g=clip(l-((88*u+183*v+128)>>8),-128,127);
        int b=clip(l+((454*u+128)>>8),-128,127);
        i8 *dst=out+16*p+t;
        dst[0]=r;dst[4]=g;dst[8]=b;dst[12]=(77*r+150*g+29*b+128)>>8;
    }
}
static inline int rescale(int a,int m){return (int)(((i64)a*m+(1<<19))>>20);}
/* Hook point for offline verification before the next layer reuses storage. */
__attribute__((noinline,used)) void a1f_observe(u32 idx,u32 lane,u32 threads){
    __asm__ volatile(""::"r"(idx),"r"(lane),"r"(threads):"memory");
}
static void layer(const A1F_Job*j,int idx,int tid,int threads){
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
    if(op==1){
        for(int p=lo;p<hi;p+=4){
            i8 patch[4][9*96];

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
        int r=(p/w)*s,col=(p%w)*s;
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
        }else if(op==6){
            int start=((r/2)*iw+col/2)*c;
            for(int k=0;k<c;k++)dst[k]=a[start+k];
        }
    }
}
#define READY 0x31594f4cu
FAPI int a1f_prepare(A1F_Job*j,const u8*m,i8*arena,u32 cap,const u8*y,u32 bytes,u32 w,u32 h,u32 stride,u32 mask){
    if(!j)return -1;
    j->valid=0;
    if(!m||!arena||!y||((u64)m&3))return -2;
    const A1F_Header *v=(const A1F_Header*)m;
    const u32 *u=(const u32*)m;
    if(u[0]!=0x41463141||u[1]!=0x00375453||v->version!=7||!v->layers||v->layers>200||
       v->arena>cap||v->class_id>6||!mask||(v->class_id&&!(mask&A1F_BIT(v->class_id)))||(mask&~126u))return -3;
    if(v->stage==1 ? (w!=320||(h!=213&&h!=180)) : (w<16||w>640||(w&1)||h<16||h>426))return -4;
    if(stride<w||stride>4096||(stride&1)||bytes<2*(stride*(h-1)+w))return -5;
    j->model=m;j->arena=arena;j->uyvy=y;j->stride_px=stride;j->width=w;j->height=h;j->class_mask=mask;
    j->done[0]=j->done[1]=j->done[2]=0;j->valid=READY;
    return 0;
}
FAPI void a1f_worker(A1F_Job*j,u32 tid){
    if(!j||tid>=3||j->valid!=READY)return;
    for(u32 i=0;i<YN;i++){
        layer(j,i,tid,3);a1f_observe(i,tid,3);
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
FAPI void a1f_serial(A1F_Job*j){
    if(!j||j->valid!=READY)return;
    for(int i=0;i<YN;i++){layer(j,i,0,1);a1f_observe(i,0,1);}
    for(int k=0;k<3;k++)__atomic_store_n(j->done+k,YN,__ATOMIC_RELEASE);
}
static int rnd(int a,int b){return a<0?-((-a+b/2)/b):(a+b/2)/b;}
/* Offsets are Q6 in cells. Size channels encode log2(cells) in Q4. */
static int xy(int p,int q,int n,int grid){
    return rnd((64*p+32+q)*n,64*grid);
}
static int overlap(const A1F_Result *a,const A1F_Result *b){
    int w=min2(a->x1,b->x1)-max2(a->x0,b->x0);
    int h=min2(a->y1,b->y1)-max2(a->y0,b->y0);
    if(w<=0||h<=0)return 0;
    int uni=(a->x1-a->x0)*(a->y1-a->y0)+(b->x1-b->x0)*(b->y1-b->y0)-w*h;
    return w*h*100>uni*(a->class_id==b->class_id?40:65);
}
FAPI u32 a1f_results(const A1F_Job*j,A1F_Result out[8],u32 limit){
    if(!j||!out||!limit||j->valid!=READY)return 0;
    for(int t=0;t<3;t++)if(__atomic_load_n(j->done+t,__ATOMIC_ACQUIRE)!=YN)return 0;
    const A1F_Header *v=H(j);const u32*d=GRAPH(j)[YN-1];
    const i8*a=j->arena+d[13];
    int h=d[3],w=d[4],H0=j->height,W=j->width;
    typedef struct {int score,p,k;} Peak;
    Peak top[64];int n=0;
    for(int p=0;p<h*w;p++)for(int k=1;k<=6;k++){
        if(!(j->class_mask&(1u<<k))||(v->class_id&&v->class_id!=k))continue;
        int sc=tables[128+a[p*16+k-1]];
        if(sc<(int)(v->class_id?v->body_min:v->cut[k-1])||(n==64&&sc<=top[63].score))continue;
        int i=n<64?n++:63;
        for(;i>0&&sc>top[i-1].score;i--)top[i]=top[i-1];
        top[i]=(Peak){sc,p,k};
    }
    int m=0;limit=min2((int)(limit>8?8:limit),v->stage==2?1:8);
    for(int t=0;t<n&&m<(int)limit;t++){
        int p=top[t].p,id=top[t].k;
        const i8*z=a+p*16;
        int x=xy(p%w,z[6],W,w),y=xy(p/w,z[7],H0,h);
        int bw=rnd(tables[384+z[8]]*W,256*w),bh=rnd(tables[384+z[9]]*H0,256*h);
        if(bw<2||bh<2)continue;
        A1F_Result q={.class_id=id,.score=top[t].score};
        q.x0=clip(x-bw/2,0,W);q.x1=clip(x+(bw+1)/2,0,W);
        q.y0=clip(y-bh/2,0,H0);q.y1=clip(y+(bh+1)/2,0,H0);
        if(q.x1<=q.x0+1||q.y1<=q.y0+1)continue;
        int drop=0;
        for(int k=0;k<m;k++)if(overlap(&q,out+k))drop=1;
        if(drop)continue;
        for(int k=0;k<(id<=3?2:1);k++){
            int best=-129,X=0,Y=0;
            for(int i=0;i<h*w;i++){
                const i8*b=a+16*i;
                if(b[10+k]<=best)continue;
                int xx=xy(i%w,b[12+2*k],W,w),yy=xy(i/w,b[13+2*k],H0,h);
                if(xx<(int)q.x0||xx>=(int)q.x1||yy<(int)q.y0||yy>=(int)q.y1)continue;
                best=b[10+k];X=xx;Y=yy;
            }
            u32 s=best==-129?0:tables[128+best];
            if(!k){
                q.part_score=s;
                if(s>=v->part_min&&v->part_min<1000){q.part_valid=1;q.part_x=X;q.part_y=Y;}
            }else{
                q.eye_score=s;
                if(s>=v->eye_min&&v->eye_min<1000&&q.part_valid){
                    q.eye_valid=1;q.eye_x=X;q.eye_y=Y;
                }
            }
        }
        out[m++]=q;
    }
    return m;
}
