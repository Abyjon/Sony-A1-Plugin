static __attribute__((always_inline)) inline void small_dot(Acc*r,const i8**x,const i8*w,int ic,uint8x16_t perm){
 const i8 *p0=x[0],*p1=x[1],*p2=x[2],*p3=x[3],*p4=x[4],*p5=x[5],*p6=x[6],*p7=x[7];
 __asm__ volatile(
 "1:\n"
 "ld1 {v0.16b,v1.16b,v2.16b,v3.16b},[%16],#64\n"
 "tbl v0.16b,{v0.16b},%26.16b\n"
 "tbl v1.16b,{v1.16b},%26.16b\n"
 "tbl v2.16b,{v2.16b},%26.16b\n"
 "tbl v3.16b,{v3.16b},%26.16b\n"
 "ld1r {v4.8h},[%18],#2\n"
 "ld1r {v5.8h},[%18],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "ld1r {v4.8h},[%19],#2\n"
 "ld1r {v5.8h},[%19],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %2.4s,v6.8h\n"
 "sadalp %3.4s,v7.8h\n"
 "ld1r {v4.8h},[%20],#2\n"
 "ld1r {v5.8h},[%20],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "ld1r {v4.8h},[%21],#2\n"
 "ld1r {v5.8h},[%21],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %6.4s,v6.8h\n"
 "sadalp %7.4s,v7.8h\n"
 "ld1r {v4.8h},[%22],#2\n"
 "ld1r {v5.8h},[%22],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "ld1r {v4.8h},[%23],#2\n"
 "ld1r {v5.8h},[%23],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %10.4s,v6.8h\n"
 "sadalp %11.4s,v7.8h\n"
 "ld1r {v4.8h},[%24],#2\n"
 "ld1r {v5.8h},[%24],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "ld1r {v4.8h},[%25],#2\n"
 "ld1r {v5.8h},[%25],#2\n"
 "smull v6.8h,v0.8b,v4.8b\n"
 "smull2 v7.8h,v0.16b,v4.16b\n"
 "smlal v6.8h,v1.8b,v5.8b\n"
 "smlal2 v7.8h,v1.16b,v5.16b\n"
 "sadalp %14.4s,v6.8h\n"
 "sadalp %15.4s,v7.8h\n"
 "ld1r {v4.8h},[%18],#2\n"
 "ld1r {v5.8h},[%18],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %0.4s,v6.8h\n"
 "sadalp %1.4s,v7.8h\n"
 "ld1r {v4.8h},[%19],#2\n"
 "ld1r {v5.8h},[%19],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %2.4s,v6.8h\n"
 "sadalp %3.4s,v7.8h\n"
 "ld1r {v4.8h},[%20],#2\n"
 "ld1r {v5.8h},[%20],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %4.4s,v6.8h\n"
 "sadalp %5.4s,v7.8h\n"
 "ld1r {v4.8h},[%21],#2\n"
 "ld1r {v5.8h},[%21],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %6.4s,v6.8h\n"
 "sadalp %7.4s,v7.8h\n"
 "ld1r {v4.8h},[%22],#2\n"
 "ld1r {v5.8h},[%22],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %8.4s,v6.8h\n"
 "sadalp %9.4s,v7.8h\n"
 "ld1r {v4.8h},[%23],#2\n"
 "ld1r {v5.8h},[%23],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %10.4s,v6.8h\n"
 "sadalp %11.4s,v7.8h\n"
 "ld1r {v4.8h},[%24],#2\n"
 "ld1r {v5.8h},[%24],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %12.4s,v6.8h\n"
 "sadalp %13.4s,v7.8h\n"
 "ld1r {v4.8h},[%25],#2\n"
 "ld1r {v5.8h},[%25],#2\n"
 "smull v6.8h,v2.8b,v4.8b\n"
 "smull2 v7.8h,v2.16b,v4.16b\n"
 "smlal v6.8h,v3.8b,v5.8b\n"
 "smlal2 v7.8h,v3.16b,v5.16b\n"
 "sadalp %14.4s,v6.8h\n"
 "sadalp %15.4s,v7.8h\n"
 "subs %w17,%w17,#8\n"
 "b.ne 1b\n"
 :"+&w"(r[0].a),"+&w"(r[0].b),"+&w"(r[1].a),"+&w"(r[1].b),"+&w"(r[2].a),"+&w"(r[2].b),"+&w"(r[3].a),"+&w"(r[3].b),"+&w"(r[4].a),"+&w"(r[4].b),"+&w"(r[5].a),"+&w"(r[5].b),"+&w"(r[6].a),"+&w"(r[6].b),"+&w"(r[7].a),"+&w"(r[7].b),"+&r"(w),"+&r"(ic),"+&r"(p0),"+&r"(p1),"+&r"(p2),"+&r"(p3),"+&r"(p4),"+&r"(p5),"+&r"(p6),"+&r"(p7)
 : "w"(perm):"memory","cc","v0","v1","v2","v3","v4","v5","v6","v7");
}
/* Original OC8 layout applies to 8 and 24 output channels. The two input
 * channels of each OC pair are interleaved locally, with no resident copy. */
