/* Offline readout-preserving demand evaluation. Caller supplies frozen descriptors.
   Valid only for the verified M1 and YOLO11 graphs. All 3 lanes have private plans.
   The uncomputed cells are deliberately undefined and must not be exposed as dense tensors.
   Existing decoders/single-frame votes only consult cells at or above keep_min(). */
typedef struct {
    uint16_t halo[640], peaks[640];
    u32 active, total[3][2], enabled, relaxed;
} R2Plan;
_Static_assert(sizeof(R2Plan)==2596,"R2 plan ABI");

#if R2_SPEC
#define R2_JOB A1S_Job
#define R2_SER r2s_serial
#define R2_RUN r2s_worker
#define R2_PROBE r2s_probe
#define R2_START r2s_start
#define R2_PUBLIC SAPI
#else
#define R2_JOB A1YoloJob
#define R2_SER r2y_serial
#define R2_RUN r2y_worker
#define R2_PROBE r2y_probe
#define R2_START r2y_start
#define R2_PUBLIC YAPI
#endif

/* Hardware-independent bit masks. Width and height are <= 32 in all checked views. */
static int r2_allowed(const R2_JOB*j){
    const u32*h=(const u32*)(j->model+8);
    const u32(*g)[16]=(const void*)(j->model+256);
#if R2_SPEC
    if(j->model!=packed)return 0;
    if(h[2]!=159 || h[17]!=16 || h[18]!=2 || h[15]!=158 || h[16]<1 || h[16]>6)return 0;
#else
    extern int v2_is_packed(const u8*);
    if(!v2_is_packed(j->model))return 0;
    if(h[2]!=156)return 0;
#endif
    for(int l=0;l<3;l++){
        int i=136+8*l;
        const u32*cls=g[i];
        if(h[9+l*2]!=i || h[10+l*2]!=i+3 || cls[3]>32 || cls[4]>32 ||
           !cls[3] || !cls[4] || cls[3]*cls[4]>640 || cls[5]!=(R2_SPEC?1:80))return 0;
        for(int k=1;k<=3;k++){
            const u32*d=g[i+k];
            if(d[0]!=1 || (k>1&&d[1]!=i+k-1) || d[3]!=cls[3] || d[4]!=cls[4] ||
                !d[5] || d[5]>64 || (d[5]&15) || !d[6] || (d[6]&7) || d[6]>256 ||
                d[8]!=1 || d[9]!=(k!=3) || d[14]!=(k==3?1:3))return 0;
            const u32*a=g[d[1]];
            if(a[3]!=d[3]||a[4]!=d[4]||a[5]!=d[6])return 0;
        }
    }
    return 1;
}
R2_PUBLIC int R2_START(const R2_JOB*j,R2Plan*p,u32 relaxed){
    if(!j || !p || j->valid!=READY || relaxed>1)return -1;
    p->active=0;p->relaxed=relaxed;
    for(int i=0;i<3;i++)p->total[i][0]=p->total[i][1]=0;
    p->enabled=r2_allowed(j);
    return p->enabled;
}
static __attribute__((noinline)) void r2_scan(const R2_JOB*j,R2Plan*p,int level){
    const u32*h=(const u32*)(j->model+8);
    const u32*d=(const u32*)(j->model+256+64*(136+level*8));
    const i8*cls=j->arena+d[13];
    const u32*sig=(const u32*)(j->model+h[7]);
    int w=d[4],n=d[3]*w;
    u32 rows[34]={0},a=0,b=0;
#if R2_SPEC
    u32 limit=p->relaxed?keep_min(h[19]):h[19];
    for(int t=0;t<n;t++)if(sig[cls[t]+128]>=limit){
        p->peaks[a++]=t;rows[t/w+1]|=1u<<(t%w);
    }
#else
    /* Exact class mapping of a1y_locked. The maximum over each group can be
       tested by disjunction as the sigmoid lookup is non-decreasing. */
    const u8 ids[17]={14,0,15,16,17,18,19,20,21,22,23,4,2,3,5,7,6};
    const u8 clsid[17]={1,2,3,3,3,3,3,3,3,3,3,5,6,6,6,6,7};
    u32 limit[17];
    for(int i=0;i<17;i++){
        unsigned k=clsid[i];u32 x=h[14+k];
        limit[i]=!(j->class_mask&(1u<<k))?1001:p->relaxed?keep_min(x):x;
    }
    for(int t=0;t<n;t++)for(int i=0;i<17;i++)if(sig[cls[t*80+ids[i]]+128]>=limit[i]){
        p->peaks[a++]=t;rows[t/w+1]|=1u<<(t%w);break;
    }
#endif
    if(a){
        u32 mask=0xffffffffu>>(32-w);
        for(int y=0;y<(int)d[3];y++){
            u32 m=rows[y]|rows[y+1]|rows[y+2];m=(m|(m>>1)|(m<<1))&mask;
            while(m){p->halo[b++]=y*w+__builtin_ctz(m);m&=m-1;}
        }
    }
    p->total[level][0]=a;p->total[level][1]=b;p->active+=a;
}
#if R2_SPEC
void r2_values(const u8*model,i8*arena,const u32*d,const uint16_t*pos,int n,int tid,int nthreads){
    const i8*src=arena+((const u32*)(model+256))[d[1]*16+13];
    const i8*wt=(const i8*)model+d[10],*lut=(const i8*)model+d[15];
    const int*b=(const int*)(model+d[11]),*m=(const int*)(model+d[12]);
    int hh=d[3],w=d[4],oc=d[5],ic=d[6],k=d[14];
    i8*dst=arena+d[13];
#ifdef __aarch64__
    static const i8 pad[256]={0};
    int g=oc/16,tiles=(n+5)/6*g;
    for(int i=tiles*tid/nthreads;i<tiles*(tid+1)/nthreads;i++){
        int p=(i/g)*6,channel=i%g*16,count=min2(6,n-p);
        int y[6],x[6];const i8*ptr[6];
        Row z[6]={0};
        const i8*q=wt+channel*ic*k*k;
        if(k==1){
#pragma clang loop unroll(full)
            for(int t=0;t<6;t++)ptr[t]=src+ic*pos[p+(t<count?t:0)];
            six_dot(z,ptr,q,ic);
        }else{
#pragma clang loop unroll(full)
            for(int t=0;t<6;t++){
                int a=pos[p+(t<count?t:0)];y[t]=a/w;x[t]=a%w;
            }
            for(int r=-1;r<=1;r++)for(int c=-1;c<=1;c++){
#pragma clang loop unroll(full)
                for(int t=0;t<6;t++)ptr[t]=tap(src,y[t]+r,x[t]+c,hh,w,ic,pad);
                six_dot(z,ptr,q,ic);q+=16*ic;
            }
        }
        for(int t=0;t<count;t++)emit16(z[t],b+channel,m+channel,dst+pos[p+t]*oc+channel,lut,d[9]);
    }
#else
    int tiles=(n+3)/4;
    for(int i=tiles*tid/nthreads;i<tiles*(tid+1)/nthreads;i++){
        int start=i*4,count=min2(4,n-start);
        i8 tmp[4*64],patch[4][256*9];const i8*x[4];
        for(int t=0;t<count;t++){
            int a=pos[start+t];
            if(k==1)x[t]=src+a*ic;
            else{
                int y=a/w,col=a%w,nn=0;
                for(int r=y-1;r<=y+1;r++)for(int c=col-1;c<=col+1;c++){
                    if(r<0||c<0||r>=hh||c>=w){for(int l=0;l<ic;l++)patch[t][nn++]=0;}
                    else{const i8*v=src+(r*w+c)*ic;for(int l=0;l<ic;l++)patch[t][nn++]=v[l];}
                }
                x[t]=patch[t];
            }
        }
        for(int t=count;t<4;t++)x[t]=x[0];
        tile(x,wt,ic*k*k,count,tmp,oc,b,m,0);
        for(int t=0;t<count;t++){
            i8*to=dst+pos[start+t]*oc;
            for(int l=0;l<oc;l++)to[l]=d[9]?lut[tmp[t*oc+l]+128]:tmp[t*oc+l];
        }
    }
#endif
}
#else
extern void r2_values(const u8*,i8*,const u32*,const uint16_t*,int,int,int);
#endif
R2_PUBLIC void R2_PROBE(const R2_JOB*j,R2Plan*p,int i,int tid,int n){
    if(p->enabled && i>=137){
        if(i>=156){
            if(!p->active)return;
        }else{
            int t=i-137,which=t&7,l=t>>3;
            if(which<3){
                if(!which)r2_scan(j,p,l);
                const u32*d=(const u32*)(j->model+256+64*i);
                unsigned size=p->total[l][!which];
                if(!size)return;
                /* Dense fallback cannot read missing neighbours. If the second
                   convolution is dense, the first must have been dense too. */
                if(size*4<3*d[3]*d[4]){
                    r2_values(j->model,j->arena,d,which?p->peaks:p->halo,size,tid,n);
                    return;
                }
            }
        }
    }
    layer(j,i,tid,n);
}
R2_PUBLIC int R2_SER(R2_JOB*j,R2Plan*p,unsigned warm){
    int ok=R2_START(j,p,warm);if(ok<0)return ok;
    for(unsigned i=0;i<YN;i++)R2_PROBE(j,p,i,0,1);
    for(int k=0;k<3;k++)__atomic_store_n(j->done+k,YN,__ATOMIC_RELEASE);
    return ok;
}
R2_PUBLIC int R2_RUN(R2_JOB*j,R2Plan*p,unsigned tid,unsigned warm){
    if(tid>=3)return -1;
    int ok=R2_START(j,p,warm);if(ok<0)return ok;
    for(unsigned i=0;i<YN;i++){
        R2_PROBE(j,p,i,tid,3);
        __atomic_store_n(&j->done[tid],i+1,__ATOMIC_RELEASE);
        for(int k=0;k<3;k++)while(__atomic_load_n(j->done+k,__ATOMIC_ACQUIRE)<i+1){
#ifdef __aarch64__
            __asm__ volatile("yield");
#else
            __asm__ volatile("pause");
#endif
        }
    }
    return ok;
}

