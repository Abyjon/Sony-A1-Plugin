/* Stock PIN segments in SysSound.bin. Movement of PCM bytes only, never file/descriptor writes. */
enum { A1_FRAMES=31*1600, A1_WAVE_CAP=131073, A1_TOTAL=0x1800+(0x8f00-0x5840)+(0xb680-0x99c0) };
static const struct A1Sound {u16 offset,blocks,loop,span;} a1_sounds[]={
    {0,8,0,0},{0x100,92,0,0},{0xc80,92,0,0},{0x5840,90,0,0},
    {0x6380,174,39,18},{0x7940,174,39,18},{0x99c0,124,28,12},{0xa940,106,24,10}
};
static u8 a1_wave[A1_WAVE_CAP],a1_stock[A1_TOTAL],a1_custom[A1_TOTAL],a1_check[A1_TOTAL];
static u64 a1_custom_hash;
static u8 a1_extended[1600*32];
static u32 a1_extended_bytes,tail_start,tail_frames;
static u32 a1_click_set, a1_have_stock, a1_audio_failed, a1_audio_cp;
u32 a1_busy_why;
extern u32 a1_file_info;
static u32 a1_reuse_wave,a1_wave_ok;
extern u32 click_bank_change(u64,int,const u8 *,u8 *,u32 *,u32 *);
int click_quiet(void){
    return g_card_mode && !g_test_mode && g_state==ST_IDLE && !g_cp_fault_latched &&
       !a1_timer_live && !g_pc_sent && !g_r_pc_active && is_stock_capture_idle() &&
       !rd_prop_u32(PROP_POWER_OFF_RVA) && !rd_prop_u32(PROP_SUSPENDING_RVA) &&
       !rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,0) && !rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,1);
}
static int a1_eq4(const u8 *p,const char *key){
    return p[0]==key[0] && p[1]==key[1] && p[2]==key[2] && p[3]==key[3];
}
/* 24 kHz PCM. Encode an independent no-predictor block with signed mantissas. */
static void a1_encode_block(u8 *out,const u8 *pcm,u32 n,u32 start,u32 end){
    i32 val[31];u32 peak=0,shift=0;
    for(u32 j=0;j<31;j++){
        u32 i=start+j;
        i32 x=i<n && i<end?(short)load_le16(pcm+i*2):0;
        if(x>12000)x=12000;
        if(x< -12000)x=-12000;
        if(i<end && end-i<31)x=x*(i32)(end-i)/31;
        val[j]=x;
        u32 mag=x<0?-x:x;
        if(mag>peak)peak=mag;
    }
    while(shift<7 && peak>(127u<<shift))++shift;
    *out++=(u8)shift;
    for(u32 j=0;j<31;j++){
        i32 x=val[j],v=((x<0?-x:x)+((1<<shift)/2))>>shift;
        out[j]=(u8)(x<0?-v:v);
    }
}
/* Independent PCM for the five continuous-drive entries. The stock
   first packet is followed by three contLength packets, not by
   repetitions of the difference between contFirstLength and contLength. */
