/* Only SysSound.bin in the 4.00 P8 template. Use the existing, serialized
   sound transfer channel. No destination, offset or size from the card. */
#include "anchors917.h"
static u64 click_bank_hash;
static u8 click_before[0xb680];
extern u32 a1_busy_why;
extern int click_quiet(void);
static const struct {u32 start,length;} click_clip[]={
    {0,0x1800},{0x5840,0x36c0},{0x99c0,0x1cc0}
};
static int click_fetch(void){
    if(g_dma(0,A1_AUDIO_ORIGIN,g_dmm_phys,A1_AUDIO_SIZE))return 0;
    __asm__ volatile("dsb sy":::"memory");
    return 1;
}
/* The vendor transfer ABI orders source before destination in both directions. */
static int click_send(u32 i){
    u32 a=click_clip[i].start;
    __asm__ volatile("dsb sy":::"memory");
    return !g_dma(1,g_dmm_phys+a,A1_AUDIO_ORIGIN+a,click_clip[i].length);
}
__attribute__((noinline,used)) u32 click_bank_change(u64 location,int custom,const u8 *pcm,u8 *backup,u32 *have,u32 *active){
    if(location!=A1_AUDIO_ORIGIN || !pcm || !backup || !have || !active)return 15;
    if(__atomic_test_and_set(&g_bus_lock,__ATOMIC_ACQUIRE)){a1_busy_why=1;return 16;}
    u32 rc=16,count=0;
    a1_busy_why=(!g_mapped || !g_dma)?2:g_dmm_sz<A1_AUDIO_SIZE?3:
       (!g_dmm_phys || (g_dmm_phys&63u))?4:!click_quiet()?5:0;
    if(a1_busy_why)goto done;
    if(ubus_fnv1a_64((const u8*)g_dma,568)!=A1_AUDIO_LIB_HASH){rc=17;goto done;}
    u8 *tmp=(u8*)g_mapped;
    if(!click_fetch()){rc=18;goto done;}
    u64 before=ubus_fnv1a_64(tmp,A1_AUDIO_SIZE);
    if(before==A1_AUDIO_BANK_HASH){
        for(u32 i=0,j=0;i<3;i++){
            memcpy(backup+j,tmp+click_clip[i].start,click_clip[i].length);
            j+=click_clip[i].length;
        }
        *have=1;*active=0;
    }else if(!*active || !*have || !click_bank_hash || before!=click_bank_hash){rc=19;goto done;}
    if(ubus_fnv1a_64(backup,0x6b80)!=A1_RESOURCE_HASH){rc=20;goto done;}
    memcpy(click_before,tmp,sizeof click_before);
    for(u32 i=0,j=0;i<3;i++){
        memcpy(tmp+click_clip[i].start,(custom?pcm:backup)+j,click_clip[i].length);
        j+=click_clip[i].length;
    }
    u64 want=ubus_fnv1a_64(tmp,A1_AUDIO_SIZE);
    if(!custom && want!=A1_AUDIO_BANK_HASH){rc=20;goto done;}
    if(before!=want){
        for(u32 i=0;i<3;i++){
            if(!click_quiet()){rc=21;goto restore;}
            count=i+1;
            if(!click_send(i)){rc=22;goto restore;}
        }
        if(!click_fetch() || ubus_fnv1a_64(tmp,A1_AUDIO_SIZE)!=want){rc=23;goto restore;}
    }
    *active=!!custom;click_bank_hash=custom?want:0;rc=0;
    goto done;
restore:
    /* Put back only the clips for which a transfer was attempted.
       An unverified rollback is terminal for this session. */
    if(count){
        memcpy(tmp,click_before,sizeof click_before);
        while(count)if(!click_send(--count))rc=24;
        if(!click_fetch() || ubus_fnv1a_64(tmp,A1_AUDIO_SIZE)!=before)rc=24;
    }
done:
    bus_unlock();return rc;
}
