/* Only the owner can send a preview. Avoid a write per detent, and
 * never perform card I/O here or while the menu is open. */
static u32 settle_edits,settle_ticket;
static u64 settle_at;
static void preview_levels(u32 scene,u32 flags,u64 now){
    FlUi *a=&g_fl_ui;
    u32 count=__atomic_load_n(&look_edits,__ATOMIC_ACQUIRE);
    u32 id=a->draft.selected;
    if(scene!=199 || flags || !a->opened || !a->ticket || !a->ready || a->flags ||
       (id!=17 && id!=18) || a->opened==FL_RESTORE || g_fl_suspended ||
       !(__atomic_load_n(pending_levels+id-17,__ATOMIC_ACQUIRE)&255) ||
       g_fl_failed_closed || g_wake_pending || !g_fl_ui_published || shelved || retry.uid){
        settle_at=0;return;
    }
    if(!settle_at || count!=settle_edits || a->ticket!=settle_ticket){
        settle_ticket=a->ticket;settle_edits=count;settle_at=now+120000000ull;return;
    }
    if(now<settle_at || !idle_boundary() || menu_locks() || fl_cb_get_stock()!=5 ||
       __atomic_exchange_n(&routing,1u,__ATOMIC_ACQUIRE))return;
    if(a->opened && a->ticket==settle_ticket && fn_scene()==199 && a->draft.selected==id &&
       count==__atomic_load_n(&look_edits,__ATOMIC_ACQUIRE) && !fl_compute_flags()){
        int rc=fl_input(settle_ticket,FL_ACCEPT,fl_cur_movie(),1);
        if(rc==FL_OK){
            if(edit_ticket==settle_ticket)changed|=edits;
            if(choice.ticket==settle_ticket){++action.accepted;clear_choice(0);}
            ++g_fl_commits_ok; __atomic_fetch_add(&look_applied,1u,__ATOMIC_RELAXED);
            __atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
            g_fl_diag_dirty=1;
        }else if(rc==FL_UNKNOWN || !a->ready)fl_quarantine();
        settle_at=now+400000000ull;
    }
    __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
}
/* Owner only. Merge pending fields after any alias selection is resolved.
 * If the current rendering needs changing, use the original validated
 * transaction with its normal rollback and busy gates. No storage in keys. */
static void finish_levels(u32 scene,u32 flags,u64 now){
    FlUi *a=&g_fl_ui;
    u64 v[2]={__atomic_load_n(pending_levels,__ATOMIC_ACQUIRE),
              __atomic_load_n(pending_levels+1,__ATOMIC_ACQUIRE)};
    if(!((v[0]|v[1])&255) || flags || a->flags || a->opened || !a->ready ||
       !fl_is_standby_scene(scene) || !idle_boundary() || retry.uid || menu_locks() ||
       shelved || g_fl_failed_closed || !g_fl_ui_published ||
       now<edit_next_sync || a->first>=~0u-a->generation-1u ||
       __atomic_exchange_n(&routing,1u,__ATOMIC_ACQUIRE))return;
    if(a->opened || fn_scene()!=scene || !idle_boundary())goto out;
    FlState desired=a->current;
    u32 diff=0;
    for(u32 i=0;i<2;i++){
        blend_levels(&desired,i+1,v[i]);
        for(u32 j=0;j<8;j++)if(desired.look[i+1].p[j]!=a->current.look[i+1].p[j])diff|=1u<<i;
    }
    if(diff){
        u32 id=desired.selected;
        if((a->active&8u) && (id==17 || id==18) && (diff&(1u<<(id-17)))){
            if(fl_cb_get_stock()!=5 || fl_cur_movie()!=a->movie)goto out;
            edit_next_sync=now+400000000ull;
            if(apply_state(&desired,a->movie)!=FL_OK)goto out;
            ++g_fl_commits_ok;
        }else{
            a->current=desired;fl_cancel(a);++a->generation;
        }
    }
    for(u32 i=0;i<2;i++)if(v[i]&255){
        changed|=((u32)v[i]&255)<<(8*(i+1));
        u64 seen=v[i];
        __atomic_compare_exchange_n(pending_levels+i,&seen,v[i]&0xffff000000000000ull,
                                    0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
    __atomic_fetch_add(&edit_merges,1u,__ATOMIC_RELAXED);
    __atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
    g_fl_diag_dirty=1;
out:
    __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
}
