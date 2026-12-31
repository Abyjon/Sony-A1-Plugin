/* One owner. The CP reports only *consumed* DOWN edges. A raw AP S2 level
   alone never requests a PC exposure. Keep the first physical UP paired
   even if the timer expires, the menu changes or the mode is switched. */
static u32 a1_armed,a1_seq,a1_arm_ticks,a1_line_errors,a1_owned_bus;
static u64 a1_scan_at,a1_fail_until;
/* Only accept a down edge acknowledged by the paired shutter handler.
   A raw AP level is insufficient and is never converted into a capture. */
static u32 a1_wait_key,a1_wait_sec,a1_wait_drive,a1_wait_delay;
static u64 a1_wait_at;
#define A1_BULB_AF (A1_BUTTON_CTRL+8u)
#define A1_BULB_AF_TAG 0x53464142u
static u32 a1_af_pending;
static void a1_af_finish(void){
    if(!a1_af_pending)return;
    u32 v;
    if(!read_cp_u32(A1_BULB_AF,&v))return;
    /* 0 = paired request suppressed after release. The CP may instead
       acknowledge a retained physical S1 or report a guarded pass-through. */
    u32 route=v==0?1u:v==A1_BULB_AF_TAG?0u:
        (v>=0x53464201u && v<=0x53464204u)?v-0x53464200u+1u:~0u;
    if(route==~0u || (v && !swap30(A1_BULB_AF,v,0)))return;
    a1_af_pending=0;
    a1_event(47,route==1 || route==2,a1_seq,route);
}
static void a1_disarm(void){
    a1_wait_key=0;a1_wait_at=0;
    a1_arm_ticks=0;
    if(a1_armed){
        if(!ubus_dma_is_ready() && !cp_dma_setup())return;
        a1_af_finish();
        if(!same30(A1_BUTTON_CTRL,0) && !swap30(A1_BUTTON_CTRL,A1_BUTTON_TAG,0)){
            a1_armed=2;return;
        }
        a1_armed=0;
    }
    if(a1_owned_bus && !uai_needs_dma_bus())cp_dma_teardown();
    a1_owned_bus=0;
}
static int a1_arm(u64 now){
    if(now<a1_fail_until || !g_cp_installed || g_cp_fault_latched || g_state!=ST_IDLE ||
       g_pc_sent || g_r_pc_active || g_r_need_pc_stop || !is_stock_capture_idle())return 0;
    if(actual){finish12();if(actual)return 0;}
    if(!ubus_dma_is_ready()){
        if(!cp_dma_setup())return 0;
        a1_owned_bus=1;
    }
    if(!same30(A1_BUTTON_SITE,A1_BUTTON_PATCH)|| !same30(PRECAP_CTRL_VA,PRECAP_MAGIC) ||
       !same30(PRECAP_CMD_VA,0)|| !same30(A1_BUTTON_COUNT+4,0)|| !same30(A1_BULB_AF,0) ||
       !read_cp_u32(A1_BUTTON_COUNT,&a1_seq) || !swap30(A1_BUTTON_CTRL,0,A1_BUTTON_TAG)){
        /* A failed readback can follow a successful command. Reconcile before retrying. */
        a1_armed=2;a1_disarm();a1_fail_until=now+1000000000ull;
        a1_event(16,0,0,0);return 0;
    }
    a1_armed=1;a1_line_errors=0;a1_scan_at=0;
    a1_event(15,a1_seq,a1_bulb_choice,0);
    return 1;
}
static int a1_edges(u64 now,int s2){
    u32 v;
    if(a1_armed!=1)return -1;
    if(!s2 && now<a1_scan_at && a1_scan_at-now<=20000000ull)return 0;
    a1_scan_at=now+20000000ull;
    if(!read_cp_u32(A1_BUTTON_COUNT,&v))return ++a1_line_errors>=3?-1:0;
    a1_line_errors=0;
    u32 delta=v-a1_seq;
    if(!delta)return 0;
    a1_seq=v;
    return delta==1?1:2;
}