static __attribute__((noinline)) int small_panels(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int w=d[4],h=d[3],iw=src[4],ih=src[3],c=d[5],ic=d[6],s=d[8];
    if((w&7)||w<8||h<1||d[14]!=3||(c!=8&&c!=24)||(ic!=16&&ic!=24)||
       src[5]!=(u32)ic||(s!=1&&s!=2)||w*s!=iw||h*s!=ih)return 0;
    const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    i8*o=j->arena+d[13];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    static const i8 pad[24]={0};
    const uint8x16_t perm={0,8,1,9,2,10,3,11,4,12,5,13,6,14,7,15};
    int tiles=w*h/8;
    for(int tile=tiles*tid/threads;tile<tiles*(tid+1)/threads;tile++){
        int p=tile*8,y=(p/w)*s,x=(p%w)*s,step=ic*s;
        for(int oc=0;oc<c;oc+=8){
            Acc r[8]={0};
            for(int ky=(y==0);ky<3-(y==ih-1);ky++){
                const i8*row=a+((y+ky-1)*iw+x)*ic;
                for(int kx=-1;kx<=1;kx++){
                    const i8*ptr[8];
                    ptr[0]=x+kx<0?pad:row+kx*ic;
#pragma clang loop unroll(full)
                    for(int z=1;z<7;z++)ptr[z]=row+z*step+kx*ic;
                    ptr[7]=x+7*s+kx>=iw?pad:row+7*step+kx*ic;
                    const i8*wgt=wt+oc*9*ic+(3*ky+kx+1)*ic*8;
                    small_dot(r,ptr,wgt,ic,perm);
                }
            }
            int8x16_t v[4];
#pragma clang loop unroll(full)
            for(int i=0;i<4;i++)v[i]=vcombine_s8(narrow8(r[2*i],b+oc,m+oc),narrow8(r[2*i+1],b+oc,m+oc));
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
                        ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));
                        v[l]=vqtbx4q_s8(v[l],table,ix[l]);
                    }
                }
            }
#pragma clang loop unroll(full)
            for(int l=0;l<4;l++){
                vst1_s8(o+(p+l*2)*c+oc,vget_low_s8(v[l]));
                vst1_s8(o+(p+l*2+1)*c+oc,vget_high_s8(v[l]));
            }
        }
    }
    return 1;
}

#include "attention.h"
#include "dw4.h"
/* Extra paired layout inner loop, Cortex-A35. Included after deep_kernel.h.
 * Same packed weight order as the lean candidate. Each horizontal pair in
 * a signed 16-bit vector lane represents independent signed 8-bit products. */
#include "rev_asm.h"
static __attribute__((noinline)) int six_point(const A1S_Job *j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],k=d[14],iw=src[4],ih=src[3];
    const i8 *a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    i8 *o=j->arena+d[13];
    static const i8 pad[256]={0};
    const int g=c/16,tiles=(h*w+5)/6,n=tiles*g;
    for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
        int tile=t/g,oc=16*(t%g),p=tile*6,count=min2(6,h*w-p);
        Row r[6]={0};
        const i8*q=wt+oc*ic*k*k;
        if(1){
            const i8 *x[6];
#pragma clang loop unroll(full)
            for(int l=0;l<6;l++)x[l]=a+(l<count?p+l:p)*src[5];
            six_dot(r,x,q,ic);
        }else{
            int row=p/w,col=p%w;
            if(col+6<=w){
                int y=row*s;
                for(int ky=(y==0);ky<3-(y==ih-1);ky++){
                    const i8*base=a+((y+ky-1)*iw+col*s)*ic;
                    for(int kx=-1;kx<=1;kx++){
                        const i8*x[6];
                        x[0]=col+kx>=0?base+kx*ic:pad;
#pragma clang loop unroll(full)
                        for(int l=1;l<5;l++)x[l]=base+(l*s+kx)*ic;
                        x[5]=(col+5)*s+kx<iw?base+(5*s+kx)*ic:pad;
                        six_dot(r,x,q+(ky*3+kx+1)*ic*16,ic);
                    }
                }
            }else{
                for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
                    const i8*x[6];
#pragma clang loop unroll(full)
                    for(int l=0;l<6;l++)x[l]=l<count?tap(a,((p+l)/w)*s+dy,((p+l)%w)*s+dx,ih,iw,ic,pad):pad;
                    six_dot(r,x,q,ic);q+=16*ic;
                }
            }
        }
        int8x16_t v[6];
