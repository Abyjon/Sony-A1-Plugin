/* CP_FLAG 3 is private to this build. The original command retains its
   timing, epoch and low three flags. Do not alter the camera's AF setting. */
extern u32 ext_trigger;
static u32 a1_af_phase;
__attribute__((used,noinline)) static u32 a1_focus_flags(u32 mode,u32 v){
    if((mode==CP_CMD_HOLD || mode==CP_CMD_COMMIT) && g_card_mode && !g_test_mode &&
       g_env.appfw_base && rd_prop_u32(0x2442fc8)==1 && rd_prop_u32(0x2442e88)==2)
        return v|8u;
    return v&~8u;
}
__attribute__((used,noinline)) static void a1_af_snapshot(u32 phase,int half,int af,int s2){
    a1_af_phase=phase;
    if(!g_card_mode || g_test_mode || !g_env.appfw_base)return;
    u32 v[]={g_round_epoch,phase,half,af,s2,ext_trigger,rd_prop_u32(0x2442fc8),
        rd_prop_u32(0x2442e88),rd_prop_u32(0x243a3f0),rd_prop_u32(0x243a3a0)};
    lock_acq();log_append(0x7501,v,sizeof v);lock_rel();
}

