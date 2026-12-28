#include "burst.h"
extern int uai_r6_ready(void);extern int r30_selected(void);
/* R30.21 GPL-3.0. Owner thread only. Modes are requests. No live code replacement after attachment. */
#define RV 0x119000u
#define RA16 0x90b54cu
#define RD11 0x97ca48u
#define RS 0x91b58cu
#define RTAG 0x4c335256u
#define RCODE 0x118000u
#define RMAP 0x15e0060u
static u32 request,actual,attached,attempted,bad,qualified,consumed,active,quiet,lastkeys,ready_count;
static u64 release_at;
static u32 closing,temporary13,selected_lens14,bound14;
int r30_block_pre(void){return bad&&actual;}
static int read_key_idx(i32 idx);
static int same30(u32 a,u32 v){u32 x;return read_cp_u32(a,&x)&&x==v;}
static void note30(u32 kind,u32 value){
 u32 z[]={RTAG,kind,value,request,actual,qualified,consumed,bad};
 lock_acq();log_append(0x7400,z,sizeof z);lock_rel();
}
static int swap30(u32 a,u32 from,u32 to){
 u32 r=99;
 return same30(a,from)&&uipc_cas_u32(a,from,to,&r)==0&&!r&&same30(a,to);
}
static int page30(u32 a,u64 h){
 return read_cp_ro(a,g_page,4096)&&fnv1a_64(g_page,4096)==h;
}
static int no_conflict30(void){
 return !g_cp_fault_latched;
}
static int compatible30(void){
 return uai_r6_ready()&&no_conflict30()&&same30(0x112000,0x33533150)&&same30(0x112c40,0x30314852)&&
  same30(0x112cc0,0x46444d46)&&
  same30(0x15e004c,0x11363e)&&same30(0x73f5c8,P1S3_SITE_H10_PATCH_U32)&&
  same30(PRECAP_L2_PTE1_VA,PRECAP_L2_PTE1_EXEC);
}
static int neutral30(void){
 int usb;u32 power;
 return
   no_conflict30() && !read_key_idx(g_env.idx_s1)&&!read_key_idx(g_env.idx_s2)&&!read_af_on_logical()&&
   !(check_standby_guards(&usb,&power)&~1u) && rd_prop_u32(PROP_STILL_FMT_RVA)==0 &&
   (rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)==2||
   (!rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA)&&rd_prop_u32(PROP_SHUTTER_TYPE_RVA)==1));
}
static int identity30(void){
 return same30(RA16,R16_BRANCH)&&same30(RD11,R11_BRANCH)&&same30(RS,R6_BRANCH)&&same30(RV,RTAG)&&same30(RMAP,0x11863e)&&
  same30(PRECAP_CTRL_VA,PRECAP_MAGIC);
}
static void survey30(void){
 const u32 addresses[]={RMAP,RS,0x112000,0x112c44,0x112cc4,PRECAP_CMD_VA,PRECAP_CTRL_VA+36,0x1486c2c,0x1486a00,0x1486a20,0x1470b94};
 u32 a[16]={RTAG};
 for(u32 i=0;i<11;i++)if(!read_cp_u32(addresses[i],a+1+i))a[i+1]=~0u;
 a[12]=rd_prop_u32(PROP_STILL_FMT_RVA);a[13]=rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA);
 a[14]=rd_prop_u32(PROP_MENU_DRIVE_RVA);a[15]=rd_prop_u32(PROP_SHUTTER_SPD_RVA);
 lock_acq();log_append(0x7402,a,sizeof a);lock_rel();
}
static void frames6(u32 type){
 u32 cnt=0;
 if(read_cp_u32(PRECAP_CTRL_VA+0x70,&cnt))note30(type,cnt);
}
/* The owner requests one mounted ID. Recheck at each activation.
   CP verifies the live capability bytes and the actual OEM slow path per job. */
