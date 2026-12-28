/* RT842 import surface. The outer lifecycle owns Page 3, stage1 and the bus.
 * No installer, USB calls, constructor, card API or background thread here. */
#include "fl_rt842.h"
#include "plan.inc"
typedef FlU U;
extern int ubus_uipc_cas_u32(U,U,U,U *);
extern int ubus_read_cp_u32(U,U *);
extern int ubus_count_nonzero_range(U,U,U *);
static int eq(U a,U v){
    U r=0;
    return ubus_read_cp_u32(a,&r)==1 && r==v;
}
static int clear(U a,U n){
    U nz=~0u;
    return ubus_count_nonzero_range(a,n,&nz)==1 && nz==0;
}
const FlPlan *fl_plan(void){return &plan;}
int fl_preflight_mask(U owns,U official,U icons,U verified){
    if(owns!=1||official!=1||icons!=1||!eq(0x015e0050,0x0011441f)||
       !clear(0x114000,0x4000))return 0;
    for(U k=0;k<plan.nsites;k++)
        if(!eq(plan.sites[k].pc,plan.sites[k].expected))return 0;
    for(U k=0;k<plan.ndata;k++){
        const FlSpan *s=plan.data+k;
        if(s->addr>=0x128000 && !(verified&(1u<<k)) && !clear(s->addr,s->size))return 0;
    }
    for(U k=0;k<sizeof(fl_guards)/sizeof(fl_guards[0]);k++)
        if(!eq(fl_guards[k][0],fl_guards[k][1]))return 0;
    return 1;
}
int fl_preflight(U owns,U official,U icons){
    return fl_preflight_mask(owns,official,icons,0);
}
int fl_exchange(void *unused,U old,U next){
    (void)unused;
    U reply=~0u;
    if(!fl_valid(next)||(old && !fl_valid(old))||(old>>8)+1!=(next>>8))return FL_REJECT;
    if(!eq(FL_CONTROL,FL_MAGIC)||!eq(FL_CONTROL+4,old))return FL_UNKNOWN;
    if(ubus_uipc_cas_u32(FL_CONTROL+4,old,next,&reply)!=0 || reply ||
       !eq(FL_CONTROL+4,next) || !eq(FL_CONTROL,FL_MAGIC))return FL_UNKNOWN;
    return FL_OK;
}
