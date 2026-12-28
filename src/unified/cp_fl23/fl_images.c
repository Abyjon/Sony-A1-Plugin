/* ILCE-1 4.00. Reuse the stock descriptors, advancing each payload offset
 * by exactly 56 new descriptors. Both complete results are checksum-pinned. */
#include "fl_ap.h"
#include "art903.inc"
typedef FlU U;
enum { TOP=7044, END=64324, EXTRA=56*20 };
size_t fl_image_size(void){return check[0][1];}
static __attribute__((noinline)) int compose(uint8_t *d,const uint8_t *s,U mode){
    U n=check[mode][0],limit=check[mode][1];
    for(U k=0;k<END;k++)d[k]=s[k];
    U p=TOP;
    while(p+20<=END){
        U *entry=(U *)(void *)(d+p);
        U span=entry[1]&0x08000000u ? 40 : 20;
        if(p+span>END)return 0;
        entry[span/4-1]+=EXTRA;
        p+=span;
    }
    if(p!=END)return 0;
    for(U k=END;k<n;k++)d[k+EXTRA]=s[k];
    U end=n+EXTRA;
    for(U j=0;j<56;j++,p+=20){
        U idx=j+(mode && j>=28 ? 28 : 0),size=off[idx+1]-off[idx];
        if(size>limit-end)return 0;
        uint16_t *key=(uint16_t *)(void *)(d+16+2*(36+j));
        if(*key!=65535)return 0;
        *key=(uint16_t)((p-TOP)/4);
        U *entry=(U *)(void *)(d+p);
        entry[0]=0x1a004024+j;
        entry[1]=0xc0000000u;
        entry[2]=j<28 ? (30u<<16)+58 : (35u<<16)+70;
        entry[3]=size;
        entry[4]=end-p-4;
        for(U k=0;k<size;k++)d[end++]=data[off[idx]+k];
        while(end&3)d[end++]=0;
    }
    return end==limit;
}
/* The adapter seals both arenas for the life of the resident. When retrying
 * a rolled-back publication only accept an exact, verified, immutable copy. */
static const void *sealed[2];
void fl_image_sealed(const void *ptr,int mode){sealed[mode]=ptr;}
int fl_images(void *dst,size_t cap,const void *stock,size_t n){
    U mode=n==check[1][0];
    size_t bytes=check[mode][1];
    uintptr_t a=(uintptr_t)dst,b=(uintptr_t)stock;
    if(!a||!b||n!=check[mode][0]||cap<bytes||(a&3)||
       (a>=b ? a-b<n : b-a<bytes) || fl_crc(stock,n)!=check[mode][2])return 0;
    if(sealed[mode]!=dst && !compose(dst,stock,mode))return 0;
    return fl_crc(dst,bytes)==check[mode][3];
}
