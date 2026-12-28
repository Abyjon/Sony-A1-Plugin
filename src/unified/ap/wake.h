/* RT913. Keep explicit Fn input separate from the physical FL carrier.
 * Only owner standby can touch CP or change the published registry. */
static int fn_page(u32 v){return v==175 || v==176 || v==198;}
static u32 fn_scene(void){
    return __atomic_load_n((const volatile u32 *)(g_appfw_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE);
}
static void wake_clear(u32 why){
    if(!__atomic_exchange_n(&early.ticket,0u,__ATOMIC_ACQ_REL))return;
    if(why)++resume_log.lost;
    resume_log.reason=why;
    g_fl_diag_dirty=1;
}
static int wake_matches(void){
    const FlUi *a=&g_fl_ui;
    u32 t=__atomic_load_n(&early.ticket,__ATOMIC_ACQUIRE);
    return t && a->ready && a->opened==FL_FN && a->ticket==t &&
           a->draft.selected==early.uid && a->flags==FL_SLEEP &&
           a->epoch==early.epoch && early.mode==fl_cur_movie() &&
           fl_cb_get_stock()==early.raw;
}
static u32 wake_view(u32 stock){
    const FlUi *a=&g_fl_ui;
    if(!fn_page(fn_scene()) || fl_compute_flags())return stock;
    if(wake_matches())return early.uid;
    if(stock==5 && a->movie==fl_cur_movie() && (a->active&8u) &&
       fl_valid(a->active) && fl_index(a->current.selected)==(int)(a->active&3u))
        return a->current.selected;
    return stock;
}
static u32 wake_queue(u32 uid){
    FlUi *a=&g_fl_ui;
    u32 scene=fn_scene(),raw=fl_cb_get_stock();
    if(early.ticket){wake_clear(2);fl_forget_preview();}
    if(!fn_page(scene) || raw>=16 || uid>18 || uid==16 || a->opened ||
       a->flags!=FL_SLEEP || fl_compute_flags() || g_fl_suspended)return 0;
    /* A real cancellable ticket, without opening the live status gate.
       Ordinary choices supersede an earlier FL2/FL3 as well. */
    FlUi temp=*a;
    fl_status(&temp,0);
    if(!fl_begin(&temp,FL_FN))return 0;
    a->ticket=temp.ticket;a->opened=FL_FN;a->draft=a->current;
    a->draft.selected=uid;
    g_fl_native.picked=temp.ticket;
    early.uid=uid;early.mode=fl_cur_movie();early.raw=raw;early.epoch=a->epoch;
    early.scene=scene;early.idle=0;
    ++resume_log.queued;resume_log.uid=uid;resume_log.scene=scene;
    fl_icon_state(&g_fl_view,uid);
    __atomic_store_n(&early.ticket,temp.ticket,__ATOMIC_RELEASE);
    g_fl_diag_dirty=1;
    return 1;
}
/* Reject missing, partially rebuilt or foreign maps. A single 451 value
 * reverted to the exact stock parent can be restored with one checked CAS.
 * Never allocate/remove a node here and never change the Sony template. */
static int wake_registry(void){
    if(!g_fl_ui_published)return 1;
    FlStdMap *s=(FlStdMap *)(g_appfw_base+FL_RVA_DICT_SETTING);
    FlStdMap *o=(FlStdMap *)(g_appfw_base+FL_RVA_DICT_OPT);
    FlStdMap *p=(FlStdMap *)(g_appfw_base+FL_RVA_DICT_PARENT);
    FlRbNode *main=fl_rb_find(s,FL_KEY),*anchor=fl_rb_find(s,FL_OWNER);
    if(!main || !anchor || anchor->val64!=(uintptr_t)&g_fl_view.anchor)goto bad;
    for(u32 i=0;i<3;i++){
        FlRbNode *opt=fl_rb_find(o,FL_X2+i),*par=fl_rb_find(p,FL_X2+i);
        if(!opt || !par || opt->val64!=(uintptr_t)&g_fl_view.rows[i==2?0:6+i] ||
           par->val32!=(i==2?FL_KEY:FL_OWNER))goto bad;
    }
    uintptr_t want=(uintptr_t)&g_fl_view.parent;
    if(__atomic_load_n(&main->val64,__ATOMIC_ACQUIRE)!=want){
        uintptr_t before=g_appfw_base+FL_RVA_CL_PARENT_ROW;
        if(!__atomic_compare_exchange_n(&main->val64,&before,want,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            goto bad;
        ++resume_log.rebound;
    }
    ++resume_log.reg_ok;
    return 1;
bad:
    ++resume_log.foreign;
    return 0;
}
