#include "fl_jobs.h"
typedef FlU U;
_Static_assert(sizeof(FlPacket)==12,"AP CP event size");
int fl_admit(FlQueue *q,const FlUi *a,U id,U refs){
    if(!q||!a||q->closed||q->count>=FL_JOBS||!a->ready||!id||!refs||(refs&~31u)||
       (a->flags&(FL_AUTO|FL_PP|FL_LOCK|FL_SLEEP)) ||
       !fl_valid(a->active))return 0;
    if((refs&~FL_LIVE) && !(a->active&8))return 0;
    if(((refs&FL_VIDEO) && !a->movie)||((refs&(FL_BUFFER|FL_RAW|FL_JPEG))&&a->movie))return 0;
    FlJob *free=0;
    for(U i=0;i<FL_JOBS;i++){
        if(q->jobs[i].id==id)return 0;
        if(!free&&!q->jobs[i].id)free=q->jobs+i;
    }
    if(!free)return 0;
    *free=(FlJob){id,a->active,refs,a->current};
    q->count++;
    return 1;
}
int fl_transition(FlQueue *q,U id,U token,U remove,U add){
    if(!q||!id||!remove||((remove|add)&~31u)||(add&remove))return 0;
    if(add && (remove!=FL_BUFFER || (add&~(FL_RAW|FL_JPEG))))return 0;
    for(U i=0;i<FL_JOBS;i++){
        FlJob *p=q->jobs+i;
        if(p->id!=id)continue;
        if(p->token!=token||(p->refs&remove)!=remove||(p->refs&add))return 0;
        p->refs=(p->refs&~remove)|add; /* no gap when a held frame becomes RAW+JPEG */
        if(!p->refs){
            *p=(FlJob){0};
            q->count--;
        }
        return 1;
    }
    return 0;
}
int fl_packets(const FlState *s,U id,FlPacket out[9]){
    static const uint16_t keys[]={0x402f,0x4030,0x40f3,0x40f4,0x40f5,0x4031,0x4032,0x40f6,0x40f7};
    if(!s||!id||!out)return 0;
    for(U j=0;j<3;j++){
        FlUi temp;
        if(!fl_init(&temp,&s->look[j],1))return 0;
    }
    int k=fl_index(s->selected);
    if(k<0)return 0;
    out[0]=(FlPacket){5,keys[0],id,15};
    for(U i=0;i<8;i++)out[i+1]=(FlPacket){5,keys[i+1],id,(uint8_t)s->look[k].p[i]};
    return 1;
}
static int drain(void *arg){
    FlBridge *b=arg;
    extern int uprecap_is_busy(void);
    if(b->queue.closed||b->queue.count||!b->request_id||uprecap_is_busy())return 0;
    b->queue.closed=1;
    if(b->fence(b->owner)!=1){
        b->queue.closed=0;
        return 0;
    }
    if(uprecap_is_busy()||b->queue.count){
        b->queue.closed=0;
        b->resume(b->owner);
        return 0;
    }
    /* The owner retained the pre-transaction settings at the fence. */
    return 1;
}
static int stage(void *arg,const FlState *s,U movie){
    FlBridge *b=arg;
    if(!s)return b->queue.closed && !b->queue.count && b->stock_destination(b->owner)==1;
    FlPacket packets[9];
    return b->queue.closed && !b->queue.count && fl_packets(s,b->request_id,packets) &&
           b->send9(b->owner,packets,movie)==1;
}
static int undo(void *arg){
    FlBridge *b=arg;
    return b->restore_previous(b->owner)==1;
}
static void release(void *arg){
    FlBridge *b=arg;
    b->queue.closed=0;
    b->resume(b->owner);
}
int fl_bridge(FlBridge *b,FlOps *ops){
    if(!b||!ops||!b->ui||!b->resume||!b->fence||!b->send9||
       !b->restore_previous||!b->stock_destination)return 0;
    *ops=(FlOps){b,drain,stage,fl_exchange,undo,release};
    return 1;
}
int fl_load(FlUi *a,const FlStorage *io){
    if(!a||!io||!io->read)return 0;
    FlRecord r[2]={{0}};
    int x=io->read(io->ctx,0,&r[0]),y=io->read(io->ctx,1,&r[1]);
    if(x<0||y<0)return 0;
    return fl_restore(a,x==1?r:0,y==1?r+1:0);
}
int fl_save(const FlUi *a,const FlStorage *io){
    /* Non-UI worker receives a frozen committed copy. Keep newest valid slot
       intact, including when writes were coalesced or the last flush failed. */
    FlRecord next,readback={0},old[2]={{0}};
    if(!a||!io||!io->read||!io->replace_sync||!fl_export(a,&next))return 0;
    U slot=0,best=0;
    for(U i=0;i<2;i++){
        int rc=io->read(io->ctx,i,&old[i]);
        if(rc<0)return 0;
        FlUi shadow;
        if(rc==1 && fl_init(&shadow,&a->current.look[0],1) &&
           fl_restore(&shadow,old+i,0) && old[i].generation>best){
            best=old[i].generation;
            slot=1-i;
        }
    }
    if(next.generation<=best||io->replace_sync(io->ctx,slot,&next)!=1||
       io->read(io->ctx,slot,&readback)!=1)return 0;
    const uint8_t *x=(const uint8_t*)&next,*y=(const uint8_t*)&readback;
    for(U i=0;i<sizeof(next);i++)if(x[i]!=y[i])return 0;
    return 1;
}
