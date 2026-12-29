#include "engine_v2.h"
#ifdef __aarch64__
#include <arm_neon.h>
#else
typedef i8 v8 __attribute__((vector_size(8),aligned(1)));
typedef int wide __attribute__((vector_size(32),aligned(1)));
#endif
static inline int clamp(int x,int a,int b){return x<a?a:x>b?b:x;}
static inline i8 sat(i64 x){return clamp((int)((x+(1<<19))>>20),-127,127);}
static inline const u32 *desc(const A1Job*j,u32 i){return (const u32*)(j->model+384)+20*i;}
API int a1v2_prepare(A1Job *j,const u8 *m,i8 *a,u32 cap,const u8 *y,u32 bytes,u32 width,u32 h,u32 s){
    if(!j||!m||!a||!y||((u64)m&3)||s<width||s>1024||(s&1)||h>240||bytes<2*s*h)return -1;
    const A1Mod2 *hdr=(const A1Mod2*)m;
    if(hdr->stage==1){if(width!=320||h<128)return -2;}
    else if(hdr->stage!=2||width!=h||(width!=96&&width!=128))return -2;
    if(cap<hdr->arena)return -3;
    j->model=m;j->arena=a;j->yc=y;j->width=width;j->height=h;j->stride=s;j->bytes=bytes;
    j->canvas_w=hdr->w;j->canvas_h=hdr->h;j->layers=hdr->layers;
    for(int i=0;i<3;i++)j->done[i]=0;
    return 0;
}
static void preprocess(const A1Job *j,i8 *out,u32 lo,u32 hi,const i8 *table){
    int w=j->canvas_w,h=j->canvas_h;
    for(u32 p=lo;p<hi;p++){
        int x=p%w,y=p/w;
        int r=124,g=116,b=104;
        if(x>=0&&x<w&&y>=0&&y<h){
            int xx=(2*x+1)*j->width/(2*w),yy=(2*y+1)*j->height/(2*h);
            const u8 *q=j->yc+2*(yy*j->stride+(xx&~1));
            int l=q[1+2*(xx&1)],u=q[0]-128,v=q[2]-128;
            r=clamp(l+((359*v+128)>>8),0,255);
            g=clamp(l-((88*u+183*v+128)>>8),0,255);
            b=clamp(l+((454*u+128)>>8),0,255);
        }
        out[p*3]=table[r*3];out[p*3+1]=table[g*3+1];out[p*3+2]=table[b*3+2];
    }
}
static inline i8 rq(int x,int mul,const i8 *lut){
    i64 a=((i64)x*mul+(1<<19))>>20;
    return lut[a< -512?0:a>511?1023:(int)a+512];
}
static void conv(const A1Job*j,const u32*d,const i8*in,i8*out,u32 lo,u32 hi,u32 lane){
    const u32 *src=desc(j,d[1]);
    const i8 *wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[13];
    const int *bias=(const int*)(j->model+d[11]),*mul=(const int*)(j->model+d[12]);
    int ch=src[6],ih=src[4],iw=src[5],oc=d[6],k=d[7],s=d[8],width=d[5],n=k*k*ch;
    /* The widest detector convolution consumes 3*3*168 bytes per site. */
    i8 (*col)[1512]=(i8 (*)[1512])(j->arena+((const A1Mod2*)j->model)->arena-18144+6048*lane);
    for(u32 p=lo;p<hi;p+=4){
        int cnt=hi-p>=4?4:(int)(hi-p);
        const i8 *x[4];
        for(int m=0;m<4;m++){
            int t=p+(m<cnt?m:0);
            if(k==1){x[m]=in+t*ch;continue;}
            int y=t/width*s-1,u=t%width*s-1;
            x[m]=col[m];
            for(int v=0;v<9;v++){
                int yy=y+v/3,xx=u+v%3;
                i8 *b=col[m]+ch*v;
                if(yy<0||yy>=ih||xx<0||xx>=iw){
                    for(int c=0;c<ch;c++)b[c]=0;
                }else{
                    const i8 *q=in+(yy*iw+xx)*ch;
                    for(int c=0;c<ch;c++)b[c]=q[c];
                }
            }
        }
        for(int o=0;o<oc;o+=8){
            const i8 *w=wt+n*o;
            int res[4][8];
#ifdef __aarch64__
            int32x4_t l[4],r[4];
            for(int m=0;m<4;m++){l[m]=vld1q_s32(bias+o);r[m]=vld1q_s32(bias+o+4);}
            for(int a=0;a<n;a+=2){
                int8x8_t w0=vld1_s8(w+a*8);
                int8x8_t w1=a+1<n?vld1_s8(w+a*8+8):vdup_n_s8(0);
                #pragma clang loop unroll(full)
                for(int m=0;m<4;m++){
                    int16x8_t z=vmull_s8(w0,vdup_n_s8(x[m][a]));
                    if(a+1<n)z=vmlal_s8(z,w1,vdup_n_s8(x[m][a+1]));
                    l[m]=vaddw_s16(l[m],vget_low_s16(z));r[m]=vaddw_high_s16(r[m],z);
                }
            }
            for(int m=0;m<4;m++){vst1q_s32(res[m],l[m]);vst1q_s32(res[m]+4,r[m]);}
#else
            wide sum[4];
            for(int m=0;m<4;m++)sum[m]=*(const wide*)(bias+o);
            for(int a=0;a<n;a++){
                wide z=__builtin_convertvector(*(const v8*)(w+a*8),wide);
                for(int m=0;m<4;m++)sum[m]+=z*(int)x[m][a];
            }
            for(int m=0;m<4;m++)*(wide*)res[m]=sum[m];
#endif
            for(int m=0;m<cnt;m++)for(int c=0;c<8;c++)
                out[(p+m)*oc+o+c]=rq(res[m][c],mul[o+c],lut+(d[1]==0?(o+c)*1024:0));
        }
    }
}
static void depth(const A1Job*j,const u32*d,const i8*in,i8*out,u32 lo,u32 hi){
    const u32 *src=desc(j,d[1]);
    const i8 *wt=(const i8*)j->model+d[10],*lut=(const i8*)j->model+d[13];
    const int *bias=(const int*)(j->model+d[11]),*mul=(const int*)(j->model+d[12]);
    int ch=d[6],ih=src[4],iw=src[5],k=d[7],s=d[8],width=d[5];
    for(int p=(int)lo;p<(int)hi;p++){
        const i8 *ptr[25],*wp[25];int used=0;
        for(int v=0;v<k*k;v++){
            int y=p/width*s+v/k-k/2,x=p%width*s+v%k-k/2;
            if(y>=0&&y<ih&&x>=0&&x<iw){ptr[used]=in+(y*iw+x)*ch;wp[used++]=wt+v*ch;}
        }
        for(int c=0;c<ch;c+=8){
            int sums[8];
#ifdef __aarch64__
            int32x4_t l=vld1q_s32(bias+c),r=vld1q_s32(bias+c+4);
            for(int z=0;z<used;z++){
                int16x8_t v=vmull_s8(vld1_s8(ptr[z]+c),vld1_s8(wp[z]+c));
                l=vaddw_s16(l,vget_low_s16(v));r=vaddw_high_s16(r,v);
            }
            vst1q_s32(sums,l);vst1q_s32(sums+4,r);
#else
            wide sum=*(const wide*)(bias+c);
            for(int z=0;z<used;z++)sum+=__builtin_convertvector(*(const v8*)(ptr[z]+c),wide)*
                                         __builtin_convertvector(*(const v8*)(wp[z]+c),wide);
            *(wide*)sums=sum;
#endif
            for(int i=0;i<8;i++)out[p*ch+c+i]=rq(sums[i],mul[c+i],lut);
        }
    }
}
static void layer(A1Job*j,u32 idx,u32 lane,u32 lanes){
    const u32 *d=desc(j,idx),*a=desc(j,d[1]),*b=desc(j,d[2]);
    const i8 *x=j->arena+a[9],*y=j->arena+b[9];
    i8 *out=j->arena+d[9];
    int ch=d[6],n=d[4]*d[5],A=d[15],B=d[16];
    int lo=n*lane/lanes,hi=n*(lane+1)/lanes;
    switch(d[0]){
    case 0:preprocess(j,out,lo,hi,(const i8*)j->model+d[13]);break;
    case 1:conv(j,d,x,out,lo,hi,lane);break;
    case 2:depth(j,d,x,out,lo,hi);break;
    case 3:{
        int N=a[4]*a[5];
        for(int c=lane;c<ch;c+=lanes){
            int sum=0;
            for(int p=0;p<N;p++)sum+=x[p*ch+c];
            out[c]=sum>=0?(sum+N/2)/N:-((-sum+N/2)/N);
        }break;
    }
    case 4:for(int p=lo*ch;p<hi*ch;p++)out[p]=sat((i64)x[p%ch]*y[p]*A);break;
    case 5:for(int p=lo*ch;p<hi*ch;p++)out[p]=sat((i64)x[p]*A+(i64)y[p]*B);break;
    case 6:
        for(int p=lo;p<hi;p++){
            int u=p%d[5],v=p/d[5],w=a[5],h=a[4],xx=u/2,yy=v/2;
            int dx=clamp(xx+((u&1)?1:-1),0,w-1),dy=clamp(yy+((v&1)?1:-1),0,h-1);
            for(int c=0;c<ch;c++)out[p*ch+c]=(9*x[(yy*w+xx)*ch+c]+3*x[(dy*w+xx)*ch+c]+
                   3*x[(yy*w+dx)*ch+c]+x[(dy*w+dx)*ch+c]+8)>>4;
        }break;
    case 8:{
        int off=0;
        for(int q=0;q<3;q++){
            const u32 *src=desc(j,d[1+q]);
            const i8 *z=j->arena+src[9];
            int k=src[6],w=d[5];
            for(int p=lo;p<hi;p++){
                int from=(((p/w)>>q)*src[5]+((p%w)>>q))*k;
                for(int c=0;c<k;c++)out[p*ch+off+c]=z[from+c];
            }
            off+=k;
        }break;
    }
    case 7:{
        int offset=0;
        for(int q=0;q<3&&offset<ch;q++){
            const u32 *src=desc(j,d[1+q]);
            const i8 *z=j->arena+src[9];
            int k=src[6];
            for(int p=lo;p<hi;p++)for(int c=0;c<k;c++)
                out[p*ch+offset+c]=sat((i64)z[p*k+c]*(int)d[15+q]);
            offset+=k;
        }break;
    }}
}
API void a1v2_features(A1Job*j){for(u32 i=0;i<j->layers-3;i++)layer(j,i,0,1);}
API void a1v2_serial(A1Job*j){for(u32 i=0;i<j->layers;i++)layer(j,i,0,1);}
/* Three caller-owned persistent workers. Each owns one counter and disjoint outputs.
 * All three must join a frame. The next prepare is after all three returned. */
