/* ILCE-1 4.00 appFw ELF RVAs. Independent long-clip implementation.
   Interface reference: Dragoonegg/Sony-A1-Shutter-Sound docs/A1-Sound-API.md.
   The stock SysSound allocation is never extended. No host-supplied pointers. */
typedef struct {u32 type,handle;u64 address;u32 size,pad,status,last;} WaveBuf;
typedef struct {u32 enable,id;u64 base,bytes;u32 priority,format,repeat,loop,first,reserved;} WaveRow;
_Static_assert(sizeof(WaveBuf)==32 && sizeof(WaveRow)==48,"sound ABI");
static WaveBuf wave_live,wave_drive;
static u32 wave_size;
/* Keep at most one replaced pair alive through the end of its sound.
   The previous generation must never be released after a CP cold boot. */
static WaveBuf wave_old,wave_old_drive;
static u64 wave_retire_at,wave_pin_to,wave_play_to,wave_idle_at;
static u32 tail_bound;
static void tail_reset(void);
/* A cold CP reinstall invalidates every remote registration and handle.
   Do not deregister or free an ID from the previous CP generation. */
__attribute__((noinline,used)) static void wave_cold_reset(void){
    tail_bound=0;tail_reset();
    wave_old=(WaveBuf){0};wave_old_drive=(WaveBuf){0};
    wave_retire_at=wave_pin_to=wave_play_to=wave_idle_at=0;
    if(wave_size){
        wave_live=(WaveBuf){0};wave_drive=(WaveBuf){0};wave_size=0;
        a1_click_set=a1_audio_cp=0;
        a1_event(57,6,0,0);
    }
}
static void wave_api(u32 rva,void *arg,void *res){
    ((void(*)(void*,void*))(g_env.appfw_base+rva))(arg,res);
}
static int wave_identity(void){
    static const u32 r[]={0x2ea85e0,0x2ea86e0,0x2ea0c60,0x2e9d840};
    static const u64 h[]={0x40dbb7aa615a7e40ull,0xe45ca88a087c00faull,0xbaf4e7431d6a73dbull,0x8318b767c810f877ull};
    for(u32 i=0;i<4;i++)if(fnv1a_64((const u8*)(g_env.appfw_base+r[i]),64)!=h[i])return 0;
    return 1;
}
static void wave_drop(WaveBuf *v){
    if(v->address){
        u32 status=~0u;
        wave_api(0x2ea86e0,&v->handle,&status);
        if(status)a1_event(57,2,status,0);
        v->address=0;
    }
}
static int wave_new(WaveBuf *v,u32 remote,u32 bytes){
    u32 req[]={0x70817,remote};
    v->status=v->handle=~0u;
    wave_api(0x2ea85e0,req,v);
    if(v->status || v->handle==~0u){
        a1_event(57,remote,v->status,v->size);v->address=0;return 0;
    }
    u64 low=remote?0x800000000ull:0x400000000ull;
    if(v->size<bytes || (v->address&31) || v->address<low || v->address>low+0x100000000ull-bytes){
        a1_event(57,remote,~0u,v->size);
        u32 status=~0u;
        wave_api(0x2ea86e0,&v->handle,&status);v->address=0;return 0;
    }
    return 1;
}
__attribute__((noinline,used)) static int wave_fill(u64 addr,u32 bytes,const u8 *pcm){
    u64 lead=addr&4095,len=(lead+bytes+4095)&~4095ull;
    i64 fd=sc6(SYS_openat,AT_FDCWD,(i64)"/dev/mem",A64_O_RDWR_SYNC,0,0,0);
    if(fd<0)return 0;
    i64 m=sc6(SYS_mmap,0,len,PROT_READ|PROT_WRITE,1,fd,addr-lead);
    sc6(SYS_close,fd,0,0,0,0,0);
    if(m<=0 || (m&4095))return 0;
    memcpy((void*)(m+lead),pcm,bytes);
    __asm__ volatile("dsb sy":::"memory");
    int ok=fnv1a_64((const u8*)(m+lead),bytes)==fnv1a_64(pcm,bytes);
    return sc6(SYS_munmap,m,len,0,0,0,0)==0 && ok;
}
static u32 wave_stage(WaveBuf *dest,u32 bytes,const u8 *pcm){
    WaveBuf local={0};
    if(!wave_new(&local,0,bytes))return 26;
    u32 rc=27;
    if(wave_fill(local.address,bytes,pcm) && wave_new(dest,1,bytes)){
        u32 params[]={local.handle,0,dest->handle,0,bytes},status=~0u;
        wave_api(0x2ea0c60,params,&status);
        if(status)a1_event(57,3,status,bytes);
        rc=status?28:0;
    }
    wave_drop(&local);return rc;
}
/* Restore stock using the verified original bank, including loop descriptors.
   KA/SHA share a continuous PCM timeline. Keep stock burst loop boundaries. */
