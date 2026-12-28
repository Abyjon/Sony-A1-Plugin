/* ILCE-1 4.00 only. RAM data pointers. Never write Sony executable pages.
 * Layouts derived from appFw's 13 content-information display methods.
 * Only used after the extended image view is live. No shooting-state lookup. */
typedef struct {
    u32 slot,entry,check,translate,tr_crc,tr_size,tree,widget,model,pre,post,finish,body,flag,notify;
} FlDisplay;
static const FlDisplay layouts[]={
#include "presenters.inc"
};
static u32 pb_live;
typedef uintptr_t (*PbOne)(void *);
typedef uintptr_t (*PbTwo)(void *,uintptr_t);
static inline uintptr_t pb_ptr(const void *p,u32 k){return *(const uintptr_t *)((const u8*)p+k);}
static inline u32 pb_u(const u8 *p,u32 k){return *(const volatile u32 *)(p+k);}
static void pb_icon(const FlDisplay *d,u8 *s){
    if(!__atomic_load_n(&pb_live,__ATOMIC_ACQUIRE)||!g_fl_ui_published||g_fl_suspended||g_fl_failed_closed)return;
    const u8 *m=s+d->model;
    u32 side=pb_u(m,0x4740);
    if(side>1)return;
    u32 off=side?0x30fc:0xd5c;
    u32 n=pb_u(m,off+4);
    __atomic_fetch_add(&evt.pb_calls,1,__ATOMIC_RELAXED);
    evt.pb_last=n;
    if(m[off]!=1 || (n!=22 && n!=23))return;
    uintptr_t tree=pb_ptr(s,d->tree);
    if(!tree || (tree&7))return;
    uintptr_t view=pb_ptr((void *)tree,d->widget);
    if(!view || (view&3))return;
    u32 *v=(u32 *)view;
    if(v[15]!=~0u)return;
    v[18]=0x02066025; v[19]=1;
    __atomic_store_n(v+15,n==22?0x02004040u:0x02004047u,__ATOMIC_RELEASE);
    __atomic_fetch_add(&evt.pb_draw,1,__ATOMIC_RELAXED);
    g_fl_diag_dirty=1;
}
/* Same order of calls, update flags, refresh and notification as the 316-byte
 * stock methods. Apply the photo-specific icon after translate, before refresh.
 * Conventional C calls only. No stack splicing or executable trampolines. */
static __attribute__((noinline)) uintptr_t pb_run(u8 *s,uintptr_t raw,u32 i){
    const FlDisplay *d=&layouts[i];
    uintptr_t b=g_appfw_base;
    if(!__atomic_load_n(&pb_live,__ATOMIC_ACQUIRE)||!g_fl_ui_published||g_fl_suspended||g_fl_failed_closed)
        return ((PbTwo)(b+d->entry))(s,raw);
    u32 on=raw&1;
    ((PbTwo)(b+0x17fcbcc))(s+d->pre,pb_ptr(s,d->tree));
    ((PbOne)(b+d->translate))(s);
    pb_icon(d,s);
    ((PbTwo)(b+0x18811dc))(s+d->post,pb_ptr(s,d->tree));
    ((PbOne)(b+d->finish))(s);
    u8 *m=s+d->body;
    u32 (*query)(void)=(u32 (*)(void))(b+0x14ff4dc);
    u32 enabled=on && !pb_u(m,0) && (pb_u(m,120) || query()==1);
    s[d->flag]=(u8)enabled;
    ((PbOne)(b+d->notify))(s);
    void *child=(void*)pb_ptr(s,d->tree-8);
    ((PbTwo)pb_ptr((void*)pb_ptr(child,0),32))(child,enabled);
    uintptr_t r=pb_u(m,0)==0;
    if(!on || !r)return r;
    if(!pb_u(m,120) && (r=query())!=1)return r;
    u32 show=pb_u(m,152)!=1 && !(pb_u(m,184)&~4u) && pb_u(m,208)!=1;
    struct { u8 a,b; u16 pad; u32 v; u8 yes,show; u16 end; } msg=
        {(u8)pb_u(m,32),(u8)(15-pb_u(m,72)),0,pb_u(m,120),1,(u8)show,0};
    return ((PbOne)(b+0x151678c))(&msg);
}
#define PB_LIST(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12)
#define PB_DEF(k) static uintptr_t pb_##k(void *s,uintptr_t arg){return pb_run(s,arg,k);}
PB_LIST(PB_DEF)
#define PB_SLOT(k) pb_##k,
static const PbTwo pb_handlers[]={PB_LIST(PB_SLOT)};
static void pb_drop(void){
    __atomic_store_n(&pb_live,0,__ATOMIC_RELEASE);
    for(u32 i=0;i<13;i++){
        u32 bit=1u<<i;
        if(!(evt.pb_mask&bit))continue;
        const FlDisplay *d=layouts+i;
        if(fl_patch_data_ptr(&g_appfw_elf,g_appfw_base+d->slot,(uintptr_t)pb_handlers[i],g_appfw_base+d->entry,g_no_mprotect))
            evt.pb_mask&=~bit;
    }
}
static __attribute__((noinline,used)) int pb_install(void){
    uintptr_t b=g_appfw_base;
    if(!b || evt.pb_mask || !g_fl_ui_published || g_appfw_elf.rx_lo>b+0x14ff4dc ||
       g_appfw_elf.rx_hi<b+0x3a2560e || g_appfw_elf.rw_lo>b+0x4fea800 ||
       g_appfw_elf.rw_hi<b+0x4ff62b0)return 0;
    if(fl_crc((void*)(b+0x206b8b8),0x17c)!=0x04c27d9bu ||
       fl_crc((void*)(b+0x3a255f8),22)!=0x2aea9128u)return 0;
    for(u32 i=0;i<13;i++){
        const FlDisplay *d=layouts+i;
        if(pb_ptr((void*)b,d->slot)!=b+d->entry || fl_crc((void*)(b+d->entry),316)!=d->check ||
           fl_crc((void*)(b+d->translate),d->tr_size)!=d->tr_crc)return 0;
    }
    for(u32 i=0;i<13;i++){
        const FlDisplay *d=layouts+i;
        int ok=fl_patch_data_ptr(&g_appfw_elf,b+d->slot,b+d->entry,(uintptr_t)pb_handlers[i],g_no_mprotect);
        if(pb_ptr((void*)b,d->slot)==(uintptr_t)pb_handlers[i])evt.pb_mask|=1u<<i;
        if(!ok || !(evt.pb_mask&(1u<<i))){pb_drop();return 0;}
    }
    __atomic_store_n(&pb_live,1,__ATOMIC_RELEASE);
    return 1;
}
