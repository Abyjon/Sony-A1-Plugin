#include "engine_v2.h"
#include "schema_v2.h"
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
static int sha_ok(const u8 *m,u32 FILESIZE){
    u32 z[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const u32 end=(FILESIZE+72)&~63u;
    for(u32 o=0;o<end;o+=64){
        u32 w[64];
        for(u32 i=0;i<16;i++){
            u32 v=0;
            for(u32 k=0;k<4;k++){
                u32 j=o+i*4+k;
                u32 b=j<FILESIZE?((j>=96 && j<128)?0:m[j]):(j==FILESIZE?128:0);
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
    for(u32 i=0;i<32;i++)if(m[96+i]!=(u8)(z[i/4]>>(24-i%4*8)))return 0;
    return 1;
}
API int a1v2_check(const u8 *m,u32 bytes){
    if(!m||((u64)m&3)||bytes<384||bytes>1572864)return -1;
    const u32 *u=(const u32*)m;
    if(u[0]!=0x4f4d3141||u[1]!=0x3244||u[4]!=bytes||!u[16]||u[16]>(u[15]==1?7u:3u))return -2;
    const u32 *header=u[15]==1?header1:header2;
    const u32 (*g)[20]=u[15]==1?graph1:graph2;
    for(int k=0;k<14;k++)if(u[2+k]!=header[k])return -3;
    if(!sha_ok(m,bytes))return -4;
    for(int k=17;k<24;k++)if(u[k])return -5;
    for(int i=0;i<2;i++){
        const A1Slot *r=(const A1Slot*)(m+128+32*i);
        if((u32)r->class_id!=u[16]||r->part_id!=(u[15]==1?i+1:(i?1:3))||
           r->channel!=i||r->on!=1||r->cut< -127||r->cut>128||
           r->width!=2+i*2||r->height!=3+i*2||r->score_scale!=8)return -6;
    }
    for(int i=48;i<96;i++)if(u[i])return -7;
    for(u32 i=0;i<u[5];i++){
        const u32 *d=u+96+20*i;
        for(int t=0;t<20;t++)if(d[t]!=g[i][t])return -8;
        if(d[0]==1||d[0]==2){
            for(u32 j=0;j<d[6];j++){
                int v=((const int*)(m+d[11]))[j];
                if(v< -(1<<29)||v>(1<<29)||u[d[12]/4+j]>(1<<30))return -9;
            }
            for(u32 j=d[10];j<d[11];j++)if(m[j]==128)return -10;
            for(u32 j=0;j<(i==1?16384u:1024u);j++)if(m[d[13]+j]==128)return -11;
        }
    }
    for(u32 j=0;j<768;j++)if(m[g[0][13]+j]==128)return -12;
    const u32 *p=u+u[11]/4;
    if(p[0]!=65536)return -13;
    for(u32 j=1;j<256;j++)if(p[j]>p[j-1])return -14;
    return 0;
}
