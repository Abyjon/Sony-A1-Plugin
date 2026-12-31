/* ILCE-1 AP 4.00. One logical PC shutter pair; no synthetic S2 key, no re-arm on timeout. */
static u32 a1_timer_live,a1_seconds,a1_timer_seen,a1_release_pending;
static u64 a1_started,a1_deadline,a1_next_end;
static u32 a1_last_display;
static void a1_countdown(u32 seconds,u64 now){
    if(seconds>900 || seconds==a1_last_display)return;
    a1_last_display=seconds;
    char t[4]={'B','0'+seconds/100,'0'+(seconds/10)%10,'0'+seconds%10};
    uhud_show_toast4(t,0,now,0);
}
static u32 a1_timer_drive,a1_timer_delay,a1_delay_wait,a1_delay_last;
static u64 a1_sent_at;
static u32 a1_self_seconds(void){
    /* ILCE-1 appFw.so ELF RVA 0x2447520, PRM 0x84e. Single self-timer only. */
    if(load_u64((const void*)(g_env.appfw_base+0x2447520))!=0x91156000f0026f40ull)return 0;
    u32 v=rd_prop_u32(0x2447520);
    return v==0?10:v==1?5:v==2?2:0;
}
#include "self_timer.inc"
#include "self_focus.inc"
/* Passive snapshots only. A start result, UI countdown or a busy flag
   alone does not establish an exposure or a saved frame. */