enum { A1_BURST_BASE=0x1800, A1_BURST_BYTES=A1_TOTAL-A1_BURST_BASE, A1_ATTACK=24*31 };
static u32 a1_burst_pack(const u8 *pcm,u32 frames){
    u32 start=0,scan=frames<2880?frames:2880;
    for(u32 i=0;i<scan;i++){
        i32 v=(short)load_le16(pcm+i*2);
        if(v>128 || v< -128){start=i>12?i-12:0;break;}
    }
    tail_start=start;tail_frames=frames;
    u32 n=frames-start;
    if(n>A1_ATTACK)n=A1_ATTACK;
    u8 *out=a1_custom+A1_BURST_BASE;
    for(u32 i=0;i<24;i++)a1_encode_block(out+32*i,pcm+2*start,n,i*31,n);
    u32 pos=0;
    for(u32 j=3;j<8;j++){
        const struct A1Sound *s=a1_sounds+j;
        u32 first=s->loop?s->loop+s->span:s->blocks;
        if(first<24 || (s->loop && s->loop<24) || first+3*s->loop!=s->blocks ||
           pos+32u*s->blocks>A1_BURST_BYTES)return 0;
        for(u32 part=0;part<(s->loop?4u:1u);part++){
            u32 count=part?s->loop:first;
            if(pos)memcpy(out+pos,out,24u*32);
            memset(out+pos+24u*32,0,(count-24)*32u);
            pos+=count*32u;
        }
    }
    return pos==A1_BURST_BYTES;
}
__attribute__((used,noinline)) static int a1_encode_wave(const u8 *p,u32 n){
    if(n<44 || n>=A1_WAVE_CAP || !a1_eq4(p,"RIFF") || !a1_eq4(p+8,"WAVE") || load_u32(p+4)!=n-8)return 0;
    u32 pos=12,fmt=0,frames=0;const u8 *data=0;
    while(n-pos>=8){
        const u8 *hdr=p+pos;
        u32 k=load_u32(hdr+4);pos+=8;
        if(k>n-pos || k+(k&1)>n-pos)return 0;
        if(a1_eq4(hdr,"fmt ")){
            const u8 *f=p+pos;
            if(fmt++ || k<16 || load_le16(f)!=1 || load_le16(f+2)!=1 || load_u32(f+4)!=24000 ||
               load_u32(f+8)!=48000 || load_le16(f+12)!=2 || load_le16(f+14)!=16)return 0;
        }else if(a1_eq4(hdr,"data")){
            if(data || (k&1) || !k || (k>>1)>A1_FRAMES)return 0;
            data=p+pos;frames=k>>1;
        }
        pos+=k+(k&1);
    }
    if(pos!=n || !fmt || !data)return 0;
    a1_extended_bytes=0;
    if(!a1_burst_pack(data,frames))return 0;
    if(frames>31*92){
        a1_extended_bytes=((frames+30)/31)*32;
        for(u32 i=0;i<a1_extended_bytes/32;i++)
            a1_encode_block(a1_extended+32*i,data,frames,i*31,frames);
        return 1;
    }
    /* Preserve the complete single-shot paths, including KA + SHA. */
    u32 at=0;
    for(u32 j=0;j<3;j++){
        const struct A1Sound *s=a1_sounds+j;
        for(u32 b=0;b<s->blocks;b++,at+=32)
            a1_encode_block(a1_custom+at,data,frames,(b+(j==1?8:0))*31,(j<2?100:s->blocks)*31u);
    }
    return at==A1_BURST_BASE;
}
static void a1_read_slices(const volatile u8 *p){
    u32 k=0;
    for(u32 j=0;j<8;j++){
        const struct A1Sound *s=a1_sounds+j;
        for(u32 i=0;i<s->blocks*32u;i++)a1_check[k++]=p[s->offset+i];
    }
}
static void a1_copy_slices(volatile u8 *p,const u8 *src){
    for(u32 j=0;j<8;j++){
        const struct A1Sound *s=a1_sounds+j;
        for(u32 i=0;i<s->blocks*32u;i++)p[s->offset+i]=*src++;
    }
    __asm__ volatile("dsb sy":::"memory");
}
__attribute__((used,noinline)) static u32 a1_sound_commit(volatile u8 *p,int custom){
    a1_read_slices(p);
    u64 before=fnv1a_64(a1_check,A1_TOTAL);
    if(before==A1_RESOURCE_HASH){
        memcpy(a1_stock,a1_check,A1_TOTAL);a1_have_stock=1;
    }else if(!a1_have_stock || before!=a1_custom_hash || fnv1a_64(a1_stock,A1_TOTAL)!=A1_RESOURCE_HASH)return 3;
    u64 want=custom?fnv1a_64(a1_custom,A1_TOTAL):A1_RESOURCE_HASH;
    if(before!=want){
        a1_copy_slices(p,custom?a1_custom:a1_stock);
        a1_read_slices(p);
        if(fnv1a_64(a1_check,A1_TOTAL)!=want){
            a1_copy_slices(p,a1_stock);a1_read_slices(p);
            if(fnv1a_64(a1_check,A1_TOTAL)!=A1_RESOURCE_HASH)return 5;
            a1_click_set=0;return 4;
        }
    }
    if(custom)a1_custom_hash=want;
    a1_click_set=!!custom;
    return 0;
}
#include "long_sound.inc"
#include "burst_tail.inc"
__attribute__((used,noinline)) static u32 a1_sound_update(u32 choice){
    u32 invalid=0;
    a1_busy_why=0;
    if(tail_until || !tail_detach())return 30;
    if(!a1_reuse_wave){a1_wave_ok=0;a1_file_info=0;}
    if(choice && !a1_reuse_wave){
        static const char *const files[]={"A1CLICK.WAV","A1CLICK2.WAV","A1CLICK3.WAV","A1CLICK4.WAV"};
        int n=choice<=4?a1_card_input(files[choice-1],a1_wave,sizeof a1_wave):-2;
        if(n<0 || !a1_encode_wave(a1_wave,(u32)n)){
            invalid=n==-1?1:10;choice=0;
            if(n>=0)a1_file_info|=8;
        }else a1_wave_ok=choice;
    }
    if(!choice && !a1_click_set)return invalid;
    u64 ab=g_env.appfw_base;
    if(fnv1a_64((const u8 *)(ab+0x2e9d780),64)!=A1_SOUND_HASH)return 2;
    u64 in=0,out[2]={~0ull,0};
    ((void(*)(void*,void*))(ab+0x2e9d780))(&in,out);
    u64 phys=out[1],lead=phys&4095u;
    if((u32)out[0]){a1_event(28,(u32)out[0],0,0);return 11;}
    if(!phys)return 12;
    if(a1_audio_failed)return 24;
    if(a1_click_set && a1_audio_cp!=(u32)(phys==A1_AUDIO_ORIGIN))return 15;
    u32 extended=choice?a1_extended_bytes:0;
    if(extended && phys!=A1_AUDIO_ORIGIN)return 15;
    if(phys==A1_AUDIO_ORIGIN){
        if(wave_size){
            u32 status=wave_switch(extended);
            if(status || extended || !choice)return status?status:invalid;
        }
        u32 own=0,rc=16;
        if(click_quiet()){
            if(ubus_dma_is_ready() || (own=(u32)cp_dma_setup())!=0u)
                rc=click_bank_change(phys,extended?0:choice,a1_custom,a1_stock,&a1_have_stock,&a1_click_set);
            else a1_busy_why=7;
            if(own && !uai_needs_dma_bus() && !a1_armed)cp_dma_teardown();
        }else a1_busy_why=6;
        if(!rc && extended){
            a1_audio_cp=0;
            return wave_switch(extended);
        }
        if(!rc)a1_audio_cp=!!choice;
        if(rc==24)a1_audio_failed=1;
        a1_event(38,rc,a1_have_stock,a1_click_set);
        return rc?rc:invalid;
    }
    if(phys<0x400000000ull || phys>0x500000000ull-0xb680){
        /* RT920 saw rc=13 three times. Classify the opaque reply only.
           These are coarse numerical bins, not ownership or permission
           to map the resource. Do not retain a complete address. */
        u32 band=phys<0x1000000000ull ? (u32)(phys>>32) : ~0u;
        u32 align=(phys&63u)?0u:(lead?64u:4096u);
        a1_event(33,band,(u32)(phys>>24)&255u,align);
        return 13;
    }
    if(phys&63)return 14;
    u64 len=(lead+0xb680+4095)&~4095ull;
    i64 fd=sc6(SYS_openat,AT_FDCWD,(i64)"/dev/mem",A64_O_RDWR_SYNC,0,0,0);
    if(fd<0)return 7;
    i64 m=sc6(SYS_mmap,0,len,PROT_READ|PROT_WRITE,1,fd,phys-lead);
    sc6(SYS_close,fd,0,0,0,0,0);
    if(m<=0 || (m&4095))return 8;
    u32 rc=9;
    if(is_stock_capture_idle() && !rd_prop_u32(PROP_POWER_OFF_RVA) && !rd_prop_u32(PROP_SUSPENDING_RVA))
        rc=a1_sound_commit((volatile u8 *)(m+lead),choice);
    sc6(SYS_munmap,m,len,0,0,0,0);
    return rc?rc:invalid;
}
