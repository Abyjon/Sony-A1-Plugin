/* Four adjacent positions read each 3x3 depthwise coefficient once.
 * Width must be divisible by 4. C and source geometry are checked below. */
static __attribute__((noinline)) int dw4(const A1S_Job*j,int idx,int tid,int threads){
    const u32*d=GRAPH(j)[idx],*src=GRAPH(j)[d[1]];
    int w=d[4],h=d[3],c=d[5];
    if((w&3)||(c&15)||w<4||!h||c<=0||c>256||src[3]!=(u32)h||src[4]!=(u32)w||src[5]!=(u32)c||d[8]!=1||d[14]!=3)return 0;
    const i8*a=j->arena+src[13],*wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[15];
    const int*b=(const int*)(j->model+d[11]),*m=(const int*)(j->model+d[12]);
    i8*o=j->arena+d[13];
    static const i8 pad[256]={0};
    const int tiles=h*w/4,lo=tiles*tid/threads,hi=tiles*(tid+1)/threads;
    for(int t=lo;t<hi;t++){
        int p=4*t,y=p/w,x=p%w;
        const i8*in[3][6];
#pragma clang loop unroll(full)
        for(int dy=0;dy<3;dy++){
#pragma clang loop unroll(full)
            for(int dx=0;dx<6;dx++)in[dy][dx]=tap(a,y+dy-1,x+dx-1,h,w,c,pad);
        }
        for(int pos=0;pos<c;pos+=16){
            Row r[4]={0};
#pragma clang loop unroll(full)
            for(int k=0;k<8;k+=2){
                int8x16_t w0=vld1q_s8(wt+k*c+pos),w1=vld1q_s8(wt+(k+1)*c+pos);
#pragma clang loop unroll(full)
                for(int l=0;l<4;l++){
                    int8x16_t z=vld1q_s8(in[k/3][k%3+l]+pos);
                    int8x16_t zz=vld1q_s8(in[(k+1)/3][(k+1)%3+l]+pos);
                    widen(&r[l].lo,vmlal_s8(vmull_s8(vget_low_s8(z),vget_low_s8(w0)),vget_low_s8(zz),vget_low_s8(w1)));
                    widen(&r[l].hi,vmlal_high_s8(vmull_high_s8(z,w0),zz,w1));
                }
            }
            int8x16_t w8=vld1q_s8(wt+8*c+pos);
            int8x16_t v[4];
#pragma clang loop unroll(full)
            for(int l=0;l<4;l++){
                int8x16_t z=vld1q_s8(in[2][l+2]+pos);
                widen(&r[l].lo,vmull_s8(vget_low_s8(z),vget_low_s8(w8)));
                widen(&r[l].hi,vmull_high_s8(z,w8));
                v[l]=vcombine_s8(narrow8(r[l].lo,b+pos,m+pos),narrow8(r[l].hi,b+pos+8,m+pos+8));
            }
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
            for(int l=0;l<4;l++)vst1q_s8(o+(p+l)*c+pos,v[l]);
        }
    }
    return 1;
}