static u32 mounted14(void){
 u8 id[2],caps[11];
 if(!same30(0x1486c2c,0x1ad5c70)||!same30(0x1486a00,0x1ad5c70)||!same30(0x1486a20,4)||
    !read_cp_ro(0x1ad5c9b,id,2)||!read_cp_ro(0x1ad5c70,caps,11)||
    !(caps[7]&8)||(caps[10]&2))return 0;
 u32 v=(u32)id[0]|((u32)id[1]<<8);
 return v==65535?0:v;
}
__attribute__((noinline,used)) static int install30(void){
 u32 n=1;
 if(!neutral30()||verify_cp_identity_and_stage1(0,0,0)!=0)return 1;
 survey30();
 if(!page30(0x90b000,0x4e3cf534b2f9e43bull)||!page30(0x97c000,0x8ce7ad570db0bcf8ull)||!page30(0x90d000,0xb8690a53afe18ec3ull)||!page30(0x91b000,0xf0c72b62e0ab763aull))return 2;
 if(!same30(PRECAP_CMD_VA,0)||(!same30(PRECAP_CTRL_VA+36,0)&&!same30(PRECAP_CTRL_VA+36,3))||!same30(PRECAP_CTRL_VA+52,0))return 14;
 if(!same30(RS,0xaf03b5f0)||!same30(RMAP,0x11841f)||!compatible30())return 3;
 frames6(11);
 if(!read_cp_ro(0x113000,g_page,P1S3_H10_BIN_LEN)||fnv1a_64(g_page,P1S3_H10_BIN_LEN)!=P1S3_H10_BIN_FNV64||
    !count_nonzero_range(RCODE,4096,&n)||n||!count_nonzero_range(RV,4096,&n)||n)return 4;
 u32 a[4]={RTAG,0,0,0};
 if(!neutral30()||uipc_write_buf(RV,(const u8*)a,sizeof a)||!same30(RV,RTAG)||!same30(RV+4,0))return 5;
 if(!neutral30()||uipc_write_buf(RCODE,burst12,sizeof burst12)||!page30(RCODE,R12_HASH))return 6;
 if(!neutral30()||!swap30(RMAP,0x11841f,0x11863e)||!page30(RCODE,R12_HASH))return 7;
 if(!neutral30()||!swap30(RD11,0x61faf5a9,R11_BRANCH))return 16;
 if(!neutral30()||!swap30(RA16,0x8b04f85d,R16_BRANCH))return 18;
 if(!neutral30()||!swap30(RS,0xaf03b5f0,R6_BRANCH))return 8;
 if(!identity30()||!same30(RV+4,0))return 9;
 attached=1;
 return 0;
}
static void fail30(u32 x){
 bad=x;request=qualified=ready_count=0;note30(9,x);flush_log();
}
static int command30(u32 value){
 if(!attached||bad)return 0;
 int owned=identity30();
 /* No activation write has been attempted. A late key press is not a lost ACK. */
 if(owned && value && !actual && !neutral30()){
    ready_count=0;note30(10,consumed);return 0;
 }
 if(!owned||!swap30(RV+4,actual,value)){
    /* Lost receipt or failed write. Never retry enable or free executable RAM.
       Only request OFF for the known, owned control field. */
    u32 cur; if(value)actual=value;
    if(identity30()&&read_cp_u32(RV+4,&cur)&&cur<=2){
       if(cur) (void)swap30(RV+4,cur,0);
       if(same30(RV+4,0))actual=0;
    }
    fail30(20+value);return 0;
 }
 actual=value;note30(2,value);return 1;
}
static void snapshot30(void){
 u32 a[192],b[192];
 if(!identity30()||!read_cp_ro(RV,(u8*)a,sizeof a)||!read_cp_ro(RV,(u8*)b,sizeof b)||
    a[0]!=RTAG||a[1]!=actual||a[8]!=0){note30(14,30);return;}
 for(u32 i=0;i<192;i++)if(a[i]!=b[i]){note30(14,31);return;}
 frames6(12);
 u32 sync[16]={RTAG,consumed,1,0};
 if(read_cp_ro(0x1470b84u,(u8*)(sync+4),8)){
    sync[3]=1;lock_acq();log_append(0x7404,sync,sizeof sync);lock_rel();
 }
 qualified=a[11]>0;
 lock_acq();log_append(0x7401,a,sizeof a);lock_rel();
 note30(3,a[9]);flush_log();
}
u32 r30_get(void){return request;}
int r30_allow(u32 v){
 if(!v)return !g_pc_sent&&!g_r_pc_active;
 return v==1&&!bad&&!g_cp_fault_latched&&g_card_mode&&g_cp_installed&&
        ((g_state==ST_IDLE||g_state==ST_WAIT_NEUTRAL)&&uai_r6_ready()&&ubus_dma_is_ready());
}
static void finish12(void){
 if(!actual||bad)return;
 if(!command30(0))return;
 snapshot30();
}
int r30_request(u32 v){
 if(!r30_allow(v))return 0;
 if(v==request)return 1;
 if(!v&&actual){finish12();if(actual)return 0;}
 selected_lens14=0;request=v;temporary13=0;ready_count=0;quiet=active=closing=0;
 note30(1,v);return 1;
}
__attribute__((noinline,used)) static void pause30(void){
 int had=request||actual;
 temporary13=request=ready_count=active=closing=quiet=0;
 if(actual){
    if(!ubus_dma_is_ready()){fail30(40);return;}
    finish12();
 }
 if(had)note30(4,40);
}
/* Store cumulative snapshots after a quiet interval only. No DMA while the
   shutter is held. CP qualification is restarted by a generation change. */
