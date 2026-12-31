/* The native self-timer dispatches in the AP. RT921 observed three
   press/release pairs without a change to the CP shutter count.
   A physical AP sample can display S, but cannot authorize an exposure. */
u32 a1_self_registered;
static u64 self_due,self_begin,self_token;
static u32 self_delay,self_duration,self_hud,self_opened,self_after,self_own,self_full;
static u32 self_seen,self_prev_seen,self_diag;
static u32 self_follow;
/* The stock ILCE-1 4.00 dispatcher publishes PRM 0x10d = 1 before
   issuing sequence 0x410 (appFw.so ELF RVA 0x22cc120..0x22cc170).
   This is not proof of exposure. Never ignore an active shutter,
   wait-first, or any other owner on the strength of 0x10d alone. */
static u32 self_conditions(void){
    return (rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA)&255u) |
       ((rd_prop_u32(0x2439b80)&255u)<<8) |
       ((rd_prop_u32(PROP_BULB_STATE_RVA)&255u)<<16) |
       (load_u8((const void*)(g_env.appfw_base+APPFW_CAP_ACTIVE_FLAG_RVA))?1u<<24:0) |
       (rd_prop_u8(PROP_WAIT_FIRST_STILL_RVA)?1u<<25:0) |
       (g_env.ssr && g_env.ssr[SSR_OFF_WAIT_FIRST]?1u<<26:0);
}
static int self_free(void){
    return rd_prop_u32(PROP_STILL_SHOOT_STAT_RVA)<=1 && !rd_prop_u32(0x2439b80) &&
       !rd_prop_u32(PROP_BULB_STATE_RVA) &&
       !load_u8((const void*)(g_env.appfw_base+APPFW_CAP_ACTIVE_FLAG_RVA)) &&
       !rd_prop_u8(PROP_WAIT_FIRST_STILL_RVA) && !(g_env.ssr && g_env.ssr[SSR_OFF_WAIT_FIRST]);
}
static int self_dispatch_window(u64 now){
    return self_due && self_opened && now+180000000ull>=self_due && now<=self_due+900000000ull &&
       __atomic_load_n(&self_token,__ATOMIC_ACQUIRE) && self_free();
}
static u64 self_end_wait(u32 why){
    u64 old=__atomic_exchange_n(&self_token,0ull,__ATOMIC_ACQ_REL);
    if(self_due){
        u32 observed=__atomic_load_n(&self_seen,__ATOMIC_ACQUIRE);
        a1_event(39,observed,__atomic_load_n(&self_diag,__ATOMIC_ACQUIRE),self_conditions());
    }
    if(self_due && why){
        a1_event(36,why,(u32)(old==1),self_delay);
        if(self_hud)uhud_clear_toast();
    }
    self_due=self_begin=0;self_opened=self_hud=self_follow=0;
    return old;
}
static void self_note(u32 reason){
    __atomic_store_n(&self_seen,reason,__ATOMIC_RELEASE);
}
__attribute__((used,noinline)) int a1_self_take(const void *obj,u64 base){
    u64 due=__atomic_load_n(&self_token,__ATOMIC_ACQUIRE);
    if(due<=1 || !obj || base!=g_env.appfw_base ||
       !__atomic_load_n(&a1_self_registered,__ATOMIC_ACQUIRE))return 0;
    const u8 *p=(const u8 *)obj;
    /* Only the simple user-S2 ON leg of sequence_start_self_timer_capture.
       Its OFF, held-BULB, special release, PC, touch, IR and interval
       variants must continue to use their original owner. */
    if(load_u64(p)!=base+0x5020968ull || load_u8(p+0x1c)!=1 ||
       load_u32(p+0x24)!=0 || load_u32(p+0x38)!=0){self_note(2);return 0;}
    u64 now=clock_ns(CLOCK_MONOTONIC);
    if(!now || now+180000000ull<due || now>due+850000000ull){self_note(3);return 0;}
    __atomic_store_n(&self_diag,self_conditions(),__ATOMIC_RELEASE);
    if(rd_prop_u32(PROP_MENU_DRIVE_RVA)!=5 || rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)!=1 ||
       rd_prop_u32(0x245040c)!=1 || !self_free() ||
       rd_prop_u32(PROP_POWER_OFF_RVA) || rd_prop_u32(PROP_SUSPENDING_RVA) ||
       rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,0) || rd_prop_u32_idx(PROP_USB_ACTIVE_FN_RVA,1)){
        self_note(4);return 0;
    }
    /* Transfer this one request to the shutter owner. Never issue a
       command on the sequence thread or keep an object after it returns. */
    if(!__atomic_compare_exchange_n(&self_token,&due,1ull,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return 0;
    self_note(1);return 1;
}
static int self_tick(int press,int s2,u32 sec,u64 now){
    u32 delay=a1_self_seconds();
    u32 registered=__atomic_load_n(&a1_self_registered,__ATOMIC_ACQUIRE);
    if(press && self_due){
        /* Another S2 can cancel a countdown or start a fresh native one.
           Retire the old offer atomically. A consumed offer, old window,
           mode change or foreign owner must not authorize a second shot.
           Only the body may dispatch another sequence 0x410. */
        u32 state=rd_prop_u32(PROP_BULB_STATE_RVA);
        u32 valid=registered && state==1 && now>=self_begin &&
            now<=self_due+900000000ull && delay && delay==self_delay &&
            sec==self_duration && rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)==1 &&
            !g_pc_sent && !g_r_pc_active && !g_r_need_pc_stop && !g_cp_fault_latched;
        u32 gap=now>=self_begin?(u32)((now-self_begin)/1000000ull):~0u;
        u64 prior=self_end_wait(1);
        self_follow=valid && prior!=1;
        a1_event(52,gap,state,(prior==1?2u:prior?1u:0u)|(self_follow<<8));
        if(!self_follow)return 0;
    }
    if(press && !self_due && delay && rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)==1){
        self_begin=now;self_due=now+(u64)delay*1000000000ull;
        self_delay=delay;self_duration=sec;
        self_prev_seen=0;self_note(0);__atomic_store_n(&self_diag,0u,__ATOMIC_RELEASE);
        a1_event(34,delay,sec,registered);
    }
    if(!self_due)return 0;
    if(now<self_begin || now>self_due+900000000ull || self_delay!=delay || self_duration!=sec){
        self_end_wait(2);return 0;
    }
    u32 seen=__atomic_load_n(&self_seen,__ATOMIC_ACQUIRE);
    if(seen!=self_prev_seen){self_prev_seen=seen;a1_event(37,seen,delay,sec);}
    if(!s2 && !self_opened && registered && now+200000000ull<self_due &&
       !rd_prop_u32(PROP_BULB_STATE_RVA) && is_stock_capture_idle()){
        u32 mask,cnt;
        if(read_cp_u32(A1_BUTTON_COUNT+4,&mask) && !mask &&
           read_cp_u32(A1_BUTTON_COUNT,&cnt) && cnt==a1_seq){
            self_opened=1;
            __atomic_store_n(&self_token,self_due,__ATOMIC_RELEASE);
        }
    }
    if(__atomic_load_n(&self_token,__ATOMIC_ACQUIRE)==1){
        u32 cnt,mask;
        int ready=!s2 && registered && self_free() &&
            read_cp_u32(A1_BUTTON_COUNT+4,&mask) && !mask &&
            read_cp_u32(A1_BUTTON_COUNT,&cnt) && cnt==a1_seq;
        a1_event(35,delay,sec,ready);
        self_end_wait(0);
        if(ready)return 1;
        return 0;
    }
    /* A second press may be a native cancellation. Keep its window silent. */
    if(now<self_due && !self_follow){
        u32 left=(u32)((self_due-now+999999999ull)/1000000000ull);
        if(left!=self_hud){
            char s[4]={'S','0','0'+left/10,'0'+left%10};
            uhud_show_toast4(s,0,now,0);self_hud=left;
        }
    }
    return 0;
}
