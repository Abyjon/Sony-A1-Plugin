/* ILCE-1 4.00 appFw ELF RVAs. A separate suffix of the verified current
   single-shot sound. Never retrigger its onset or change a burst row.
   The reserve entry may be unavailable. Never replace an existing entry. */
enum { TAIL_KIND=10 };
static u32 tail_playing,tail_busy,tail_ready,tail_prev,tail_mode,tail_seen,tail_cut,tail_len;
static u64 tail_until,tail_release,tail_last,tail_retry;
static void tail_reset(void){
    tail_playing=tail_mode=tail_seen=tail_ready=tail_busy=0;tail_release=tail_last=tail_until=0;
    tail_retry=0;tail_prev=1; /* observe key up before allowing a new release */
}
static int tail_identity(void){
    static const u32 r[]={0x24474a8,0x24414e8,0x2441510,0x2441538,0x2441560,0x2e9e080};
    static const u64 h[]={0x27f31c6d00cfb6faull,0x2c0a55ecb4e2a760ull,0xcfbe0062d52647b0ull,
        0x82eb01b127b3b67cull,0x611d283fd5b08dbeull,0x8f130ac1454a7981ull};
    for(u32 i=0;i<6;i++)if(fnv1a_64((const u8*)(g_env.appfw_base+r[i]),64)!=h[i])return 0;
    return wave_identity();
}
static int tail_detach(void){
    tail_ready=tail_mode=0;tail_release=0;
    if(!tail_bound)return 1;
    if(!wave_identity())return 0;
    u32 rc=~0u;
    WaveRow remove={0};remove.id=TAIL_KIND;
    wave_api(0x2e9d840,&remove,&rc);
    if(rc){a1_event(59,7,0,rc);return 0;}
    tail_bound=0;return 1;
}
static void tail_prepare(void){
    tail_busy=0;tail_mode=0;tail_release=0;
    if(!a1_click_set || !a1_audio_cp || !a1_wave_ok || !tail_identity())return;
    /* Skip the same leading silence and the full 744-frame attack, rounding
       forward to a 64-byte boundary, never backwards into the attack. */
    u32 full=wave_size?wave_size:((tail_frames+30)/31)*32;
    tail_cut=((tail_start+A1_ATTACK+61)/62)*64;
    if(full<=tail_cut || full>(wave_size?sizeof a1_extended:92u*32u))return;
    tail_len=full-tail_cut;tail_ready=a1_wave_ok;
}
static int tail_bind(u32 mode){
    if(tail_bound)return 1;
    if(tail_busy || !tail_ready || !wave_identity())return 0;
    u64 base=wave_size?wave_live.address:A1_AUDIO_ORIGIN+0xc80;
    if(!base)return 0;
    WaveRow row={1,TAIL_KIND,base+tail_cut,tail_len,6,0,0,0,0,0};
    u32 rc=~0u;
    wave_api(0x2e9d840,&row,&rc);
    if(rc){tail_busy=1;a1_event(59,5,mode,rc);return 0;}
    tail_bound=1;a1_event(59,2,mode,tail_cut);return 1;
}
static u32 tail_ctl(u32 on){
    if(!tail_bound || fnv1a_64((const u8*)(g_env.appfw_base+0x2e9e080),64)!=0x8f130ac1454a7981ull)return ~0u;
    u32 arg[]={TAIL_KIND,on,on},rc=~0u;
    wave_api(0x2e9e080,arg,&rc);
    return rc;
}
static u32 tail_drive(void){
    if(rd_prop_u32(PROP_MENU_DRIVE_RVA)!=1 || rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)!=2)return 0;
    u32 d=rd_prop_u32(0x24474a8);
    if(d>3)return 0;
    u32 raw=rd_prop_u32(0x24414e8+40u*d);
    /* ILCE-1 4.00: only Hi/Mid/Lo are configurable. The owner's Hi+
       reported raw=6. Preserve it in the receipt for diagnosis only. */
    if(!d)return raw<=6?(raw<<8)|30u:0;
    if(raw>4)return 0;
    static const u8 rates[]={30,20,15,10,5};
    return (d<<16)|(raw<<8)|rates[raw];
}
static int tail_audible(void){
    if(g_audio_muted || g_test_mode || !g_card_mode || g_state!=ST_IDLE || g_pc_sent ||
       g_r_pc_active || g_cp_fault_latched || a1_audio_failed || a1_timer_live ||
       rd_prop_u32(PROP_SYSTEM_MODE_RVA)!=2 || rd_prop_u32(PROP_POWER_OFF_RVA) ||
       rd_prop_u32(PROP_SUSPENDING_RVA) || rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,0) ||
       rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,1) || rd_prop_u32(PROP_SILENT_MODE_RVA)!=1)return 0;
    u32 sig=rd_prop_u32(PROP_AUDIO_SIG_RVA);
    return sig==0 || sig==2;
}
__attribute__((noinline,used)) static void tail_tick(int s2,int shooting,int visible,int current,u64 now){
    u32 rising=s2 && !tail_prev;
    tail_prev=!!s2;
    if(tail_until && now>=tail_until){tail_until=0;tail_playing=0;}
    if(!tail_ready)return;
    if(tail_playing && (rising || !current || !tail_audible())){
        tail_playing=0;
        u32 status=tail_ctl(0);
        a1_event(59,4,0,status);
        if(!status)tail_until=now+100000000ull;
        else {tail_ready=0;return;}
    }
    if(!rising && !tail_mode)return;
    u32 mode=tail_drive();
    if(rising){
        tail_retry=0;tail_release=0;tail_mode=tail_seen=0;
        if(mode)a1_event(59,1,mode,tail_len);
    }
    if(!current || !mode || (mode&255)<20 || !tail_audible() || tail_busy ||
       (!visible && !shooting) || (!rising && (mode!=tail_mode || now<tail_last || now-tail_last>180000000ull))){
        if(tail_mode)a1_event(59,6,tail_mode,1);
        tail_mode=0;tail_release=0;return;
    }
    if(rising)tail_mode=mode;
    tail_last=now;
    if(shooting)tail_seen=1;
    if(s2)return;
    if(!tail_release)tail_release=now;
    u64 age=now-tail_release;
    if(age<18000000ull || (!tail_seen && age<120000000ull))return;
    /* Give the stock burst time to drain, within the existing 120 ms. */
    int retry=tail_retry!=0;
    if(age<120000000ull && (retry?(now<tail_retry || shooting):(shooting && age<42000000ull)))return;
    tail_mode=0;tail_retry=0;
    if(!tail_seen || age>=120000000ull){a1_event(59,6,mode,tail_seen?3:2);return;}
    if(!tail_bind(mode))return;
    u64 recent=clock_ns(CLOCK_MONOTONIC);
    if((recent>now && (recent-now>80000000ull || recent-tail_release>=120000000ull)) || a1_menu_pending() ||
       !tail_audible() || tail_drive()!=mode || read_key_idx(g_env.idx_s2)){
        a1_event(59,6,mode,4);return;
    }
    u32 status=tail_ctl(1);
    a1_event(59,retry?8:3,mode,status);
    /* Meaning of 132 unconfirmed. Only one retry for this code, on
       quiet release. Never replay the attack or retry after success. */
    if(!retry && status==132 && age<85000000ull){
        tail_mode=mode;tail_retry=(recent>now?recent:now)+30000000ull;
    }
    tail_playing=!status;
    if(!status)tail_until=(recent>now?recent:now)+((u64)(tail_len/32)*31*1000000000ull)/24000+150000000ull;
}
