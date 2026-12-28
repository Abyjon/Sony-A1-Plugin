/* Exact two-head PSA. Q,K,V are all activations and may all equal -128.
 * Do not sum any two of their products in signed 16-bit arithmetic. */
static inline int32x4_t dot16_exact(int32x4_t acc,int8x16_t a,int8x16_t b){
    acc=vpadalq_s16(acc,vmull_s8(vget_low_s8(a),vget_low_s8(b)));
    return vpadalq_s16(acc,vmull_high_s8(a,b));
}
static __attribute__((noinline)) int psa2(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int n=d[3]*d[4];
    if(n<1||n>40||d[5]!=128||d[7]!=2||src[5]!=256)return 0;
    int m=*(const int*)(j->model+d[12]);
    const i8*a=j->arena+src[13];
    i8*o=j->arena+d[13];
    /* Partition whole query tokens. Inputs are shared read-only. */
    for(int p=n*tid/threads;p<n*(tid+1)/threads;p++)for(int head=0;head<2;head++){
        const i8*qkv=a+head*128;
        const i8*q=qkv+256*p;
        int8x16_t q0=vld1q_s8(q),q1=vld1q_s8(q+16);
        int scores[40],peak=-2147483647,den=0;
        for(int t=0;t<n;t++){
            const i8*k=qkv+t*256+32;
            int32x4_t b=dot16_exact(vdupq_n_s32(0),q0,vld1q_s8(k));
            b=dot16_exact(b,q1,vld1q_s8(k+16));
            scores[t]=rescale(vaddvq_s32(b),m);
            peak=max2(peak,scores[t]);
        }
        for(int t=0;t<n;t++){
            scores[t]=tables[256+min2(255,peak-scores[t])];den+=scores[t];
        }
        for(int k=0;k<64;k+=32){
            int32x4_t v[8]={0};
            for(int t=0;t<n;t++){
                const i8*values=qkv+t*256+64+k;
                int16_t w=(int16_t)scores[t];
#pragma clang loop unroll(full)
                for(int z=0;z<4;z++){
                    int16x8_t x=vmovl_s8(vld1_s8(values+z*8));
                    v[2*z]=vmlal_n_s16(v[2*z],vget_low_s16(x),w);
                    v[2*z+1]=vmlal_high_n_s16(v[2*z+1],x,w);
                }
            }
            i8*dst=o+p*128+head*64+k;
#pragma clang loop unroll(full)
            for(int m0=0;m0<8;m0++){
#pragma clang loop unroll(full)
                for(int m1=0;m1<4;m1++){
                    int x=vgetq_lane_s32(v[m0],0);
                    /* Rotate a fixed lane to keep the signed integer rounding. */
                    v[m0]=vextq_s32(v[m0],v[m0],1);
                    dst[4*m0+m1]=x<0?-((-x+den/2)/den):(x+den/2)/den;
                }
            }
        }
    }
    return 1;
}
static __attribute__((noinline)) int class_one(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    if(d[5]!=1||d[6]!=64||d[14]!=1||d[9]||src[5]!=64)return 0;
    const i8*w=(const i8*)j->model+d[10],*a=j->arena+src[13];
    int bias=*(const int*)(j->model+d[11]),scale=*(const int*)(j->model+d[12]);
    int8x16x4_t wt=vld1q_s8_x4(w);
    int n=d[3]*d[4];
    for(int p=n*tid/threads;p<n*(tid+1)/threads;p++){
        int32x4_t b=vdupq_n_s32(0);
#pragma clang loop unroll(full)
        for(int k=0;k<4;k++)b=dot16_exact(b,wt.val[k],vld1q_s8(a+64*p+16*k));
        int x=vaddvq_s32(b)+bias;
        j->arena[d[13]+p]=clip(((i64)x*scale+(1<<23))>>24,-128,127);
    }
    return 1;
}
