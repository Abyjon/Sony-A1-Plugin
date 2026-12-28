/* One private layout per inference owner. Never exposed to a model loader.
 * Upgraded to Codex round2 revNearest packing (rev_pack16 + NEON copy_span +
 * separate 45,776 B local_storage for Stage-2 L0 96x96 refiners). */
#ifdef __aarch64__
#include "revpack.h"
#endif
#include "known.h"

static u8 packed[2706768] __attribute__((aligned(64)));
static int packed_index=-1;
static u32 packed_large;
extern u32 next_job_large;

static u8 local_storage[45776] __attribute__((aligned(64)));
static u8 local_sha[32];
static int local_valid=0;

static inline void copy_span(u8*dst,const u8*src,u32 n){
#ifdef __aarch64__
    while(n>=64u){
        vst1q_u8_x4(dst,vld1q_u8_x4(src));
        dst+=64;src+=64;n-=64;
    }
    while(n>=16u){
        vst1q_u8(dst,vld1q_u8(src));
        dst+=16;src+=16;n-=16;
    }
#endif
    while(n--)*dst++=*src++;
}

static int equal32(const u8*a,const u8*b){
    u32 x=0;for(int k=0;k<32;k++) x|=a[k]^b[k];return !x;
}

static int has_neg128(const u8*p,u32 n){
    for(u32 i=0;i<n;i++)if(p[i]==0x80u)return 1;
    return 0;
}

/* Call only after successful a1s_check/a1y_check, by the sole producer before its 3T fan-out. */
__attribute__((noinline,used)) const u8 *next_layout(const u8*m,u32 large){
#ifdef __aarch64__
    const A1S_Header*h=(const A1S_Header*)m;
    if(!m || h->bytes>sizeof packed || h->width!=192 || h->height!=128)return m;
    unsigned i=0;
    for(;i<sizeof known/sizeof known[0];i++)if(equal32(h->sha256,known[i].src))break;
    if(i==sizeof known/sizeof known[0]||h->layers!=known[i].n)return m;
    extern u32 next_job_rt;
    if(i>=6)large=i<13 && !next_job_rt?2:0;
    if(packed_index!=(int)i){
        packed_index=-1;
        u32 pos=0;
        for(u32 l=0;l<h->layers;l++){
            const u32*d=((const u32*)(m+256))+l*16;
            if(d[0]!=1||d[5]%16||!d[6]||d[6]%8||(d[14]!=1&&d[6]>256))continue;
            u32 n=d[6]*d[14]*d[14];
            if(!n||d[10]<pos||d[10]>=h->bytes||d[5]>(h->bytes-d[10])/n)return m;
            copy_span(packed+pos,m+pos,d[10]-pos);
            pos=d[10]+d[5]*n;
            for(u32 o=d[10];o<pos;o+=16*n)
                rev_pack16(packed+o,m+o,n);
        }
        copy_span(packed+pos,m+pos,h->bytes-pos);
        packed_index=i;
        packed_large=0;
    }
    if(packed_large!=large){
        copy_span(packed,m,256+64*h->layers);
        if(large){
            A1S_Header*v=(void*)packed;
            v->arena=known[i].arena;v->macs=known[i].mac;v->width=large==2?160:256;v->height=large==2?96:160;
            for(u32 l=0;l<h->layers;l++){
                u32*d=((u32*)(packed+256))+l*16;
                u32 s=known[i].layout;
                d[3]=spatial[s][l].h;d[4]=spatial[s][l].w;d[13]=spatial[s][l].pos;
            }
        }
        packed_large=large;
    }
    return packed;
#else
    (void)large;
    return m;
#endif
}

/* Separate bounded local cache for Stage-2 L0 96x96 refiners (45,776 B).
 * Never evicts Stage-1 packed[]; fail-closed to unmodified m on any mismatch or -128 weight. */
__attribute__((noinline,used)) const u8 *r2_bind_local(const u8*m){
#ifdef __aarch64__
    if(!m)return m;
    const A1S_Header*h=(const A1S_Header*)m;
    if(h->bytes!=sizeof local_storage||h->layers!=14||h->assignment||
       h->width!=96||h->height!=96||!h->class_id||h->class_id>6)return m;
    if(local_valid && equal32(h->sha256,local_sha))return local_storage;
    local_valid=0;
    u32 pos=0;
    for(u32 l=0;l<14;l++){
        const u32*d=((const u32*)(m+256))+l*16;
        if(d[0]!=1||d[5]%16||!d[6]||d[6]%8||(d[14]!=1&&d[6]>256))continue;
        u32 n=d[6]*d[14]*d[14];
        if(!n||d[10]<pos||d[10]>=h->bytes||d[5]>(h->bytes-d[10])/n)return m;
        if(has_neg128(m+d[10],d[5]*n))return m;
        copy_span(local_storage+pos,m+pos,d[10]-pos);
        pos=d[10]+d[5]*n;
        for(u32 o=d[10];o<pos;o+=16*n)
            rev_pack16(local_storage+o,m+o,n);
    }
    copy_span(local_storage+pos,m+pos,h->bytes-pos);
    for(int k=0;k<32;k++)local_sha[k]=h->sha256[k];
    local_valid=1;
    return local_storage;
#else
    return m;
#endif
}

int v2_is_packed(const u8*m){
    return (m==packed)?1:0;
}