#pragma clang loop unroll(full)
        for(int l=0;l<6;l++)
            v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
        if(d[9]){
            uint8x16_t ix[6];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
            for(int l=0;l<6;l++){
                ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
                v[l]=vqtbl4q_s8(table,ix[l]);
            }
#pragma clang loop unroll(full)
            for(int off=64;off<256;off+=64){
                table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
                for(int l=0;l<6;l++){
                    ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));
                    v[l]=vqtbx4q_s8(v[l],table,ix[l]);
                }
            }
        }
#pragma clang loop unroll(full)
        for(int l=0;l<6;l++)if(l<count)vst1q_s8(o+(p+l)*c+oc,v[l]);
    }
    return 1;
}
static __attribute__((noinline)) int six_spatial(const A1S_Job *j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int h=d[3],w=d[4],c=d[5],ic=d[6],s=d[8],k=d[14],iw=src[4],ih=src[3];
    const i8 *a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    i8 *o=j->arena+d[13];
    static const i8 pad[256]={0};
    const int g=c/16,tiles=(h*w+5)/6,n=tiles*g;
    for(int t=n*tid/threads;t<n*(tid+1)/threads;t++){
        int tile=t/g,oc=16*(t%g),p=tile*6,count=min2(6,h*w-p);
        Row r[6]={0};
        const i8*q=wt+oc*ic*k*k;
        if(0){
            const i8 *x[6];
#pragma clang loop unroll(full)
            for(int l=0;l<6;l++)x[l]=a+(l<count?p+l:p)*src[5];
            six_dot(r,x,q,ic);
        }else{
            int row=p/w,col=p%w;
            if(col+6<=w){
                int y=row*s;
                for(int ky=(y==0);ky<3-(y==ih-1);ky++){
                    const i8*base=a+((y+ky-1)*iw+col*s)*ic;
                    for(int kx=-1;kx<=1;kx++){
                        const i8*x[6];
                        x[0]=col+kx>=0?base+kx*ic:pad;
#pragma clang loop unroll(full)
                        for(int l=1;l<5;l++)x[l]=base+(l*s+kx)*ic;
                        x[5]=(col+5)*s+kx<iw?base+(5*s+kx)*ic:pad;
                        six_dot(r,x,q+(ky*3+kx+1)*ic*16,ic);
                    }
                }
            }else{
                for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
                    const i8*x[6];
#pragma clang loop unroll(full)
                    for(int l=0;l<6;l++)x[l]=l<count?tap(a,((p+l)/w)*s+dy,((p+l)%w)*s+dx,ih,iw,ic,pad):pad;
                    six_dot(r,x,q,ic);q+=16*ic;
                }
            }
        }
        int8x16_t v[6];
#pragma clang loop unroll(full)
        for(int l=0;l<6;l++)
            v[l]=vcombine_s8(narrow8(r[l].lo,b+oc,m+oc),narrow8(r[l].hi,b+oc+8,m+oc+8));
        if(d[9]){
            uint8x16_t ix[6];int8x16x4_t table=vld1q_s8_x4(lut);
#pragma clang loop unroll(full)
            for(int l=0;l<6;l++){
                ix[l]=veorq_u8(vreinterpretq_u8_s8(v[l]),vdupq_n_u8(128));
                v[l]=vqtbl4q_s8(table,ix[l]);
            }
#pragma clang loop unroll(full)
            for(int off=64;off<256;off+=64){
                table=vld1q_s8_x4(lut+off);
#pragma clang loop unroll(full)
                for(int l=0;l<6;l++){
                    ix[l]=vsubq_u8(ix[l],vdupq_n_u8(64));
                    v[l]=vqtbx4q_s8(v[l],table,ix[l]);
                }
            }
        }
#pragma clang loop unroll(full)
        for(int l=0;l<6;l++)if(l<count)vst1q_s8(o+(p+l)*c+oc,v[l]);
    }
    return 1;
}
static int fast(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx];
    if(d[0]==2&&dw4(j,idx,tid,threads))return 1;
    if(d[0]==8&&psa2(j,idx,tid,threads))return 1;
    if(d[0]==1&&d[5]==1&&class_one(j,idx,tid,threads))return 1;
    if(d[0]==1&&((d[5]&15)==8)&&small_panels(j,idx,tid,threads))return 1;
    if(d[0]==1 && d[5]%16==0 && d[6] && d[6]%8==0 &&
       (d[14]==1 || (d[14]==3 && d[6]<=256)) && OPT_CONV)
        return d[14]==1?six_point(j,idx,tid,threads):six_spatial(j,idx,tid,threads);
    return fast_four(j,idx,tid,threads);
}

