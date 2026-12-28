/* ILCE-1 4.00 only. Owner thread. 0 half, 1 AF activation, 2 both. */
extern unsigned ext_trigger;
__attribute__((noinline,used)) static int ext_accept(u32 mode,int half,int af,int shutter_af){
    return (half && (mode!=1 || shutter_af)) || (af && mode!=0);
}
static int ext_gate(int half,int af){
    /* On is zero, as confirmed by native AF w/ Shutter options 2030 and 2031.
       Normal combined mode avoids touching the extra property. */
    int shutter_af=0;
    if(half && ext_trigger==1 && !g_test_mode && g_env.appfw_base) {
        const volatile u32 *p=(const volatile u32 *)(g_env.appfw_base+0x7252830u);
        shutter_af=__atomic_load_n(p,__ATOMIC_ACQUIRE)==0u;
    }
    return ext_accept(ext_trigger,half,af,shutter_af);
}
void ext_restore_pc(u32 ms,u32 on){
    if (uprecap_is_busy())return;
    g_target_win_ms=normalize_win_ms(ms);
    g_enabled=!!on;
}
