/* RT890. Identical bytes in external colour tables are usable read-only.
 * A byte match never grants write/erase ownership. Page 3 code, its PTE,
 * eight sites and stock maps keep the original independent preflight. */
static u32 g_borrowed, g_attempt_count, g_first_failure, g_first_bank;
static u32 g_first_reason, g_first_nz, g_cleanup_failed, g_first_mask;
static u32 g_seen_exact, g_seen_zero, g_seen_other, g_seen_io;
enum { BK_IO=1, BK_FOREIGN=2, BK_CHANGED=4, BK_WIRE=5 };
static int fl_span_match(const FlSpan *s,u32 *nz){
    u8 buf[1200];
    *nz=~0u;
    if(!s || !s->bytes || !s->size || s->size>sizeof(buf) ||
       ubus_read_cp_ro(s->addr,buf,s->size)!=1)return -1;
    u32 count=0,diff=0;
    for(u32 j=0;j<s->size;j++){
        count+=buf[j]!=0;
        diff|=buf[j]^s->bytes[j];
    }
    *nz=count;
    return diff ? 0 : 1;
}
static int fl_check_data(const FlPlan *plan,int retained,int readback){
    if(!plan || !plan->data || plan->ndata!=19 || plan->nsites!=8)return 0;
    u32 equal=0,empty=0,other=0,io=0;
    for(u32 k=0;k<19;k++){
        const FlSpan *s=plan->data+k;
        /* Never classify executable memory or the wire as a reusable bank. */
        if(k>=11){
            static const u32 addr[]={0x12ac5b4,0x12ac5f4,0x12ac634,0x12ac674,
                                     0x12b16c4,0x12b19c4,0x12b1cc4,0x12b1fc4};
            if(s->addr!=addr[k-11] || s->size!=(k<15?48u:576u)){g_fl_cp_step=13;return 0;}
        }else if(s->addr<FL_CP_PAGE3_BASE || s->addr>=0x128000u || s->size>0x128000u-s->addr){
            g_fl_cp_step=13;return 0;
        }
        if(!retained && k<11)continue;
        u32 nz,bit=1u<<k;
        int match=fl_span_match(s,&nz);
        if(match==1){equal|=bit;continue;}
        if(!retained && match==0 && !nz){empty|=bit;continue;}
        if(!(io|other)){
            g_bad_index=k;g_bad_nz=nz;
            g_bad_reason=match<0?BK_IO:retained?BK_CHANGED:BK_FOREIGN;
            g_fl_cp_step=(match<0?200u:220u)+k;
        }
        if(match<0)io|=bit;else other|=bit;
    }
    if(!readback){
        g_seen_exact=equal;g_seen_zero=empty;g_seen_other=other;g_seen_io=io;
    }
    if(io|other)return 0;
    if(!retained)g_reuse=equal;
    return 1;
}
/* Check each external slot immediately before a write. A changed slot
 * aborts the transaction, and is never added to the rollback set. */
static int fl_bank_empty(const FlSpan *s,u32 i){
    u32 nz;
    int rc=fl_span_match(s,&nz);
    if(rc==0 && !nz)return 1;
    g_bad_index=i;g_bad_nz=nz;g_bad_reason=rc<0?BK_IO:BK_CHANGED;
    g_fl_cp_step=(rc<0?200u:220u)+i;
    return 0;
}
/* Never clear a borrowed or changed slot. Preserve partial writes on
 * uncertain ownership and report them for the next read-only receipt. */
static void fl_release_bank(const FlPlan *p,u32 i,u32 mask){
    if(i<11 || i>=19 || !(mask&(1u<<i)))return;
    const FlSpan *s=p->data+i;
    u32 nz,chunks=0;
    int rc=fl_span_match(s,&nz);
    if(rc==0 && !nz)return;
    if(rc!=1 || ubus_uipc_zero_range(s->addr,s->size,&chunks)!=0 ||
       fl_span_match(s,&nz)!=0 || nz)g_cleanup_failed|=1u<<i;
}

