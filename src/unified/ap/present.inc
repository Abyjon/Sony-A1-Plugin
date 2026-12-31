/* Initial ILCE-1, appFw.so 4.00 ELF RVAs. Each presenter has its own
 * value and reference copies, verified with native snapshots.py replays.
 * Never write Sony PRM, set a stock adjustment, or index a 16-cell array
 * with a logical uid. The render callback calls no property getter. */
typedef struct {
    u32 slot,entry;
    u32 offset[5]; /* first copied value of physical slot 5, relative to self */
} LookScreen;
static const LookScreen look_screens[]={
    {0x4ff1720,0x19f8b70,{0xe44,0x294c,0x104b4}},
    {0x4ff1040,0x19f8b78,{0xe44,0x294c,0x104b4}},
    {0x4ff0fe8,0x19f9c88,{0x1244,0x2414}},
    {0x4ff0f38,0x19f9c90,{0x107c,0x22dc}},
    {0x4ff1930,0x19f9d20,{0x15a4,0x29ac}},
    {0x4fee758,0x19f9d30,{0x2134,0x587c}},
    {0x4ff0ee0,0x19fa218,{0x319c,0xd8f4}},
    {0x4ff0cd0,0x19fa220,{0x52ec,0xb274,0x27a84}},
    {0x4fe8b38,0x19fa228,{0x8ac4,0xd184,0xe4fc,0xfd9c,0x3438c}}
};
static u64 look_snapshot;
static u32 look_enabled,look_mask,look_draws,look_edits,look_last,look_rejects;
static uintptr_t look_base;
#include "fn_edit.inc"
static void look_sync(void){
    const FlUi *u=&g_fl_ui;
    const FlState *s=u->opened?&u->draft:&u->current;
    u32 id=s->selected;
    u64 v=0;
    if(g_fl_ui_published && u->ready && !u->flags && !g_fl_suspended && !g_fl_failed_closed &&
       (id==17 || id==18) && (u->opened || (u->active&3u))){
        const FlLevels *f=&s->look[id-16];
        v=id;
        for(u32 j=0;j<8;j++)v|=(u64)((u8)(f->p[j]+10)&31u)<<(8+5*j);
    }
    __atomic_store_n(&look_snapshot,v,__ATOMIC_RELEASE);
}
static void look_change(u32 uid,u32 field,int value,int accepted){
    if(accepted)__atomic_fetch_add(&look_edits,1,__ATOMIC_RELAXED);
    else __atomic_fetch_add(&look_rejects,1,__ATOMIC_RELAXED);
    __atomic_store_n(&look_last,(uid<<24)|(field<<16)|((u32)accepted<<8)|(u8)value,__ATOMIC_RELEASE);
    look_sync();
}
static uintptr_t look_copy(u8 *self,u32 k){
    const LookScreen *s=&look_screens[k];
    uintptr_t rc=((uintptr_t(*)(void*))(look_base+s->entry))(self);
    u64 v=__atomic_load_n(&look_snapshot,__ATOMIC_ACQUIRE);
    if(!v || !__atomic_load_n(&look_enabled,__ATOMIC_ACQUIRE) || !g_fl_ui_published ||
       g_fl_failed_closed || g_fl_suspended)return rc;
    const u32 scene=__atomic_load_n((const u32 *)(look_base+FL_RVA_SCENE_ID),__ATOMIC_ACQUIRE);
    if(scene!=199 && scene!=198 && scene!=175 && scene!=176 && scene!=699)return rc;
    static const u8 base[8]={0,0,0,1,0,4,3,1};
    int touched=0;
    for(u32 a=0;a<5 && s->offset[a];a++){
        u8 *p=self+s->offset[a];
        /* The change-marker snapshot has extra fields before the columns. */
        u32 back=(k>=6 || (k<2 && a==1))?0x2a4u:0x44u;
        if(*(const u32 *)(p-back)!=5)continue;
        for(u32 j=0;j<8;j++,p+=448){
            *(u32 *)p=(u32)(v>>(8+5*j)&31u)-10u;
            *(u32 *)(p+180)=base[j];
        }
        touched=1;
    }
    if(touched){
        __atomic_fetch_or(&look_mask,1u<<k,__ATOMIC_RELAXED);
        __atomic_fetch_add(&look_draws,1u,__ATOMIC_RELAXED);
    }
    return rc;
}
#define LOOK_FN(N) static uintptr_t look_##N(u8 *p){return look_copy(p,N);}
LOOK_FN(0) LOOK_FN(1) LOOK_FN(2) LOOK_FN(3) LOOK_FN(4)
LOOK_FN(5) LOOK_FN(6) LOOK_FN(7) LOOK_FN(8)
#undef LOOK_FN
static uintptr_t const look_hooks[]={
    (uintptr_t)look_0,(uintptr_t)look_1,(uintptr_t)look_2,
    (uintptr_t)look_3,(uintptr_t)look_4,(uintptr_t)look_5,
    (uintptr_t)look_6,(uintptr_t)look_7,(uintptr_t)look_8
};
__attribute__((used,noinline)) static void look_drop(void){
    __atomic_store_n(&look_enabled,0,__ATOMIC_RELEASE);
    __atomic_store_n(&look_snapshot,0,__ATOMIC_RELEASE);
    if(!look_base || look_base!=g_appfw_base)return;
    for(u32 k=9;k--;){
        const LookScreen *s=&look_screens[k];
        (void)fl_patch_data_ptr(&g_appfw_elf,look_base+s->slot,look_hooks[k],look_base+s->entry,g_no_mprotect);
    }
}
__attribute__((used,noinline)) static int look_install(void){
    if(!g_appfw_base || (g_appfw_base&4095u))return 0;
    if(__atomic_load_n(&look_enabled,__ATOMIC_ACQUIRE))return 1;
    for(u32 k=0;k<9;k++){
        const LookScreen *s=&look_screens[k];
        uintptr_t a=g_appfw_base+s->slot;
        if(a<g_appfw_elf.relro_lo || a+8>g_appfw_elf.relro_hi ||
           __atomic_load_n((const uintptr_t *)a,__ATOMIC_ACQUIRE)!=g_appfw_base+s->entry)return 0;
    }
    look_base=g_appfw_base;
    for(u32 k=0;k<9;k++){
        const LookScreen *s=&look_screens[k];
        if(!fl_patch_data_ptr(&g_appfw_elf,look_base+s->slot,look_base+s->entry,look_hooks[k],g_no_mprotect)){
            look_drop();return 0;
        }
    }
    __atomic_store_n(&look_enabled,1,__ATOMIC_RELEASE);
    return 1;
}
__attribute__((visibility("hidden"))) void look_stats(u32 *v){
    v[0]=__atomic_load_n(&look_mask,__ATOMIC_RELAXED)|
        (__atomic_load_n(&look_enabled,__ATOMIC_ACQUIRE)<<16);
    v[1]=__atomic_load_n(&look_draws,__ATOMIC_RELAXED);
    v[2]=__atomic_load_n(&look_edits,__ATOMIC_RELAXED);
    v[3]=__atomic_load_n(&look_rejects,__ATOMIC_RELAXED);
    v[4]=__atomic_load_n(&look_last,__ATOMIC_ACQUIRE);
    v[5]=__atomic_load_n(&edit_draws,__ATOMIC_RELAXED);
    v[6]=(__atomic_load_n(&edit_merges,__ATOMIC_RELAXED)&65535u)|(__atomic_load_n(&look_applied,__ATOMIC_RELAXED)<<16);
    v[7]=(__atomic_load_n(&pending_levels[0],__ATOMIC_ACQUIRE)&255u)|
         ((__atomic_load_n(&pending_levels[1],__ATOMIC_ACQUIRE)&255u)<<8);
}
