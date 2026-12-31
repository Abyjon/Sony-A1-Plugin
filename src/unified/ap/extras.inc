#include "anchors917.h"
extern u32 a1_timer_on,a1_bulb_choice,a1_sound_choice,a1_loop_choice;
extern int a1_card_input(const char *,void *,u32);
extern int ext_available(void);
static void a1_event(u32 kind,u32 a,u32 b,u32 c){
    u32 v[]={934,kind,a,b,c};
    lock_acq();log_append(0x7500,v,sizeof v);lock_rel();
}
extern int a1_menu_pending(void);
void a1_menu_log(u32 seq,u32 row,u32 idx,u32 result){
    if(__atomic_test_and_set(&g_spin,__ATOMIC_ACQUIRE))return;
    u32 v[]={934,54,seq,(row<<16)|idx,result};
    log_append(0x7500,v,sizeof v);lock_rel();
}
#include "button.inc"
#include "timer.inc"
#include "sound.inc"
#include "loop.inc"
static u32 a1_last_choice=~0u,a1_idle_ticks,a1_bulb_ok,a1_retries;
extern u32 a1_sound_menu_seq;
extern int a1_sound_card_ready(int live);
extern u32 a1_wav_route;
static u64 a1_retry_at,a1_choice_at;
static const char *a1_sound_notice;
static u32 a1_sound_bad;
static void a1_sound_status(const char *s,u32 bad){
    a1_sound_notice=s;a1_sound_bad=bad;
}
static u32 a1_menu_seen,a1_wanted=~0u,a1_from_menu,a1_deferred;
static u32 a1_prev_cfg=~0u,a1_prev_key,a1_checked;
static u32 a1_prev_gate=~0u,a1_prev_raw=~0u,a1_prev_fast,a1_prev_lag,a1_prev_turn;
static u64 a1_cache_until;
__attribute__((noinline,used)) static void a1_after_wake(void){
    tail_reset();
    a1_cache_until=0;
    a1_prev_cfg=a1_prev_gate=~0u;a1_prev_key=0;
    hf_half_at=0;hf_drop(13,clock_ns(CLOCK_MONOTONIC));
    self_end_wait(6);a1_disarm();a1_fail_until=0;
    a1_end_watch=a1_idle_ticks=a1_retries=0;
    a1_retry_at=0;a1_last_choice=~0u;
    a1_sound_notice=0;a1_menu_seen=a1_sound_menu_seq;a1_wanted=~0u;a1_from_menu=0;a1_choice_at=0;a1_deferred=0;
}
extern void look_stats(u32 *v);
static u32 a1_look_prev[8];
static void a1_extra_idle(void){
    u32 ls[8];look_stats(ls);
    if(ls[0]!=a1_look_prev[0] || ls[1]!=a1_look_prev[1])
        a1_event(41,ls[0],ls[1],ls[2]);
    if(ls[2]!=a1_look_prev[2] || ls[3]!=a1_look_prev[3] || ls[4]!=a1_look_prev[4])
        a1_event(42,ls[2],ls[3],ls[4]);
    if(ls[5]!=a1_look_prev[5] || ls[6]!=a1_look_prev[6] || ls[7]!=a1_look_prev[7])
        a1_event(43,ls[5],ls[6],ls[7]);
    memcpy(a1_look_prev,ls,sizeof ls);
    if(!a1_play_tried){
        a1_play_tried=1;

        int ok=a1_install_play();
        a1_event(30,ok,a1_bulb_ok,0);
    }
    for(u32 j=0;j<2;j++){
        u32 v=__atomic_load_n(a1_wraps+j,__ATOMIC_RELAXED);
        if(v!=a1_last_counts[j]){a1_last_counts[j]=v;a1_event(31,j,v,0);}
    }
    u32 fast=__atomic_load_n(&a1_multi,__ATOMIC_RELAXED);
    u32 lag=__atomic_load_n(&a1_late,__ATOMIC_RELAXED);
    u32 turn=__atomic_load_n(&a1_turns,__ATOMIC_RELAXED);
    if(fast!=a1_prev_fast || lag!=a1_prev_lag || turn!=a1_prev_turn){
        a1_event(32,fast,lag,turn);
        a1_prev_fast=fast;a1_prev_lag=lag;a1_prev_turn=turn;
    }

}
/* The menu owner is also the monitor thread. Track confirmed choices
   independently of idle maintenance. Do not inherit an earlier retry. */
