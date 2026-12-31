/* ILCE-1 4.00. Observe the dedicated self timer sequence only, never the
   general un-spinal capture sequence that shares the implementation. */
#include "anchors917.h"
extern int a1_self_take(const void *,uintptr_t);

extern u32 a1_self_registered;
static uintptr_t self_fw;
static uintptr_t self_run(void *obj){
    if(!a1_self_take(obj,self_fw))
        return ((uintptr_t(*)(void*))(self_fw+0x2e9698c))(obj);
    return 0;
}
__attribute__((used,noinline)) static int self_install(void){
    uintptr_t a=g_appfw_base,k=a+0x5020978;
    if(!a || (a&4095u) || k<g_appfw_elf.relro_lo || k+8>g_appfw_elf.relro_hi ||
       a+0x2e9698c<g_appfw_elf.rx_lo || a+0x2e96d58>g_appfw_elf.rx_hi)return 0;
    if(__atomic_load_n(&a1_self_registered,__ATOMIC_ACQUIRE))return self_fw==a;
    if(ubus_fnv1a_64((const unsigned char*)(a+0x2e9698c),0x3cc)!=A1_SELF_ENTRY_HASH)return 0;
    self_fw=a;
    if(!fl_patch_data_ptr(&g_appfw_elf,k,a+0x2e9698c,(uintptr_t)self_run,g_no_mprotect))return 0;
    __atomic_store_n(&a1_self_registered,1u,__ATOMIC_RELEASE);return 1;
}
__attribute__((used,noinline)) static void self_drop(void){
    if(!__atomic_exchange_n(&a1_self_registered,0u,__ATOMIC_ACQ_REL) || !self_fw || self_fw!=g_appfw_base)return;
    (void)fl_patch_data_ptr(&g_appfw_elf,self_fw+0x5020978,(uintptr_t)self_run,self_fw+0x2e9698c,g_no_mprotect);
}