static u32 a1_at_start,a1_during,a1_last_seen;
static u64 a1_next_sample;
static u32 a1_capture_flags(void){
    u32 s=self_conditions();
    u32 f=((s>>24)&7u) | ((s&255u)?8u:0u) | ((s&255u)>1?16u:0u) |
          (((s>>16)&255u)==5?32u:0u);
    if(g_env.ssr){
        f|=64u;
        if(load_u32(g_env.ssr+SSR_OFF_CAP_REC_DELTA))f|=128u;
        if(load_u32(g_env.ssr+SSR_OFF_SLOT1_WRITING) || load_u32(g_env.ssr+SSR_OFF_SLOT2_WRITING))f|=256u;
    }
    return f;
}
static int a1_drive_valid(u32 drive){
    return !drive || (drive==5 && a1_self_seconds());
}
static int a1_is_bulb(void){
    /* The 4.00 shooting controller tests the live BULB state at appFw.so
       ELF RVAs 0x187d6b4 and 0x187d71c. 0x837 is a separate menu value.
       Keep it in telemetry only. Never infer BULB from exposure duration. */
    return rd_prop_u32(0x245040c)==1 &&
           a1_drive_valid(rd_prop_u32(PROP_MENU_DRIVE_RVA)) && rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)<=1;
}
static void a1_timer_end(u32 why,u64 now){
    u32 rc=send_ap_cp_capture(0);
    hf_drop(why,now);
    a1_af_finish();
    a1_event(12,why,rc,a1_timer_seen);
    if(why!=4)a1_disarm();
    g_wd_release_ns=0;g_wd_stop_cnt=0;
    if(rc && why!=4 && a1_release_pending<3){
        ++a1_release_pending;a1_next_end=now+100000000ull;g_pc_sent=1;
        return;
    }
    a1_event(49,a1_at_start,a1_during,a1_last_seen);
    a1_end_watch=(why!=4 && why!=8);
    a1_release_pending=0;a1_last_display=0;
    uhud_clear_toast();
    __atomic_store_n(&a1_timer_live,0,__ATOMIC_RELEASE);
    g_state=ST_WAIT_NEUTRAL;g_wait_neutral_ns=now;
}
__attribute__((used,noinline)) static int a1_timer_begin(u32 sec,u64 now){
    if(!a1_timer_on || a1_armed!=1 || !sec || sec>900 || sec<2 || g_state!=ST_IDLE || !g_env.set_cap_start || !g_env.set_cap_end ||
       g_pc_sent || g_r_pc_active || g_r_need_pc_stop || g_cp_fault_latched || a1_timer_live ||
       !g_card_mode || g_test_mode || !a1_is_bulb() ||
       (self_after ? (rd_prop_u32(PROP_MENU_DRIVE_RVA)!=5 || !self_free()) : !is_stock_capture_idle()) ||
       rd_prop_u32(PROP_BULB_STATE_RVA))return 0;
    a1_timer_drive=rd_prop_u32(PROP_MENU_DRIVE_RVA);
    a1_timer_delay=a1_timer_drive==5?a1_self_seconds():0;
    if(a1_timer_drive && (a1_timer_drive!=5 || !a1_timer_delay))return 0;
    self_own=self_after && a1_timer_drive==5;self_full=0;
    if(self_own)a1_timer_delay=0; /* the native countdown already finished */
    a1_delay_wait=a1_timer_delay;a1_delay_last=0;
    a1_end_watch=0;a1_seconds=sec;a1_started=a1_sent_at=now;
    /* The body owns the self-timer. Do not delay dispatch a second time. */
    a1_deadline=now+(u64)(sec+a1_timer_delay)*1000000000ull;
    a1_timer_seen=a1_release_pending=0;
    __atomic_store_n(&a1_timer_live,1,__ATOMIC_RELEASE);
    /* 4.00 appFw.so ELF RVA 0x2442e88: AF-S = 0. Keep the RT925
       treatment on paired physical single shots only. A completed self
       countdown has no physical S1 to carry the command. Use the RT923
       factory pair here. No retries, new trigger or change of AF mode. */
    a1_at_start=a1_capture_flags();a1_during=0;a1_last_seen=~0u;a1_next_sample=0;
    u32 af_mode=rd_prop_u32(0x2442e88),back=read_af_on_logical();
    u32 marked=0;
    if(!a1_timer_drive && !self_after && !self_own && a1_wait_key && !af_mode && !back &&
       rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)==1 && !a1_timer_delay &&
       same30(A1_BUTTON_CTRL,A1_BUTTON_TAG) && same30(PRECAP_CMD_VA,0)){
        a1_af_pending=1;
        marked=swap30(A1_BULB_AF,0,A1_BULB_AF_TAG);
        if(!marked)a1_af_finish();
    }
    u32 hold=self_own?hf_begin(af_mode,back):0;
    u32 rc=send_ap_cp_capture(1);
    if(self_own){
        hf_record();
        a1_event(50,hold,hf_mode,(hf_lock&255u)|(hf_proof<<8));
        if(hold==9)hf_drop(9,now);
    }
    a1_event(46,af_mode,back,marked);
    a1_event(10,sec,rc,0);
    if(rc)a1_timer_end(6,now);
    else if(a1_timer_delay){
        a1_event(26,a1_timer_delay,sec,a1_timer_drive);
        char s[4]={'S','0','0'+a1_timer_delay/10,'0'+a1_timer_delay%10};
        uhud_show_toast4(s,0,now,0);
    }else a1_countdown(sec,now);
    return 1;
}
__attribute__((used,noinline)) static int a1_timer_poll(int s2,u64 now){
    if(!a1_timer_live)return 0;
    if(a1_af_pending && (now<a1_sent_at || now-a1_sent_at>=250000000ull))a1_af_finish();
    int usb=0;u32 power=0;
    u32 rej=check_standby_guards(&usb,&power);
    int edge=(power||usb||a1_release_pending)?0:a1_edges(now,s2);
    if(self_own && s2 && !self_full && !edge)edge=1;
    self_full=!!s2;
    u32 state=rd_prop_u32(PROP_BULB_STATE_RVA);
    /* Do not wait for an unreliable active flag to release the hold.
       Early end, power, USB and mode transitions also pass through timer_end. */
    if(hf_mine && (now<a1_sent_at || now>=hf_retry) &&
       (now<a1_sent_at || now-a1_sent_at>=450000000ull || state==5 ||
        s2 || read_af_on_logical() || rd_prop_u32(0x2442e88)!=hf_mode))
        hf_drop(state==5?12:11,now);
    if(!usb && !power && !a1_release_pending && now>=a1_next_sample && now<a1_deadline){
        a1_last_seen=a1_capture_flags();
        a1_during|=a1_last_seen;
        a1_next_sample=now+20000000ull;
    }
    /* Acknowledgement is diagnostic. Bound the exposure even when the property lags or never updates. */
    if(!a1_timer_seen && state==5){
        a1_timer_seen=1;a1_event(11,state,(u32)((now-a1_started)/1000000ull),a1_seconds);
    }
    /* Detect native exposure onset, not the physical key-down. If no onset
       is reported, never extend the deadline beyond delay + duration. */
    if(a1_delay_wait && !power && !usb && !a1_release_pending && now>=a1_sent_at){
        u64 dt=now-a1_sent_at;
        int active=rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA)!=0 ||
            load_u8((const void *)(g_env.appfw_base+APPFW_CAP_ACTIVE_FLAG_RVA));
        if(active || dt>=(u64)a1_timer_delay*1000000000ull){
            a1_started=now;
            u64 until=now+(u64)a1_seconds*1000000000ull;
            if(until<a1_deadline)a1_deadline=until;
            a1_delay_wait=0;
            a1_event(27,(u32)(dt/1000000ull),active,state);
        }else{
            u32 left=a1_timer_delay-(u32)(dt/1000000000ull);
            if(left!=a1_delay_last){
                char s[4]={'S','0','0'+left/10,'0'+left%10};
                uhud_show_toast4(s,0,now,0);a1_delay_last=left;
            }
        }
    }
    u32 why=(power||usb)?4:(a1_release_pending?7:edge>0?2:edge<0?3:
        (now>=a1_deadline||now<a1_started)?1:((rej&0x2au)||!a1_is_bulb()||rd_prop_u32(PROP_MENU_DRIVE_RVA)!=a1_timer_drive)?5:
        (a1_timer_seen && !state)?8:0);
    if(!why && !a1_delay_wait)a1_countdown((u32)((a1_deadline-now+999999999ull)/1000000000ull),now);
    if(why && (why==4 || !a1_release_pending || now>=a1_next_end))a1_timer_end(why,now);
    return why!=4;
}
