/* Cortex-A35 kernel and SHA routines adapted locally from Track B-v5. */
#include "fast.h"
typedef uint8_t u8;
typedef int8_t i8;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;
#include "fast_schemas.h"
/* SHA-256. Digest slot bytes 96..127 are canonical zeros. */
static const u32 K[]={
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static u32 rr(u32 x,u32 n){return (x>>n)|(x<<(32-n));}
static int sha_ok(const u8 *m,u32 FILESIZE,const u8 *expected,int package){
    u32 z[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const u32 end=(FILESIZE+72)&~63u;
    for(u32 o=0;o<end;o+=64){
        u32 w[64];
        for(u32 i=0;i<16;i++){
            u32 v=0;
            for(u32 k=0;k<4;k++){
                u32 j=o+i*4+k;
                u32 b=j<FILESIZE?((package && j>=96 && j<128)?0:m[j]):(j==FILESIZE?128:0);
                v=v*256+b;
            }
            w[i]=v;
        }
        if(o+64==end)w[15]=FILESIZE*8;
        for(u32 i=16;i<64;i++){
            u32 x=w[i-15],y=w[i-2];
            w[i]=w[i-16]+(rr(x,7)^rr(x,18)^(x>>3))+w[i-7]+(rr(y,17)^rr(y,19)^(y>>10));
        }
        u32 a=z[0],b=z[1],c=z[2],d=z[3],e=z[4],f=z[5],g=z[6],h=z[7];
        for(u32 i=0;i<64;i++){
            u32 t=h+(rr(e,6)^rr(e,11)^rr(e,25))+((e&f)^(~e&g))+K[i]+w[i];
            u32 u=(rr(a,2)^rr(a,13)^rr(a,22))+((a&b)^(b&c)^(c&a));
            h=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;
        }
        z[0]+=a;z[1]+=b;z[2]+=c;z[3]+=d;z[4]+=e;z[5]+=f;z[6]+=g;z[7]+=h;
    }
    for(u32 i=0;i<32;i++)if(expected[i]!=(u8)(z[i/4]>>(24-i%4*8)))return 0;
    return 1;
}
FAPI int a1f_check(const u8 *m,u32 bytes){
    if(!m||((u64)m&3)||bytes<256||bytes>A1F_MODEL_CAP)return -1;
    const u32 *u=(const u32*)m;
    const A1F_Header *h=(const A1F_Header*)m;
    if(u[0]!=0x41463141||u[1]!=0x00375453||h->version!=7||h->bytes!=bytes)return -2;
    if(!h->layers||h->layers>200||bytes<256+h->layers*64)return -3;
    if(!sha_ok(m,bytes,h->sha256,1))return -4;
    if(h->class_id>6 || h->stage!=(h->arch>=4?2:1))return -5;
    for(int k=0;k<6;k++)if(!h->cut[k]||h->cut[k]>1000)return -6;
    for(int j=21;j<24;j++)if(!u[j]||u[j]>1000)return -7;
    for(int j=32;j<64;j++)if(u[j])return -8;
    int matched=0;
    for(u32 k=0;k<sizeof(approved)/sizeof(approved[0]);k++){
        int ok=1;
        for(int j=0;j<9;j++)if(u[2+j]!=approved[k].fields[j])ok=0;
        if(ok && h->arch==approved[k].fields[9]&&h->point==h->layers-1 && sha_ok(m+256,h->layers*64,approved[k].hash,0))matched=1;
    }
    if(!matched)return -9;
    const u32 *table=u+h->sigmoid/4;
    if(table[384]!=256u)return -10;
    for(u32 k=0;k<256;k++){
        if(table[k]>1000||table[k+256]>65536)return -10;
        if(k&&(table[k]<table[k-1]||table[k+256]<table[k+255]))return -10;
    }
    for(u32 i=0;i<h->layers;i++){
        const u32 *d=u+64+16*i;
        if(d[0]==1||d[0]==2){
            for(u32 k=0;k<d[5];k++){
                int b=((const int*)(m+d[11]))[k];u32 mul=u[d[12]/4+k];
                if(b<-(1<<29)||b>=(1<<29)||!mul||mul>=(1u<<29))return -11;
                /* Guard NEON round-to-i32 before saturating narrows. */
                u64 bound=(u64)(b<0?-b:b)+128u*127u*d[14]*d[14]*(d[0]==2?1:d[6]);
                if(bound*mul+8388608ull>=((u64)1<<55))return -12;
            }
            for(u32 k=d[10];k<d[11];k++)if(m[k]==128)return -13;
        }
        if(d[0]==4||d[0]==5||d[0]==8)for(int k=0;k<(d[0]==8?1:2);k++){
            u32 a=u[d[12]/4+k];
            if(!a||a>=(1u<<27))return -14;
        }
    }
    return 0;
}
