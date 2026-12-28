/* Extended diagnostics retain the previous 108-byte prefix. */
static struct {
    u32 busy,cancelled,errors,source,rc,raw,target,event_ms,writes,failures,stage,io_rc,tries,pending_gen,boot_menu_ms,boot_ui_ms,pb_mask,pb_calls,pb_draw,pb_last,double_steps;
} evt;
static struct {
    u32 mode,rec_stat,rec_state,stopped,mode_sync,card_attempts,card_result,card_uid,wakes,raw_restore,retry_count,retry_ok,last_phase,last_mismatch,mode_rc,neutral;
} health;
static struct {
    u32 uid,raw,epoch,ticket,mode,scene;
    u64 due;
} retry;
static u64 card_due,mode_due;
static u32 mode_tries,mode_key,card_tries,shelved;
static u64 first_ns,save_due,save_floor;
static u32 elapsed_ms,armed;
/* RT907: counters are separate from the last hard fault and never change
 * the representation of existing RT903 fields. */
static struct {
    u32 calls,held,resumed,dropped,accepted,uid,scene,locks,flags,ticket,reason;
    u32 fade_sent,fade_ok,fade_fail,fade_request,fade_value;
} action;
static struct {
    u32 ticket,uid,mode,epoch,raw,waiting,since,unbound,at_idle;
} choice;
static u32 routing;
/* RT913. One cancellable Fn choice while the CP owner is still asleep. */
static struct {
    u32 ticket,uid,raw,mode,epoch,scene,idle,since;
} early;
static struct {
    u32 queued,adopted,lost,reason,uid,scene,reg_ok,rebound,foreign;
    u32 by_key,by_value,ordinary,last_key,late,base,imported,write_gen;
    u32 alias_echo,wake_busy;
} resume_log;
static FlState fl23_at_publish;
static u32 changed,edit_ticket,edits;
static void note_edit(u32 t,u32 uid,u32 mask){
    int k=fl_index(uid);
    if(k<0 || g_fl_sd_saves)return;
    if(t!=edit_ticket){edit_ticket=t;edits=0;}
    edits|=mask<<(8*k);
}
static struct {
    u32 mask,binds,turns,refresh,lost,rejects;
    u32 error_src,error_rc,error_target,error_ms,fade_expected,fade_seen,request,rollback;
} rotation;
static void fl_fault(u32 source,int rc,u32 raw,u32 target){
    if(rc==FL_BUSY)++evt.busy;
    else if(source==3)++evt.cancelled;
    else {rotation.error_src=source;rotation.error_rc=(u32)rc;rotation.error_target=target;rotation.error_ms=elapsed_ms;++evt.errors;__atomic_fetch_add(&g_fl_commits_err,1u,__ATOMIC_RELAXED);}
    evt.source=source;evt.rc=(u32)rc;evt.raw=raw;evt.target=target;
    evt.event_ms=elapsed_ms;g_fl_diag_dirty=1;
}
static int io_failure(u32 stage,i32 code){
    evt.stage=stage;evt.io_rc=(u32)code;return 0;
}
/* Same polynomial, same input and output checks on both sides of the UXC
 * copy. Replace the bit loop on the two 10 MB scans. */
u32 __wrap_fl_crc(const void *p,size_t n){
    static const u32 table[256]={
#include "crc.inc"
    };
    const u8 *buf=p;
    u32 c=~0u;
    while(n--)c=table[(c^*buf++)&255]^(c>>8);
    return ~c;
}
