/* FL2 / FL3 private edits survive Fn navigation even when the Sony
 * selection transaction is discarded. One atomic record per look.
 * Low 8 bits mark touched fields, then eight 5-bit values and a serial. */
static u64 pending_levels[2];
static u32 look_applied;
static u32 edit_draws,edit_draw_busy,edit_merges;
static u64 edit_next_sync;
static void capture_levels(u32 id,u32 field){
    if((id!=17 && id!=18) || !g_fl_ui.opened || g_fl_ui.draft.selected!=id)return;
    u64 *p=pending_levels+id-17,old=__atomic_load_n(p,__ATOMIC_ACQUIRE);
    u32 mask=field<8 ? 1u<<field : 255u;
    do{
        u64 value=((old+(1ull<<48))&0xffff000000000000ull)|(old&0x0000ffffffffffffull)|mask;
        for(u32 j=0;j<8;j++)if(mask&(1u<<j)){
            unsigned shift=8+5*j;
            u64 n=(u64)(g_fl_ui.draft.look[id-16].p[j]+10)&31u;
            value=(value&~(31ull<<shift))|(n<<shift);
        }
        if(__atomic_compare_exchange_n(p,&old,value,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED))break;
    }while(1);
}
static void blend_levels(FlState *s,u32 k,u64 v){
    for(u32 j=0;j<8;j++)if(v&(1u<<j))
        s->look[k].p[j]=(int8_t)((int)((v>>(8+5*j))&31u)-10);
}
static void restore_draft_levels(void){
    if(!g_fl_ui.opened || !g_fl_ui.ready || g_fl_ui.flags || g_fl_ui.opened==FL_RESTORE)return;
    for(u32 i=0;i<2;i++){
        u64 v=__atomic_load_n(pending_levels+i,__ATOMIC_ACQUIRE);
        if(v&255u)blend_levels(&g_fl_ui.draft,i+1,v);
    }
}
/* The tail of the A1 cursor setup at ELF RVA 0x17c75dc calls these two
 * functions with the same cursor. Publish its existing context without
 * stepping it, selecting a look or calling an ordinary parameter setter. */
extern void look_invalidate(void);
__attribute__((used,noinline)) static int refresh_field(void *self){
    if(!self || !g_appfw_base || !g_fl_ui_published || g_fl_suspended || g_fl_failed_closed ||
       !__atomic_load_n(&look_enabled,__ATOMIC_ACQUIRE) ||
       __atomic_load_n((const u32 *)(g_appfw_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE)!=199 ||
       *(const u32 *)(g_appfw_base+0x17c48fc)!=0xa9bf7bfdu ||
       *(const u32 *)(g_appfw_base+0x17c6e44)!=0xa9b37bfdu ||
       __atomic_exchange_n(&edit_draw_busy,1u,__ATOMIC_ACQUIRE))return 0;
    u8 *cur=(u8*)self+0x190;
    u32 key=((fl_detail_field_fn)(g_appfw_base+0x17c48fc))(cur);
    int ok=key>=16 && key<=31;
    if(ok){
        ((void(*)(void*,u32))(g_appfw_base+0x17c6e44))(cur,key);
        __atomic_fetch_add(&edit_draws,1u,__ATOMIC_RELAXED);
        look_invalidate();
    }
    __atomic_store_n(&edit_draw_busy,0u,__ATOMIC_RELEASE);
    return ok;
}