static void a1_sound_poll(int held,int s2,int ck,int lv,int shooting,u32 rej,u64 now){
    /* A half press alone produces no shutter sound. Protect the active
       allocation for its encoded length plus a drain margin. The longest
       burst row spans 174 blocks. tail_until protects the suffix. */
    /* One deferred pair is sufficient. If occupied, wait for safe
       reclamation instead of overwriting a still-referenced handle. */
    if(s2 || shooting){
        u32 blocks=wave_size/32;
        if(blocks<174)blocks=174;
        wave_play_to=now+(u64)blocks*31*1000000000ull/24000+90000000ull;
        wave_idle_at=now+315000000ull;
    }
    if(a1_menu_pending())return;
    if(wave_retire_at && now>=wave_retire_at && !held && !s2 && !ck && !shooting &&
       !self_due && !a1_wait_key && !a1_timer_live && !a1_audio_failed && !tail_until &&
       !(rej&~0x2d01u) && click_quiet() && wave_identity()){
        wave_drop(&wave_old);wave_drop(&wave_old_drive);
        wave_retire_at=0;a1_event(57,8,0,0);
    }
    u32 selected=a1_sound_choice;
    if(a1_menu_seen!=a1_sound_menu_seq || a1_wanted!=selected){
        a1_sound_notice=0;a1_from_menu=a1_menu_seen!=a1_sound_menu_seq;
        a1_menu_seen=a1_sound_menu_seq;a1_wanted=selected;
        a1_last_choice=~0u;a1_retries=a1_deferred=0;a1_retry_at=0;a1_choice_at=now;
        a1_cache_until=0;
        if(a1_from_menu)a1_sound_status("WAV.",0);
        a1_event(40,selected,a1_menu_seen,a1_click_set);
    }
    if(a1_last_choice==selected || now<a1_retry_at || a1_audio_failed || tail_until)return;
    if((wave_size && (now<wave_idle_at || (wave_retire_at && now<wave_play_to))) || held || s2 || ck || shooting || self_due || a1_wait_key || a1_timer_live ||
       (rej&~(0x2c01u|(a1_from_menu?0x100u:0u))) || (!lv && !a1_from_menu) ||
       !click_quiet()){
        if(!a1_deferred){a1_event(44,selected,rej,held|(s2<<1)|(ck<<2)|(shooting<<3));a1_deferred=1;}
        return;
    }
    /* Restoring an already backed-up sound does not need an SD read.
       The first application must see a stable card and a quiet camera. */
    if(selected && !a1_sound_card_ready(lv)){
        a1_cache_until=0;
        if(a1_deferred!=2){a1_event(44,selected,rej,16);a1_deferred=2;}
        a1_retry_at=now+80000000ull;return;
    }
    a1_reuse_wave=selected && a1_wave_ok==selected && now<a1_cache_until;
    wave_pin_to=(wave_size && now<wave_play_to)?wave_play_to:0;
    u32 rc=a1_sound_update(selected);
    wave_pin_to=0;
    if(!rc && selected)tail_prepare();
    if(rc!=16 || !a1_wave_ok)a1_cache_until=0;
    else if(!a1_reuse_wave)a1_cache_until=now+500000000ull;
    a1_reuse_wave=0;
    a1_event(20,selected,rc,a1_click_set);
    a1_event(45,a1_menu_seen,now>=a1_choice_at?(u32)((now-a1_choice_at)/1000000ull):0,a1_retries);
    a1_event(56,selected,a1_busy_why,a1_file_info);
    if(selected && a1_wav_route)a1_event(60,selected,a1_wav_route,a1_file_info);
    if(rc && rc!=24){
        ++a1_retries;
        /* Not ready: no clip transfer attempted. Retry from the normal
           idle tick only. Real transfer errors retain their old budget. */
        if(rc==16 && a1_retries<48){
            u32 ms=(a1_busy_why==1 && a1_retries<=4)?30:
                   a1_retries<=12?150:a1_retries<=28?220:350;
            a1_retry_at=now+(u64)ms*1000000ull;
            return;
        }
        if((rc==18 || rc==21) && a1_retries<8){
            if(a1_retries==4)a1_sound_status("WAV-",1);
            a1_retry_at=now+(a1_retries<4?150000000ull:2000000000ull);
            return;
        }
        if(a1_retries<((!a1_from_menu && rc==1)?6u:3u)){a1_retry_at=now+500000000ull;return;}
    }
    if(rc)a1_sound_status(rc==1?"WAV?":rc==10?"WAV!":"WAV-",1);
    else if(selected)a1_sound_status("WAV+",0);
    else if(a1_from_menu)a1_sound_status("WAV0",0);
    a1_last_choice=selected;a1_retries=0;a1_from_menu=0;
}
__attribute__((used,noinline)) static int a1_feature_tick(int held,int s2,int ck,int lv,int shooting,u32 rej,u64 now){
    if(!a1_checked){
        a1_bulb_ok=fnv1a_64((const u8 *)(g_env.appfw_base+0x245040c),20)==A1_BULB_HASH;
        a1_checked=1;
    }
    u32 cfg=(a1_timer_on<<16)|a1_bulb_choice;
    if(cfg!=a1_prev_cfg){a1_event(19,a1_timer_on,a1_bulb_choice,a1_bulb_ok);a1_prev_cfg=cfg;a1_prev_gate=~0u;}
    /* lv already checked the top screen, EE, shooting mode and USB.
       Treat the native no-playback sentinel like the existing menu owner
       only if every transition and auto-review flag is clear. */
    if(lv && (rej&64u) && rd_prop_u32(PROP_PLAYBACK_STAT_RVA)==~0u &&
       !rd_prop_u32(PROP_PLAYBACK_TRANS_RVA) && !rd_prop_u32(PROP_AUTO_REV_STAT_RVA) &&
       !rd_prop_u32(PROP_WAIT_AUTO_REV_RVA))rej&=~64u;
    tail_tick(s2,shooting,lv,!ck && !a1_menu_pending() && a1_menu_seen==a1_sound_menu_seq &&
              a1_last_choice==a1_sound_choice && tail_ready==a1_sound_choice && a1_click_set,now);
    a1_sound_poll(held,s2,ck,lv,shooting,rej,now);
    /* umenu_poll clears toasts on every non-live frame. Publish a menu
       result only when the viewfinder is back, even on a held half press. */
    if(a1_sound_notice && lv && !s2 && !shooting && !self_due && !a1_wait_key){
        uhud_show_toast4(a1_sound_notice,a1_sound_bad,now,0);
        a1_sound_notice=0;
    }
    int idle=!self_due && lv && !held && !s2 && !shooting && !(rej&0xc3e6u);
    if(!idle)a1_idle_ticks=0;
    if(idle && !ck && ++a1_idle_ticks>=50){a1_extra_idle();a1_idle_ticks=40;}
    /* Record blocked conditions even before the first settled idle. */
    int press=s2 && !a1_prev_key;
    if(hf_mine && !a1_timer_live && now>=hf_retry)hf_drop(14,now);
    if(!a1_armed || !lv || ck || (!held && !s2))hf_half_at=0;
    a1_prev_key=!!s2;
    if(a1_timer_on && a1_bulb_ok && (press || (!a1_armed && (!idle || a1_idle_ticks>=5)))){
        u32 speed=rd_prop_u32(PROP_SHUTTER_SPD_RVA),bulb=rd_prop_u32(0x245040c);
        u32 drive=rd_prop_u32(PROP_MENU_DRIVE_RVA),type=rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA);
        u32 raw=(speed&255u)|((bulb&255u)<<8)|((drive&255u)<<16)|(type<<24);
        u32 gate=(bulb!=1?1u:0u)|(!a1_drive_valid(drive)?2u:0u)|(type>1?4u:0u)|
                 ((rej&~0x2c01u)?8u:0u)|(!g_cp_installed?16u:0u)|
                 (g_state!=ST_IDLE || g_pc_sent || g_r_pc_active || g_r_need_pc_stop || !is_stock_capture_idle()?32u:0u)|
                 (!lv?64u:0u)|(shooting?128u:0u)|(ck?256u:0u)|((held||s2)?512u:0u);
        if(press)a1_event(21,a1_armed,rd_prop_u32(PROP_BULB_STATE_RVA),a1_seq);
        if(press || gate!=a1_prev_gate || ((raw^a1_prev_raw)&0xffffff00u)){
            a1_event(18,gate,raw,rej);
            if(idle && !ck && (gate&7u) && (gate!=a1_prev_gate || raw!=a1_prev_raw))
                uhud_show_toast4((gate&4u)?"B EL":(gate&2u)?"B DR":"B ??",1,now,0);
            a1_prev_gate=gate;a1_prev_raw=raw;
        }
    }
    /* RT919 captured 0x0e01 with PRM 0x150==1 before the paired edge was
       read. Keep the latch for this user-S2 transition only. Never mask
       recording, playback, a real exposure, USB, or mode transitions. */
    u32 blocked=rej&~0x2c01u;
    u32 state=(a1_timer_on && a1_armed==1)?rd_prop_u32(PROP_BULB_STATE_RVA):0;
    if(a1_armed==1 && (state==1 || (!state && (s2 || a1_wait_key))) && (blocked&512u)){
        u32 stat=rd_prop_u32(PROP_MOVIE_REC_STAT_RVA),ms=rd_prop_u32(PROP_MOVIE_REC_STATE_RVA);
        if((!stat || stat==4) && (!ms || ms==2))blocked&=~512u;
    }
    if(self_due && (rd_prop_u32(PROP_MENU_DRIVE_RVA)!=5 || ck || a1_armed!=1))
        self_end_wait(3);
    /* Only a released, registered, still pending user request can wait for
       the stock sequence during its narrow pre-dispatch phase. Neither
       the shooting flag nor this branch can request capture on its own. */
    int staging=!s2 && self_due && !a1_wait_key && !state && lv &&
       rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)==1 && self_dispatch_window(now);
    if(staging && rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA)==1){
        blocked&=~0x4000u;
        if(rd_prop_u32(PROP_EE_STATUS_RVA)==1)blocked&=~0x10u;
        shooting=0;
    }
    if(!a1_timer_on || !a1_bulb_ok || !a1_is_bulb() || !lv || shooting ||
       blocked || state>1 || a1_armed==2){
        if(self_due)self_end_wait(4);
        if(a1_armed)a1_event(22,a1_armed,rej,rd_prop_u32(PROP_BULB_STATE_RVA));
        if(a1_armed || a1_arm_ticks || a1_owned_bus)a1_disarm();
        return 0;
    }
    u32 sec=a1_bulb_choice;
    if(sec<2 || sec>900){
        if(self_due)self_end_wait(5);
        if(a1_armed)a1_disarm();
        return 0;
    }
    if(!a1_armed){
        /* A half-press/AF returning from MENU is not a full press.
           Allow only shutter preparation here. Card, WAV and config I/O
           still require complete idle. Never take over an S2 already down
           or an exposure from before the CP latch. */
        if(s2 || ck || (rej&0xc3e6u) || rd_prop_u32(PROP_BULB_STATE_RVA) ||
           !is_stock_capture_idle()){a1_arm_ticks=0;return 0;}
        if(++a1_arm_ticks>=5){
            if(a1_arm(now)){
                if(held)a1_event(29,a1_seq,rej,a1_bulb_choice);
                if(rd_prop_u32(PROP_MENU_DRIVE_RVA)==5 &&
                   !__atomic_load_n(&a1_self_registered,__ATOMIC_ACQUIRE)){
                    a1_event(48,a1_seq,sec,0);
                    uhud_show_toast4("B ??",1,now,0);
                }else uhud_show_toast4("B ON",0,now,0);
            }
            else if(a1_arm_ticks==5){
                a1_event(23,g_state,actual,ubus_dma_is_ready());uhud_show_toast4("B ??",1,now,0);
            }
        }
        return 0;
    }
    int edge=a1_edges(now,s2);
    if(edge && self_due)self_end_wait(7);
    if(!edge && !a1_wait_key){
        if(!ck && (held || press || self_due) && rd_prop_u32(PROP_MENU_DRIVE_RVA)==5)
            hf_sample(press,held,s2,now);
        else hf_half_at=0;
        if((press || self_due) && !ck && rd_prop_u32(PROP_MENU_DRIVE_RVA)==5 &&
           self_tick(press,s2,sec,now)){
            self_after=1;
            int rc=a1_timer_begin(sec,now);
            self_after=0;
            if(rc)return 1;
            a1_event(17,0,rej,state);a1_disarm();
        }
        return 0;
    }
    if(edge && (edge!=1 || a1_wait_key)){
        a1_event(25,(u32)edge,rej,state);a1_disarm();return 0;
    }
    if(edge==1){
        a1_wait_key=1;a1_wait_at=now;a1_wait_sec=sec;
        a1_wait_drive=rd_prop_u32(PROP_MENU_DRIVE_RVA);
        a1_wait_delay=a1_wait_drive==5?a1_self_seconds():0;
        a1_event(24,a1_seq,state,(u32)s2);
    }
    u32 held_mask=~0u;
    if(now<a1_wait_at || now-a1_wait_at>3000000000ull || sec!=a1_wait_sec ||
       a1_wait_drive!=rd_prop_u32(PROP_MENU_DRIVE_RVA) ||
       (a1_wait_drive==5 && a1_wait_delay!=a1_self_seconds())){
        a1_event(25,3,rej,state);a1_disarm();return 0;
    }
    if(s2 || state || !is_stock_capture_idle() ||
       !read_cp_u32(A1_BUTTON_COUNT+4,&held_mask) || held_mask)return 0;
    u32 count;
    if(!read_cp_u32(A1_BUTTON_COUNT,&count) || count!=a1_seq){
        a1_event(25,4,rej,state);a1_disarm();return 0;
    }
    if(a1_timer_begin(sec,now)){
        a1_wait_key=0;
        return 1;
    }
    /* Re-sample transient physical notification on the next poll, but
       never retry a command once submitted, including on error. */
    if(rd_prop_u32(PROP_BULB_STATE_RVA)==1)return 0;
    a1_disarm();a1_event(17,(u32)edge,rej,state);
    return 0;
}
