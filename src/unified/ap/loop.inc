/* AP RVAs, initial ILCE-1 4.00 only. The stock run() entry is a logging
 * wrapper. Synchronous calls and virtual calls both use this entry. The
 * original run body still owns filtering, selection and all UI updates. */
static u64 a1_play_base;
static u32 a1_play_installed,a1_play_tried;
static u32 a1_wraps[2],a1_last_counts[2];
typedef void (*a1_query_fn)(const void *,void *);
static int a1_lookup(u32 rva,u32 a,u32 b,u32 *v){
    u32 in[2]={a,b},out[2]={~0u,~0u};
    ((a1_query_fn)(a1_play_base+rva))(in,out);
    if((rva==0x2eaabc0 && out[1]) || out[0]==~0u)return 0;
    *v=out[0];return 1;
}
__attribute__((noinline)) static int a1_group(u32 media,u32 serial,u32 *id){
    u32 input[2]={media,serial};
    /* Same output size and status/type offsets as get_content_info_within_group_by_index. */
    u64 meta[0x11f0/8];
    memset(meta,0xff,sizeof meta);
    ((a1_query_fn)(a1_play_base+0x2eaaa00))(input,meta);
    const u8 *p=(const u8 *)meta;
    if(load_u32(p+0x11d0) || load_u32(p+0x11e8)!=1)return 0;
    *id=load_u32(p+0xa74);
    return *id!=~0u;
}
/* A 0 return passes through. HOLD is one full turn, so the original
 * request still completes, with a zero displacement instead of +/-n. */
#define A1_HOLD ((i32)0x80000000u)
static u32 a1_multi,a1_late,a1_turns;
__attribute__((used,noinline)) static i32 a1_edge(i32 step,u32 index,u32 n){
    if(!step || n<2 || n>1000000 || index>=n)return 0;
    i64 to=((i64)index+step)%(i64)n;
    if(to<0)to+=n;
    i32 d=(i32)to-(i32)index;
    return d==step ? 0 : (d ? d : A1_HOLD);
}
static int a1_same_target(u32 ds,u32 media,u32 total,u32 group,u32 serial,u32 pos,i32 jump){
    i64 dest=(i64)pos+jump;
    u32 target,other,to;
    if(dest<0 || dest>=total)return 0;
    if(!a1_lookup(0x2eaac00,ds,(u32)dest,&target) || target==serial ||
       !a1_group(media,target,&other) || !a1_lookup(0x2eaabc0,ds,target,&to) || to!=(u32)dest)return -1;
    return group==other;
}
__attribute__((used,noinline)) static i32 a1_feed(const u8 *s){
    i32 d=(i32)load_u32(s+0x10);
    if(!__atomic_load_n(&a1_loop_choice,__ATOMIC_ACQUIRE) || !d ||
        !s[0x39fc] || load_u32(s+0x3a00) || s[0x19] || s[0x1a] ||
        (load_u32(s+0x14) && load_u32(s+0x14)!=3) || load_u32(s+0x39f4))return 0;
    const void *info=((prop_ptr_fn)(a1_play_base+0x243906c))();
    if(!info)return 0;
    u64 pair=load_u64(info);
    u32 n=pair>>32,index=(u32)pair;
    if(n<2 || n>1000000 || index>=n)return 0;
    u32 ds=load_u32(s+0x39e0),media=load_u32(s+0x1c),total=load_u32(s+0x30);
    u32 serial=load_u32(s+0x163c),i,g1;
    if(ds==~0u || media==~0u || total<n || serial==~0u ||
       !a1_lookup(0x2eaabc0,ds,serial,&i) || i>=total || !a1_group(media,serial,&g1))return 0;
    i32 jump=a1_edge(d,index,n);
    if(!jump)jump=d;
    /* The asynchronous UI index can lag while turning. Two congruent
       displacements exist in [1-n,n-1]. Prefer the one verified by media. */
    if(jump==A1_HOLD){
        i32 alt=index ? -1 : 1;
        if(a1_same_target(ds,media,total,g1,serial,i,alt)!=1 &&
           a1_same_target(ds,media,total,g1,serial,i,-alt)!=1)return 0;
    }else{
        int ok=a1_same_target(ds,media,total,g1,serial,i,jump);
        if(ok<0)return 0;
        if(!ok){
            i32 alt=jump>0?jump-(i32)n:jump+(i32)n;
            if(a1_same_target(ds,media,total,g1,serial,i,alt)!=1)return 0;
            jump=alt;
            __atomic_fetch_add(&a1_late,1u,__ATOMIC_RELAXED);
        }
    }
    if((load_u64(info)>>32)!=n || load_u32(s+0x163c)!=serial ||
       load_u32(s+0x1c)!=media || load_u32(s+0x39e0)!=ds || load_u32(s+0x30)!=total)return 0;
    if(d>1 || d< -1)__atomic_fetch_add(&a1_multi,1u,__ATOMIC_RELAXED);
    return jump==d?0:jump;
}
static void a1_play_run(u8 *s){
    i32 jump=a1_feed(s);
    u32 old=load_u32(s+0x10);
    if(jump){
        if(jump==A1_HOLD)__atomic_fetch_add(&a1_turns,1u,__ATOMIC_RELAXED);
        else __atomic_fetch_add(a1_wraps+((i32)old>0),1u,__ATOMIC_RELAXED);
        i32 move=jump==A1_HOLD?0:jump;
        memcpy(s+0x10,&move,4);
    }
    ((void(*)(void*))(a1_play_base+0x2e485b4))(s);
    if(jump)memcpy(s+0x10,&old,4);
}
__attribute__((used,noinline)) static int a1_install_play(void){
    /* Once at settled shooting standby. This page has no active playback.
     * Never toggle page permissions from a playback input or menu callback. */
    if(a1_play_installed)return 1;
    u64 ab=g_env.appfw_base,page=ab+0x2e48000;
    if(!ab || (ab&4095) || fnv1a_64((const u8 *)(ab+0x2e485b4),112)!=A1_PLAY_HASH ||
       load_u64((const void *)(ab+0x502b8a8))!=ab+0x2e485ec)return 0;
    if(sc6(SYS_mprotect,page,4096,PROT_READ|PROT_WRITE,0,0,0))return 0;
    a1_play_base=ab;
    volatile u32 *entry=(volatile u32 *)(ab+0x2e485ec);
    u64 dest=(u64)a1_play_run;
    /* Entry RVA ends in 0x5ec. The pointer is 8-byte aligned at +12.
       Keep both instructions and literal in a single cache line. */
    entry[4]=(u32)(dest>>32);entry[3]=(u32)dest;
    entry[2]=0xd61f0200u; /* br x16 */
    entry[1]=0x58000050u; /* ldr x16, .+8 */
    entry[0]=0xd503201fu; /* nop */
    __asm__ volatile("dc cvau,%0\n dsb ish\n ic ivau,%0\n dsb ish\n isb"::"r"(entry):"memory");
    if(sc6(SYS_mprotect,page,4096,PROT_READ|PROT_EXEC,0,0,0)){
        entry[0]=0xa9be7bfdu;entry[1]=0x910003fdu;entry[2]=0xf9000bf3u;entry[3]=0xaa0003f3u;entry[4]=0xf000a440u;
        __asm__ volatile("dc cvau,%0\n dsb ish\n ic ivau,%0\n dsb ish\n isb"::"r"(entry):"memory");
        (void)sc6(SYS_mprotect,page,4096,PROT_READ|PROT_EXEC,0,0,0);return 0;
    }
    a1_play_installed=1;return 1;
}
