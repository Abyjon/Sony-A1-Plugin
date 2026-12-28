/* Serialized on the UI dispatcher. No storage, device, or Sony setting setter. */
#include "fl_ap.h"
typedef FlU U;
_Static_assert(sizeof(FlRecord)==44 && sizeof(FlOption)==176 && sizeof(FlParent)==192,"ABI");
static const FlLevels normal={{0,0,0,0,0,4,3,1}},film={{0,0,0,1,0,4,3,1}};
static const int8_t low[]={-9,-9,-9,0,-9,0,1,0},high[]={9,9,9,9,9,9,5,9};
U fl_crc(const void *p,size_t n){
    const uint8_t *s=p;
    U c=~0u;
    while(n--){
        c^=*s++;
        for(U j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);
    }
    return ~c;
}
int fl_index(U v){return v==5?0:v==17?1:v==18?2:-1;}
U fl_uid(U key){
    if(key==FL_ST)return 0;
    if(key==FL_X2 || key==FL_X3)return 17+key-FL_X2;
    return key>=1925 && key<=1940 ? key-1925 : ~0u;
}
static int valid(const FlState *s){
    if(fl_index(s->selected)<0)return 0;
    for(U k=0;k<3;k++)for(U i=0;i<8;i++)
        if(s->look[k].p[i]<low[i]||s->look[k].p[i]>high[i])return 0;
    return 1;
}
int fl_dirty(const FlState *s,U uid){
    int k=fl_index(uid);
    if(k<0)return 0;
    for(U i=0;i<8;i++)if(s->look[k].p[i]!=(k?film:normal).p[i])return 1;
    return 0;
}
int fl_init(FlUi *a,const FlLevels *orig,U gate){
    if(!a || !orig)return 0;
    *a=(FlUi){.current={5,{*orig,film,film}}};
    a->ready=(gate==1 && valid(&a->current));
    return a->ready;
}
void fl_cancel(FlUi *a){a->opened=0;a->draft=a->current;}
void fl_status(FlUi *a,U flags){
    if(flags!=a->flags)fl_cancel(a);
    a->flags=flags;
}
U fl_begin(FlUi *a,U source){
    if(!a->ready || a->flags || source<FL_MENU || source>FL_RESTORE || a->ticket==~0u)return 0;
    fl_cancel(a);
    a->opened=source;
    return ++a->ticket;
}
static int fresh(const FlUi *a,U id){
    return a->ready && !a->flags && a->opened && a->ticket==id && id;
}
int fl_pick(FlUi *a,U id,U uid){
    if(!fresh(a,id)||fl_index(uid)<0)return 0;
    a->draft.selected=uid;
    return 1;
}
int fl_adjust(FlUi *a,U id,U n,int value){
    if(!fresh(a,id)||n>=8||value<low[n]||value>high[n])return 0;
    int k=fl_index(a->draft.selected);
    if(k<0)return 0;
    a->draft.look[k].p[n]=(int8_t)value;
    return 1;
}
const FlLevels *fl_panel(const FlUi *a,U uid){
    int k=fl_index(uid);
    if(!a->ready||a->flags||k<0)return NULL;
    return &(a->opened?a->draft.look:a->current.look)[k];
}
int fl_commit(FlUi *a,U id,U movie,U process,const FlOps *ops){
    if(!fresh(a,id)||!valid(&a->draft)||movie>1||process>1||
       a->epoch>=FL_LIMIT||a->first>=~0u-a->generation-1u||!ops||!ops->drain||!ops->stage||
       !ops->exchange||!ops->rollback||!ops->release)return FL_REJECT;
    U next=fl_token(a->epoch+1,fl_index(a->draft.selected),movie,process);
    if(ops->drain(ops->arg)!=1)return FL_BUSY;
    int rc=FL_REJECT;
    if(fresh(a,id) && ops->stage(ops->arg,&a->draft,movie)==1 && fresh(a,id))
        rc=ops->exchange(ops->arg,a->active,next);
    if(rc==FL_OK){
        a->active=next;
        a->epoch++;
        a->current=a->draft;
        a->movie=movie;
        a->generation++;
    } else if(rc!=FL_REJECT || ops->rollback(ops->arg)!=1){
        /* Ambiguous transport. Do not reopen admissions on mixed state. */
        a->ready=0;
        fl_cancel(a);
        return FL_UNKNOWN;
    }
    fl_cancel(a);
    ops->release(ops->arg);
    return rc;
}
/* Leaving the family or entering AUTO/PP: stage() is supplied by the owner
 * for the stock destination. A NULL state means do not send FL packets. */
int fl_bypass(FlUi *a,U flags,const FlOps *ops){
    if(!a||!a->ready||!ops||!ops->drain||!ops->stage||!ops->rollback||
       !ops->exchange||!ops->release||a->epoch>=FL_LIMIT)return FL_REJECT;
    fl_cancel(a);
    if(ops->drain(ops->arg)!=1)return FL_BUSY;
    U next=fl_token(a->epoch+1,0,a->movie,0);
    int rc=ops->stage(ops->arg,NULL,a->movie)==1 ?
        ops->exchange(ops->arg,a->active,next) : FL_REJECT;
    if(rc==FL_OK){
        a->epoch++;
        a->active=next;
        a->flags=flags;
    }else if(rc!=FL_REJECT || ops->rollback(ops->arg)!=1){
        a->ready=0;
        return FL_UNKNOWN;
    }
    ops->release(ops->arg);
    return rc;
}
static int good(const FlRecord *r){
    return r && r->magic==FL_MAGIC && r->version==1 && r->generation &&
        r->generation!=~0u && r->checksum==fl_crc(r,offsetof(FlRecord,checksum)) && valid(&r->saved);
}
int fl_restore(FlUi *a,const FlRecord *r,const FlRecord *s){
    if(a->opened||a->epoch||a->generation||!a->ready)return 0;
    if(!good(r))r=NULL;
    if(!good(s))s=NULL;
    if(r && s && r->generation==s->generation && r->checksum!=s->checksum)return 0;
    if(!r || (s && s->generation>r->generation))r=s;
    if(!r || r->generation>=~0u-1u || !fl_begin(a,FL_RESTORE))return 0;
    a->draft=r->saved;
    a->first=r->generation;
    return 1;
}
int fl_export(const FlUi *a,FlRecord *out){
    if(!out||!a->ready||a->opened||!a->generation || a->first>=~0u-a->generation||
       !valid(&a->current))return 0;
    *out=(FlRecord){FL_MAGIC,1,a->first+a->generation,a->current,0};
    out->checksum=fl_crc(out,offsetof(FlRecord,checksum));
    return 1;
}
