/* RT903, still / movie owner. The only persistent payload is a standard
 * FlRecord. selected=5 also means 'keep the native selection at startup'. */
static u32 deferred_ticket;
static FlState pending_look;
static int idle_boundary(void){
    return !g_fl_suspended && !g_wake_pending && g_fl_cp_installed &&
           g_fl_ui_published && !g_fl_failed_closed && !uprecap_is_busy() &&
           !fl_rd_prop_u32(FL_RVA_PROP_WAIT_FIRST) &&
           !fl_rd_prop_u32(FL_RVA_PROP_WAIT_MODE_TR) &&
           !fl_rd_prop_u32(FL_RVA_PROP_MODE_TR_STAT) &&
           (g_test_mode || (fl_rd_prop_u32(FL_RVA_PROP_SYSTEM_MODE)==2 ||
                            fl_rd_prop_u32(FL_RVA_PROP_SYSTEM_MODE)==3));
}
static void remember_exit(void){
    FlUi *a=&g_fl_ui;
    if(a->opened || a->flags || !a->ready || !a->generation || !a->epoch ||
       (a->active&8u) || a->current.selected==5 || shelved || g_wake_pending ||
       a->first>=~0u-a->generation-1u)return;
    a->current.selected=5;
    fl_cancel(a);
    ++a->generation;
    ++health.neutral;
    __atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
    g_fl_diag_dirty=1;
}
/* Once an edge is accepted, do not feed the logical value back through
 * relative dial routing. Stock setters receive only physical cell 5. */
static int apply_state(const FlState *desired,u32 movie){
    FlUi *a=&g_fl_ui;
    if(a->opened || !a->ready || a->flags || !idle_boundary() || movie!=fl_cur_movie())return FL_BUSY;
    if(fl_index(desired->selected)<0 || fl_cb_locked() || fl_cb_fl_locked())return FL_REJECT;
    u32 old=fl_cb_get_stock();
    if(old>=16)return FL_REJECT;
    if(old!=5){
        fl_cb_set_stock(5);
        if(fl_cb_get_stock()!=5){health.last_phase=1;return FL_REJECT;}
        ++health.raw_restore;
    }
    u32 id=fl_begin(a,FL_RESTORE);
    int rc=FL_REJECT;
    if(id){
        a->draft=*desired;
        if(fl_cb_get_stock()==5 && movie==fl_cur_movie())rc=fl_commit(a,id,movie,1,&g_fl_ops);
    }
    if(rc!=FL_OK){
        fl_cancel(a);
        if(old!=5 && fl_cb_get_stock()==5 && rc!=FL_UNKNOWN)fl_cb_set_stock(old);
        if(rc==FL_UNKNOWN || !a->ready){fl_quarantine();return FL_UNKNOWN;}
    }
    fl_forget_preview();
    fl_dial_sync(&g_dial,fl_cb_get_stock());
    g_fl_diag_dirty=1;
    return rc;
}
static void queue_edge(u32 scene,u32 raw,const FlState *s,u64 now){
    if(!g_fl_ui.ready || g_fl_ui.opened || fl_index(s->selected)<0 || g_fl_failed_closed)return;
    retry.uid=s->selected;retry.raw=raw;retry.epoch=g_fl_ui.epoch;retry.ticket=g_fl_ui.ticket;
    retry.mode=fl_cur_movie();retry.scene=scene;retry.due=now+60000000ull;
    pending_look=*s;
    fl_dial_sync(&g_dial,raw);
}
static int replay_edge(u32 scene,u32 flags,u64 now){
    if(!retry.uid)return 0;
    if(flags || retry.scene!=scene || g_fl_ui.opened || g_fl_ui.ticket!=retry.ticket ||
       retry.epoch!=g_fl_ui.epoch || retry.mode!=fl_cur_movie() || fl_cb_get_stock()!=retry.raw ||
       now>retry.due+500000000ull){
        retry.uid=0;return 0;
    }
    if(now<retry.due || !idle_boundary())return 1;
    u32 target=retry.uid;
    retry.uid=0;
    ++health.retry_count;
    int rc=apply_state(&pending_look,retry.mode);
    if(rc==FL_OK){
        ++health.retry_ok;
        ++g_fl_commits_ok;
        __atomic_store_n(&g_fl_save_dirty,1u,__ATOMIC_RELEASE);
    }else fl_fault(5,rc,retry.raw,target);
    g_fl_diag_dirty=1;
    return 1;
}
static int card_restore(u64 now){
    FlUi *a=&g_fl_ui;
    if(g_fl_loaded_sd || a->epoch || a->generation || a->opened || !a->ready ||
       now<card_due || !idle_boundary())return 0;
    card_due=now+250000000ull;
    if(!fl_pick_card_drive())return 0;
    ++health.card_attempts;
    ++card_tries;
    FlUi copy=*a;
    g_fl_diag_dirty=1;
    if(!fl_load(&copy,&g_fl_storage) || !copy.opened || !copy.ticket){
        health.card_result=2;
        if(card_tries>=3)g_fl_loaded_sd=1;
        return 0;
    }
    if(a->opened || a->epoch || a->generation)return 0;
    u32 original_base=a->first;
    a->first=copy.first;
    health.card_uid=copy.draft.selected;
    if(copy.draft.selected==5){
        a->current=copy.draft;
        fl_cancel(a);
        g_fl_loaded_sd=1;health.card_result=3;return 0;
    }
    int rc=apply_state(&copy.draft,fl_cur_movie());
    if(rc==FL_OK){
        g_fl_loaded_sd=1;health.card_result=1;++g_fl_commits_ok;
    }else{
        a->first=original_base;
        health.card_result=rc==FL_BUSY?4:rc==FL_UNKNOWN?6:5;
        if(rc==FL_UNKNOWN || card_tries>=3)g_fl_loaded_sd=1;
        if(rc!=FL_BUSY)fl_fault(6,rc,fl_cb_get_stock(),copy.draft.selected);
    }
    return 1;
}
static int sync_mode(u64 now){
    FlUi *a=&g_fl_ui;
    if(!a->ready || a->opened || a->flags || retry.uid)return 0;
    u32 movie=fl_cur_movie();
    int active=(a->active&8u)!=0;
    if(active)shelved=0;
    if((!shelved && (!active || a->movie==movie)) || fl_index(a->current.selected)<0){
        mode_tries=0;mode_due=0;return 0;
    }
    if(shelved && fl_cb_get_stock()!=5){shelved=0;return 0;}
    u32 key=(a->active&~1u)|movie;
    if(mode_key!=key){mode_key=key;mode_tries=0;mode_due=0;}
    if(mode_tries>=3)return 0;
    if(now<mode_due || !idle_boundary())return 1;
    FlState s=a->current;
    int rc=apply_state(&s,movie);
    health.mode_rc=(u32)rc;
    if(rc==FL_OK){
        ++health.mode_sync;mode_tries=0;mode_due=0;shelved=0;
    }else{
        ++mode_tries;
        mode_due=now+150000000ull;
        if(rc!=FL_BUSY)fl_fault(7,rc,fl_cb_get_stock(),s.selected);
    }
    g_fl_diag_dirty=1;
    return 1;
}