API void a1v2_worker(A1Job*j,u32 lane){
    if(lane>=3)return;
    for(u32 i=0;i<j->layers;i++){
        layer(j,i,lane,3);
        __atomic_store_n(&j->done[lane],i+1,__ATOMIC_RELEASE);
        for(int k=0;k<3;k++)while(__atomic_load_n(&j->done[k],__ATOMIC_ACQUIRE)<i+1){
#ifdef __aarch64__
            __asm__ volatile("yield");
#else
            __asm__ volatile("pause");
#endif
        }
    }
}
/* Tiny birds against a quiet background: the heatmap can prefer a long wing.
 * Search for a compact high-contrast patch near both peaks. This is a
 * foreground estimate, not proof of an eye. Coordinates are input pixels. */
static void compact(const A1Job*j,A1Result *a,const A1Result *b){
    if(a->class_id!=1 || !a->accepted || !b->accepted)return;
    int w=a->bw,h=a->bh,r=w>h?w:h;
    if(r>30 || r<5 || w<4 || h<4)return;
    int x=a->x,y=a->y,R=clamp(r+4,12,32),s=j->stride*2;
    if(x<R||y<R||x+R>=320||y+R>=(int)j->height)return;
    const u8 *z=j->yc+1;
    int sum=0,n=0,dev=0;
    for(int pass=0;pass<2;pass++){
        for(int i=-R;i<=R;i++)for(int q=0;q<4;q++){
            int X=x+(q<2?i:(q==2?-R:R)),Y=y+(q<2?(q?-R:R):i);
            int v=z[s*Y+2*X];
            if(!pass){sum+=v;n++;}
            else dev+=v>sum?v-sum:sum-v;
        }
        if(!pass)sum/=n;
    }
    if(dev>n*20)return;
    /* Never pull an already textured primary point towards the torso. */
    int flat=0;
    for(int t=y-1;t<=y+1;t++)for(int u=x-1;u<=x+1;u++){
        int diff=z[t*s+2*u]-sum;
        flat+=diff<0?-diff:diff;
    }
    if(flat>9*8)return;
    int d=clamp((w<h?w:h)/3,2,4);
    int best=88*(2*d+1)*(2*d+1),xx=x,yy=y;
    for(int t=y-R+d;t<=y+R-d;t++)for(int u=x-R+d;u<=x+R-d;u++){
        if(u<b->bx||u>=b->bx+b->bw||t<b->by||t>=b->by+b->bh)continue;
        int v=0;
        for(int k=-d;k<=d;k++)for(int l=-d;l<=d;l++)v+=z[(t+k)*s+2*(u+l)]-sum;
        if(v<0)v=-v;
        if(v>best){best=v;xx=u;yy=t;}
    }
    a->x=xx;a->y=yy;
    a->bx=clamp(xx-w/2,0,320-w);a->by=clamp(yy-h/2,0,j->height-h);
}
API void a1v2_results(const A1Job*j,A1Result out[2]){
    const A1Mod2 *hdr=(const A1Mod2*)j->model;
    const u32 *d=desc(j,hdr->map);
    const i8 *map=j->arena+d[9];
    const int *lut=(const int*)(j->model+hdr->peak);
    int w=d[5],h=d[4],W=j->width,H=j->height;
    for(int i=0;i<2;i++){
        const A1Slot *r=(const A1Slot*)(j->model+128+32*i);
        A1Result *p=out+i;
        int best=-129,k=0;
        for(int t=0;t<w*h;t++){
            int v=map[t*8+i];
            if(v>best){best=v;k=t;}
        }
        int u=k%w,v=k/w;
        i64 X=0,Y=0,S=0,B=0,C=0;
        for(int y=v-1;y<=v+1;y++)for(int x=u-1;x<=u+1;x++){
            if((unsigned)x>=(unsigned)w||(unsigned)y>=(unsigned)h)continue;
            const i8 *z=map+(y*w+x)*8;
            int m=lut[best-z[i]];
            X+=((2*x+1)*16+(i?0:clamp(z[6],-48,48)))*m;
            Y+=((2*y+1)*16+(i?0:clamp(z[7],-48,48)))*m;
            S+=m;
            B+=m*z[r->width];C+=m*z[r->height];
        }
        p->class_id=r->class_id;p->part_id=r->part_id;
        p->score=best;p->accepted=best>=r->cut;
        p->x=clamp(X*W/(32*w*S),0,W-1);p->y=clamp(Y*H/(32*h*S),0,H-1);
        p->bw=clamp((B*W+32*S)/(64*S),1,W);
        p->bh=clamp((C*H+32*S)/(64*S),1,H);
        p->bx=clamp(p->x-p->bw/2,0,W-p->bw);
        p->by=clamp(p->y-p->bh/2,0,H-p->bh);
    }
    if(hdr->stage==2){
        A1Result *eye=out,*head=out+1;
        if(!head->accepted || eye->x<head->bx || eye->y<head->by ||
           eye->x>=head->bx+head->bw || eye->y>=head->by+head->bh)eye->accepted=0;
    }else compact(j,out,out+1);
}
