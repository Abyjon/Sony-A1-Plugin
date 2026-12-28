/* RT907, adapter for the published parent and its aliases. This owns no
 * alternate settings. The ordinary UI ticket remains the cancellation key. */
static u32 menu_locks(void){
    return (fl_cb_locked()!=0) | ((u32)(fl_cb_fl_locked()!=0)<<1);
}
static void clear_choice(u32 why){
    if(!choice.ticket)return;
    choice.ticket=0;
    if(why){++action.dropped;action.reason=why;}
    g_fl_diag_dirty=1;
}
static void note_wait(u32 locks,u32 flags){
    if(!choice.waiting){
        choice.waiting=1;choice.since=elapsed_ms;
        ++action.held;g_fl_diag_dirty=1;
    }
    action.locks|=locks;action.flags|=flags;
}
static u32 menu_route(u32 uid,u32 key,u32 by_id){
    FlUi *a=&g_fl_ui;
    if(!g_fl_ui_published || g_fl_suspended || g_fl_failed_closed ||
       !a->ready || (!g_wake_pending && !g_fl_cp_installed) || g_fl_bridge.queue.closed ||
       __atomic_exchange_n(&routing,1u,__ATOMIC_ACQUIRE))return 0;
    if(fn_page(fn_scene())){
        if(uid==5)++resume_log.ordinary;
        if(uid==17 || uid==18){
            if(by_id)++resume_log.by_key;else ++resume_log.by_value;
        }
        resume_log.last_key=key;g_fl_diag_dirty=1;
    }
    if(g_wake_pending){
        u32 queued=wake_queue(uid);
        __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
        return queued;
    }
    u32 result=0;
    clear_choice(1);
    retry.uid=0;
    if(uid!=17 && uid!=18){
        result=by_id?fl_select(key):fl_set(uid);
        goto done;
    }
    u32 mode=fl_cur_movie(),flags=fl_compute_flags(),raw=fl_cb_get_stock();
    u32 locks=menu_locks();
    ++action.calls;action.uid=uid;action.ticket=0;action.reason=0;
    action.scene=__atomic_load_n((const volatile u32 *)(g_appfw_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE);
    action.flags=flags|a->flags;action.locks=locks;g_fl_diag_dirty=1;
    if(raw>=16 || a->flags || (flags&~FL_BURST) || a->opened==FL_RESTORE)goto done;
    u32 wait=locks || flags;
    if(wait){
        /* No physical change, UIPC or card operation while locked. fl_input
         * can still cancel this ticket on back, half, mode or abort. */
        if(!a->opened && !fl_begin(a,FL_FN))goto done;
        if(!fl_pick(a,a->ticket,uid))goto done;
        g_fl_native.picked=a->ticket;
        fl_icon_state(&g_fl_view,uid);
    }else if(!(by_id?fl_select(key):fl_set(uid)))goto done;
    if(!a->opened || a->draft.selected!=uid)goto done;
    choice.uid=uid;choice.mode=mode;choice.epoch=a->epoch;choice.raw=wait?raw:5;
    choice.waiting=choice.at_idle=0;choice.unbound=wait;
    action.ticket=a->ticket;
    if(wait)note_wait(locks,flags);
    __atomic_store_n(&choice.ticket,a->ticket,__ATOMIC_RELEASE);
    result=1;
done:
    if(!result && (uid==17 || uid==18)){
        ++action.dropped;action.reason=2;
        if(a->opened && !a->flags)fl_discard_preview();
    }
    __atomic_store_n(&routing,0u,__ATOMIC_RELEASE);
    return result;
}
static u32 fl_menu_select(u32 key){return menu_route(fl_uid(key),key,1);}
static u32 fl_menu_set(u32 uid){return menu_route(uid,uid,0);}
/* Only the hidden owner (1481) reduces both film rows to 5. A scalar echo
 * here cannot override an explicit logical pick on this same Fn ticket.
 * Real FL (451/1930) and a new ticket always keep their normal semantics. */
static u32 fl_anchor_set(u32 uid){
    FlUi *a=&g_fl_ui;
    if(uid==5 && g_fl_ui_published && !g_fl_suspended && !g_fl_failed_closed &&
       a->ready && a->opened && fn_page(fn_scene()) &&
       (a->draft.selected==17 || a->draft.selected==18)){
        u32 t=__atomic_load_n(&choice.ticket,__ATOMIC_ACQUIRE);
        if(g_wake_pending?wake_matches():
           (t && t==a->ticket && choice.uid==a->draft.selected && fn_page(action.scene) &&
            !choice.at_idle && a->epoch==choice.epoch && fl_cur_movie()==choice.mode &&
            fl_cb_get_stock()==choice.raw)){
            ++resume_log.alias_echo;g_fl_diag_dirty=1;return 1;
        }
    }
    return fl_menu_set(uid);
}

/* Called on the normal owner, before fl_status can discard a valid draft.
 * An explicit cancellation clears opened. Never recreate a cancelled ticket.
 * A transient capture flag may suspend confirmation but cannot enable it. */
static int prepare_choice(u32 scene,u32 flags,u32 mode){
    FlUi *a=&g_fl_ui;
    u32 token=__atomic_load_n(&choice.ticket,__ATOMIC_ACQUIRE);
    if(!token)return 0;
    if(!a->opened || a->ticket!=token || a->draft.selected!=choice.uid ||
       a->epoch!=choice.epoch || !a->ready){clear_choice(3);return 0;}
    u32 raw=fl_cb_get_stock(),standby=fl_is_standby_scene(scene);
    if(raw!=choice.raw){
        clear_choice(4);
        /* The existing cancellation path also handles leaving the family. */
        if(raw!=5 && standby && !flags){deferred_ticket=token;return 0;}
        fl_forget_preview();g_dial.valid=0;return 0;
    }
    if(mode!=choice.mode || flags&~FL_BURST ||
       (!standby && (choice.at_idle || (choice.waiting && action.scene!=scene &&
                         !(fn_page(action.scene) && fn_page(scene))))) ||
       (choice.waiting && (u32)(elapsed_ms-choice.since)>=500u)){
        clear_choice(mode!=choice.mode?5:flags&~FL_BURST?6:!standby?7:8);
        fl_discard_preview();g_dial.valid=0;
        return 0;
    }
    if(standby)choice.at_idle=1;
    /* Preserve only this draft across the rising AND falling edge. Other
       status changes still go through the original cancellation logic. */
    if(!(a->flags&~FL_BURST))a->flags=flags;
    u32 locks=menu_locks();
    if(flags || locks || (standby && !idle_boundary())){
        note_wait(locks,flags);
        g_dial.valid=0;
        return 1;
    }
    if(!standby)return 0;
    if(choice.unbound){
        if(!fl_select(choice.uid==17?FL_X2:FL_X3) || fl_cb_get_stock()!=5){
            clear_choice(9);fl_discard_preview();return 1;
        }
        choice.unbound=0;choice.raw=5;
    }
    if(choice.waiting){++action.resumed;choice.waiting=0;}
    deferred_ticket=token;
    return 0;
}
