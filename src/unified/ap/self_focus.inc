/* Only for the completed native single-frame self-timer on ILCE-1 4.00.
   Sample the initial AF result before the user releases S1. Never issue
   commands from the callback, replace S1, or change a persistent property. */
static u32 hf_mode,hf_lock,hf_proof,hf_reason,hf_mine,hf_release_tries;
static u64 hf_half_at,hf_retry;
static u32 hf_half_mode;
/* Only DMF may report a completed acquisition outside the S2-down interval.
   Bound the observation to this press. A clear status alone is never proof. */
#define HF_DMF_NS 750000000ull
static u64 hf_press_at,hf_up_at;
static u32 hf_states,hf_proof_ms,hf_lifted,hf_regrip;
static void hf_record(void){
    if(hf_mode==4)a1_event(53,hf_states,hf_proof_ms,
        (hf_lifted?1u:0u)|(hf_regrip?2u:0u)|(hf_proof<<8));
}
static int hf_other(void){
    /* appFw.so ELF RVAs, PRM 0xd81 / 0xd82. Unknown also vetoes. */
    return rd_prop_u32(0x24503bc)!=0 || rd_prop_u32(0x24503e4)!=0;
}
static int hf_supported(u32 mode){return mode==0 || mode==4;}
static void hf_sample(int press,int held,int s2,u64 now){
    if(!self_due && !press && !held){hf_half_at=0;return;}
    const u8 *b=(const u8*)g_env.appfw_base;
    if(press || (!self_due && !hf_half_at)){
        if(!b || fnv1a_64(b+0x243a3a0,20)!=0x3f2700be15f1f963ull ||
           fnv1a_64(b+0x2442e88,20)!=0xca3c6ace0864356full ||
           fnv1a_64(b+0x2442fc8,20)!=0x1dab957d9970b8abull ||
           fnv1a_64(b+0x24503bc,20)!=0xcfe9b0fcde0eb8f0ull ||
           fnv1a_64(b+0x24503e4,20)!=0xcf99435242d2e570ull){
            hf_reason=7;hf_mode=hf_lock=~0u;hf_proof=hf_half_at=0;return;
        }
    }
    if(self_due && hf_reason==7)return;
    u32 mode=rd_prop_u32(0x2442e88),lock=rd_prop_u32(0x243a3a0);
    u32 why=!hf_supported(mode)?1:read_af_on_logical()?2:
        rd_prop_u32(0x2442fc8)!=0?3:hf_other()?4:0;
    if(!self_due && !press){
        if(!why && held && !s2 && lock==1)hf_half_at=now;
        else if(why || !held || s2 || mode!=4 || hf_half_mode!=mode ||
                lock!=0 || now<hf_half_at || now-hf_half_at>HF_DMF_NS)hf_half_at=0;
        hf_half_mode=mode;return;
    }
    if(press){
        hf_mode=mode;hf_lock=lock;hf_reason=why;
        hf_press_at=now;hf_up_at=0;hf_lifted=hf_regrip=0;
        hf_states=lock<5?1u<<lock:32u;
        hf_proof=lock==1?1:0;hf_proof_ms=hf_proof?0:~0u;
        if(!why && lock==0 && hf_half_at && hf_half_mode==mode && now>=hf_half_at){
            u64 age=now-hf_half_at;
            if(age<=100000000ull || (mode==4 && age<=HF_DMF_NS)){
                hf_proof=age<=100000000ull?2:3;
                hf_proof_ms=(u32)(age/1000000ull);
            }
        }
        hf_half_at=0;
    }else{
        if(!hf_reason)hf_reason=why?why:mode!=hf_mode?5:0;
        if(hf_mode!=4){
            if(s2 && lock==1)hf_proof=1;
            if(s2 && lock>1)hf_proof=0;
            return;
        }
        hf_states|=lock<5?1u<<lock:32u;
        if(!s2 && !hf_up_at)hf_up_at=now;
        if(!held && !s2)hf_lifted=1;
        else if(hf_lifted && (held || s2))hf_regrip=1;
        if(hf_regrip || now<hf_press_at || (hf_up_at && now<hf_up_at)){
            hf_proof=0;hf_proof_ms=~0u;return;
        }
        /* Late CMP can first be visible on the release tick. Reject
           alerts, new focusing and stale samples. Never delay capture. */
        if(lock>1){hf_proof=0;hf_proof_ms=~0u;}
        else if(!hf_reason && lock==1 && !hf_proof &&
                (s2 || (hf_up_at && now-hf_up_at<=HF_DMF_NS && now<self_due))){
            hf_proof=s2?1:4;
            hf_proof_ms=(u32)((now-hf_press_at)/1000000ull);
        }
    }
}
static int hf_identity(void){
    const u8 *b=(const u8 *)g_env.appfw_base;
    return b && g_env.next_seq_id &&
        fnv1a_64(b+0x2ea1b00,64)==0x243dbe8fe669c26bull &&
        fnv1a_64(b+0x2f097c0,148)==0x7923e208fe471208ull;
}
static u32 hf_send(u32 on){
    /* Native sequence_set_focus_hold_mode -> PID 0x406f.
       Result is a local status only. No confirmation from the lens. */
    typedef void (*send_fn)(const u32 *,u32 *);
    u32 args[2]={g_env.next_seq_id(),on},rc=~0u;
    ((send_fn)(g_env.appfw_base+0x2ea1b00))(args,&rc);
    return rc;
}
static u32 hf_begin(u32 mode,u32 back){
    if(hf_reason)return hf_reason;
    if(!hf_proof)return 6;
    if(!hf_supported(mode) || mode!=hf_mode)return 5;
    if(back)return 2;
    if(rd_prop_u32(0x2442fc8)!=0)return 3;
    if(hf_other() || hf_mine)return 4;
    if(rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)!=1 || !hf_identity())return 7;
    u32 lock=rd_prop_u32(0x243a3a0);
    if(lock>1)return 8;
    hf_release_tries=0;hf_retry=0;hf_mine=1;
    return hf_send(1)?9:0;
}
static void hf_drop(u32 reason,u64 now){
    if(!hf_mine)return;
    /* An explicit user hold takes ownership. Do not switch it off.
       Command wrappers have no exposure/AF acknowledgment. */
    int other=hf_other();
    u32 rc=other?0:hf_send(0);
    ++hf_release_tries;
    if(!rc || hf_release_tries>=3)hf_mine=0;
    hf_retry=now+25000000ull;
    a1_event(51,other?10:reason,rc,now>=a1_sent_at?(u32)((now-a1_sent_at)/1000000ull):~0u);
}