static int wave_row(u32 j,u64 addr,u32 bytes,u64 drive){
    static const u32 ids[]={1,2,3,7,8,9,11,12};
    const struct A1Sound *s=&a1_sounds[j];
    u32 off=bytes?(j==1?256u:0u):s->offset;
    u32 n=bytes?(j==0?256u:bytes-off):s->blocks*32u;
    if(bytes && j>=3){
        /* Packed in the same order as the five factory drive clips. */
        addr=drive;off=0;n=32u*s->blocks;
        for(u32 k=3;k<j;k++)off+=32u*a1_sounds[k].blocks;
        if(!addr || off+n>A1_BURST_BYTES)return 0;
    }
    WaveRow row={1,ids[j],addr+off,n,6,0,!!s->span,s->loop*32u,(s->span+s->loop)*32u,0};
    u32 status=~0u;
    wave_api(0x2e9d840,&row,&status);
    if(status==131){
        WaveRow remove={0};remove.id=ids[j];
        wave_api(0x2e9d840,&remove,&status);
        if(!status){status=~0u;wave_api(0x2e9d840,&row,&status);}
    }
    if(status)a1_event(57,4,status,ids[j]);
    return !status;
}
static u32 wave_switch(u32 bytes){
    if(!wave_identity())return 25;
    if(wave_pin_to && wave_retire_at)return 29;
    WaveBuf next={0},drive={0};
    if(bytes){
        u32 rc=wave_stage(&next,bytes,a1_extended);
        if(!rc && (!click_quiet() || a1_menu_pending()))rc=29;
        if(!rc)rc=wave_stage(&drive,A1_BURST_BYTES,a1_custom+A1_BURST_BASE);
        if(rc){wave_drop(&drive);wave_drop(&next);return rc;}
    }
    u32 changed=0;
    while(changed<8 && click_quiet() && !a1_menu_pending()){
        u32 j=changed++;
        if(!wave_row(j,bytes?next.address:A1_AUDIO_ORIGIN,bytes,drive.address))break;
        if(changed==8){
            if(wave_size && wave_pin_to){
                wave_old=wave_live;wave_old_drive=wave_drive;
                wave_retire_at=wave_pin_to;
                a1_event(57,7,0,wave_size);
            }else{
                wave_drop(&wave_live);wave_drop(&wave_drive);
            }
            wave_idle_at=wave_play_to=0;
            wave_live=next;wave_drive=drive;wave_size=bytes;
            if(bytes)a1_event(58,bytes,A1_BURST_BYTES,A1_ATTACK);
            a1_click_set=a1_audio_cp=!!bytes;
            a1_event(57,5,0,bytes);
            return 0;
        }
    }
    /* The last attempted row may have been disabled prior to failure. */
    int safe=1;
    while(changed)if(!wave_row(--changed,wave_size?wave_live.address:A1_AUDIO_ORIGIN,wave_size,wave_drive.address))safe=0;
    if(!safe){a1_audio_failed=1;return 24;} /* keep potentially referenced buffers */
    wave_drop(&drive);wave_drop(&next);return 29;
}