/* User selection is volatile and independent of CP arm status.
   USB and sleep stop CP work. Faults and explicit OFF cancel selection. */
static void standby13(u32 mask){
 ready_count=quiet=active=0;
 if(temporary13!=mask){note30(15,mask);temporary13=mask;}
 if(actual)finish12();
}
__attribute__((noinline,used)) static void poll30(u32 key,u32 rej,u64 now){
 if(bad)return;
 if(!request){
    if(!r30_selected() || key || (rej&~1u) || !r30_allow(1))return;
    if(!r30_request(1))return;
 }
 if(!ubus_dma_is_ready()){ready_count=0;return;}
 u32 busy=!!(rej&(1u<<14)),buttons=key|(busy<<2);
 if(buttons!=lastkeys){lastkeys=buttons;note30(5,buttons);}
 u32 sad=rd_prop_u32(PROP_SHUTTER_AD_TYPE_RVA);
 u32 mask=rej&((1u<<1)|(1u<<2)|(1u<<5)|(1u<<9)|(1u<<11));
 if(!no_conflict30()||(rej&(1u<<15))){pause30();return;}
 if(rd_prop_u32(PROP_SYSTEM_MODE_RVA)==3u)mask|=1u<<16;
 if(rd_prop_u32(PROP_STILL_FMT_RVA)!=0)mask|=1u<<17;
 if(!(sad==2||(!sad&&rd_prop_u32(PROP_SHUTTER_TYPE_RVA)==1)))mask|=1u<<18;
 if(!same30(0x1470b94,3))mask|=1u<<19;
 if(mask){standby13(mask);return;}
 if(!actual){
    if(buttons||(rej&~1u)||!neutral30()){ready_count=0;return;}
    if(++ready_count<((attached && temporary13!=(1u<<21))?2u:40u))return;
    ready_count=0;
    u32 current=mounted14();
    if(!current||(selected_lens14&&current!=selected_lens14)){
       selected_lens14=0;standby13(1u<<21);return;
    }
    selected_lens14=current;
    if(!attached){
       attempted=1;int rc=install30();
       if(rc==14){standby13(1u<<20);return;}
       if(rc==15){selected_lens14=0;standby13(1u<<21);return;}
       if(rc){fail30(rc);return;}
       note30(7,sizeof burst12);
    }
    if(!same30(PRECAP_CMD_VA,0)){standby13(1u<<20);return;}
    if(!identity30()||!compatible30()||!page30(RCODE,R12_HASH)||!same30(RV+4,0)){fail30(13);return;}
    if(!neutral30()||mounted14()!=current)return;
    if(!same30(RV+32,0)){fail30(17);return;}
    if(!(bound14==current?same30(RV+212,current):swap30(RV+212,bound14,current))){fail30(18);return;}
    bound14=current;
    if(!same30(RV+32,0)||!swap30(RV+8,consumed,consumed+1)){fail30(17);return;}
    ++consumed; /* generation CAS already acknowledged, even on deferral */
    if(!command30(2))return;
    if(temporary13)note30(16,temporary13);
    temporary13=0;quiet=active=0;flush_log();return;
 }
 if(buttons){
    quiet=0;
    if((key&2)||busy||(g_enabled&&(key&1)))active=1;
    return;
 }
 /* While idle, a replacement lens must qualify again. */
 if(!active && !(rej&~1u) && ++ready_count>=40u){
    ready_count=0;
    if(mounted14()!=selected_lens14){selected_lens14=0;standby13(1u<<21);return;}
 }
 if(!active)return;
 if(!quiet){quiet=1;release_at=now;return;}
 if(now-release_at<180000000ull)return;
 active=quiet=0;
 snapshot30();
}

__attribute__((noinline,used)) static void recheck30(void){
    u32 prev=request;
    pause30();
    if(prev && !bad && !actual)request=1;
}
