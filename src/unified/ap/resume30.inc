/* RT929. AP owner only. Progress belongs to this CP lifetime. No branch has
 * been changed at any resumable point. Never infer ownership from page contents.
 * All fallible calls after the first branch edit retain the old fail-stop path. */
enum { R30_NEW, R30_HEADER, R30_PAGES, R30_MAPPED };
enum {
    R30_BUSY=50, R30_MAP_READ=51, R30_NO_SEND=52, R30_VERIFY_READ=53,
    R30_MAP_CHANGED=60, R30_MAP_ACK=61, R30_MAP_REJECT=62,
    R30_CODE_CHANGED=63, R30_HEADER_CHANGED=64
};
static u32 prepared30, delayed30;
#define R30_LIMIT 4u

static int code_check30(void){
    if(!read_cp_ro(RCODE,g_page,4096))return R30_VERIFY_READ;
    return fnv1a_64(g_page,4096)==R12_HASH ? 0 : R30_CODE_CHANGED;
}
static int control_check30(void){
    if(!read_cp_ro(RV,g_page,4096))return R30_VERIFY_READ;
    if(load_le32(g_page)!=RTAG)return R30_HEADER_CHANGED;
    for(u32 i=4;i<4096;i++)if(g_page[i])return R30_HEADER_CHANGED;
    return 0;
}
static int map_check30(void){
    u32 map;
    if(!read_cp_u32(RMAP,&map))return R30_MAP_READ;
    return map==(prepared30==R30_MAPPED ? 0x11863eu : 0x11841fu) ? 0 : R30_MAP_CHANGED;
}
static int continuing30(int rc){
    if(rc<R30_BUSY||rc>R30_VERIFY_READ)return 0;
    ++delayed30;
    /* The limit stops automatic attempts. An explicit OFF resets the budget,
       not the checkpoint. ON must still pass the complete idle and integrity gate. */
    note30(delayed30>=R30_LIMIT?19:18,(prepared30<<16)|(delayed30<<8)|(u32)rc);
    ready_count=0;
    return 1;
}
__attribute__((noinline,used)) static int install30(void){
    u32 n=1;
    int rc;
    if(!neutral30())return R30_BUSY;
    if(verify_cp_identity_and_stage1(0,0,0)!=0)return 1;
    survey30();
    if(!page30(0x90b000,0x4e3cf534b2f9e43bull)||!page30(0x97c000,0x8ce7ad570db0bcf8ull)||
       !page30(0x90d000,0xb8690a53afe18ec3ull)||!page30(0x91b000,0xf0c72b62e0ab763aull))return 2;
    if(!same30(PRECAP_CMD_VA,0)||(!same30(PRECAP_CTRL_VA+36,0)&&!same30(PRECAP_CTRL_VA+36,3))||
       !same30(PRECAP_CTRL_VA+52,0))return 14;
    if(!same30(RS,0xaf03b5f0)||!compatible30())return 3;
    if((rc=map_check30()))return rc;
    frames6(11);
    if(!read_cp_ro(0x113000,g_page,P1S3_H10_BIN_LEN)||
       fnv1a_64(g_page,P1S3_H10_BIN_LEN)!=P1S3_H10_BIN_FNV64)return 4;
    if(prepared30<R30_PAGES&&(!count_nonzero_range(RCODE,4096,&n)||n))return 4;
    if(prepared30==R30_NEW){
        u32 a[4]={RTAG,0,0,0};
        if(!count_nonzero_range(RV,4096,&n)||n)return 4;
        if(!neutral30())return R30_BUSY;
        if(uipc_write_buf(RV,(const u8*)a,sizeof a))return 5;
        prepared30=R30_HEADER;
    }
    if((rc=control_check30()))return rc;
    if(prepared30==R30_HEADER){
        if(!neutral30())return R30_BUSY;
        if(uipc_write_buf(RCODE,burst12,sizeof burst12))return 6;
        prepared30=R30_PAGES;
    }
    if((rc=code_check30()))return rc;
    if(prepared30==R30_PAGES){
        if(!neutral30())return R30_BUSY;
        if((rc=map_check30()))return rc;
        u32 result=99;
        rc=uipc_cas_u32(RMAP,0x11841f,0x11863e,&result);
        /* ubus_uipc_cas_u32 returns -1 only before send. An uncertain
           acknowledgement cannot be recovered by repeating the operation. */
        if(rc==-1)return R30_NO_SEND;
        if(rc)return R30_MAP_ACK;
        if(result)return R30_MAP_REJECT;
        prepared30=R30_MAPPED;
        if((rc=map_check30()))return rc;
        if((rc=code_check30()))return rc;
    }
    /* No automatic recovery beyond the first redirect. */
    if(!neutral30())return R30_BUSY;
    if(!swap30(RD11,0x61faf5a9,R11_BRANCH))return 16;
    if(!neutral30()||!swap30(RA16,0x8b04f85d,R16_BRANCH))return 18;
    if(!neutral30()||!swap30(RS,0xaf03b5f0,R6_BRANCH))return 8;
    if(!identity30()||!same30(RV+4,0))return 9;
    attached=1;
    if(delayed30)note30(20,delayed30);
    prepared30=delayed30=0;
    return 0;
}
