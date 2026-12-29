/* ILCE-1 4.00. Shared UI and standby state. Never send 17/18 to Sony. */
#include "fl_dial.h"
typedef FlU U;
static FlNative *live;
static U original=~0u;
static U syncing;
static FlDial *cursor;
static int (*at_standby)(void);
void fl_dial_bind(FlDial *d,int (*standby)(void)){
    cursor=d;at_standby=standby;
}
static int allowed(void){
    return live && live->ui->ready && !live->ui->flags && !live->locked() && !live->fl_locked();
}
int fl_attach(FlNative *n,const FlMount *m){
    if(live||!n||!n->ui||!n->ui->ready||!n->ops||!n->get_stock||!n->set_stock||
       !n->select_stock||!n->locked||!n->fl_locked||!n->leave_family)return 0;
    FlCallbacks c={(uintptr_t)fl_get,(uintptr_t)fl_set,(uintptr_t)fl_select};
    if(!fl_build_view(n->view,m,c))return 0;
    live=n;
    original=~0u;
    syncing=0;
    fl_icon_state(n->view,n->ui->current.selected);
    return 1;
}
void fl_detach(void){
    if(live){
        fl_cancel(live->ui);
        fl_icon_state(live->view,5);
        fl_dial_bind(NULL,NULL);
        live=NULL;
    }
}
static U confirmed(void){
    FlUi *a=live->ui;
    return a->ready && (a->active&3u) ? a->current.selected : 5;
}
U fl_get(void){
    if(!live)return 5;
    U stock=live->get_stock();
    if(!allowed())return stock;
    if(live->ui->opened && live->picked==live->ui->ticket)return live->ui->draft.selected;
    return stock==5 ? confirmed() : stock;
}
/* Sony selection callbacks return implementation-dependent values, including
 * zero on real success. Only the verified stock getter is authoritative. */
static U physical(U v,U by_id){
    if(syncing || v>15)return 0;
    syncing=1;
    if(by_id)live->select_stock(v+1925);
    else live->set_stock(v);
    U ok=live->get_stock()==v;
    syncing=0;
    return ok;
}
void fl_forget_preview(void){
    if(!live)return;
    fl_cancel(live->ui);
    live->picked=0;
    original=~0u;
    fl_icon_state(live->view,confirmed());
}
void fl_discard_preview(void){
    if(!live)return;
    U prev=original;
    fl_forget_preview();
    if(prev<16 && prev!=5 && live->get_stock()==5 && !physical(prev,0))
        live->ui->ready=0;
}
U fl_show(U source){
    if(!allowed())return 0;
    if(live->ui->opened)fl_discard_preview();
    live->picked=0;
    live->source=source;
    original=~0u;
    fl_icon_state(live->view,confirmed());
    return fl_begin(live->ui,source);
}
static U choose(U uid,U key,U by_id){
    if(!live || syncing || uid>18 || uid==16)return 0;
    FlUi *a=live->ui;
    if(fl_index(uid)<0){
        fl_forget_preview();
        if(a->active&8u){
            if(!allowed() || !live->leave_family(key,by_id))return 0;
            fl_icon_state(live->view,5);
            return live->get_stock()==uid;
        }
        return physical(uid,by_id);
    }
    if(!allowed()){
        fl_discard_preview();
        return 0;
    }
    if(!a->opened && !fl_show(FL_DIAL))return 0;
    if(original==~0u)original=live->get_stock();
    if(!fl_pick(a,a->ticket,uid))return 0;
    live->picked=a->ticket;
    fl_icon_state(live->view,uid);
    /* Same carrier, different icon. The scalar setter can elide the repaint
       when raw already equals five. Notify through the stock FL option. */
    if(!physical(5,by_id || live->get_stock()==5)){
        fl_discard_preview();
        return 0;
    }
    return 1;
}
/* If Sony delivers the stock 4/5/6 step via the published callback, consume
 * it here before polling. Absolute 17/18 and menu/Fn choices stay absolute. */
static U route(U uid,U key,U by_id){
    if(!live || syncing)return 0;
    if(!cursor || !at_standby || !at_standby())return choose(uid,key,by_id);
    U prev=cursor->valid ? cursor->last : live->get_stock();
    U dest=uid;
    FlUi *a=live->ui;
    if(a->opened && a->opened!=FL_DIAL)return choose(uid,key,by_id);
    if(prev==6 && uid==5)dest=18;
    else if(prev==5 && (uid==4||uid==6)){
        U here=a->opened ? a->draft.selected : confirmed();
        if(uid==6)dest=here==5 ? 17 : here==17 ? 18 : 6;
        else dest=here==18 ? 17 : here==17 ? 5 : 4;
    }
    U ok=choose(dest,key,by_id);
    if(ok)fl_dial_sync(cursor,live->get_stock());
    return ok;
}
U fl_set(U uid){return route(uid,uid,0);}
U fl_select(U key){return route(fl_uid(key),key,1);}
int fl_input(U id,U event,U n,int value){
    if(!live)return 0;
    FlUi *a=live->ui;
    if(!a->opened || !id || id!=a->ticket)return 0;
    if(event==FL_HALF || event==FL_BACK || event==FL_ABORT || event==FL_MODE){
        fl_discard_preview();return 1;
    }
    if(!allowed() || live->get_stock()!=5){fl_discard_preview();return 0;}
    if(event==FL_DETAIL)return fl_adjust(a,id,n,value);
    if(event==FL_RESET){
        int k=fl_index(a->draft.selected);
        if(k<0)return 0;
        a->draft.look[k]=(FlLevels){{0,0,0,k!=0,0,4,3,1}};
        return 1;
    }
    if(event!=FL_ACCEPT || n>1 || (value!=0 && value!=1))return 0;
    int rc=fl_commit(a,id,n,(U)value,live->ops);
    if(rc==FL_REJECT)fl_discard_preview();
    else if(rc!=FL_BUSY)fl_forget_preview();
    return rc;
}
/* Keep one cursor, independent of the three aliases of physical cell 5.
 * A physical step away from 5 is a relative direction, not a logical jump. */
static const U order[]={4,5,17,18,6};
void fl_dial_sync(FlDial *d,U raw){
    d->valid=raw<16;
    d->last=raw;
}
static int advance(FlDial *d,int dir,U movie,U reflect){
    U cur=d->last==5 ? confirmed() : d->last;
    int i=0;
    while(i<5 && order[i]!=cur)i++;
    if(i==5 || i+dir<0 || i+dir>=5)return FL_NO_EDGE;
    U target=order[i+dir];
    U prev=d->last;
    if(fl_index(target)<0){
        if(!live->leave_family(target,0) || live->get_stock()!=target){
            if(live->get_stock()!=prev && !physical(prev,0))live->ui->ready=0;
            return FL_REJECT;
        }
        fl_forget_preview();
        fl_dial_sync(d,target);
        return FL_OK;
    }
    if(!choose(target,target,0)){
        if(live->get_stock()!=prev && !physical(prev,0))live->ui->ready=0;
        return FL_REJECT;
    }
    original=prev;
    int rc=fl_input(live->ui->ticket,FL_ACCEPT,movie,(int)reflect);
    if(rc==FL_OK)fl_dial_sync(d,5);
    else if(rc==FL_BUSY)fl_discard_preview();
    return rc;
}
int fl_dial_step(FlDial *d,int dir,U movie,U reflect){
    if(!live||!d||!d->valid||(dir!=1&&dir!=-1)||movie>1||reflect>1)return FL_REJECT;
    if(!allowed()||live->ui->opened)return FL_BUSY;
    return advance(d,dir,movie,reflect);
}
int fl_dial_poll(FlDial *d,U raw,U movie,U reflect){
    if(!d||!live||movie>1||reflect>1)return FL_REJECT;
    if(!allowed()||live->ui->opened)return FL_BUSY;
    if(raw>15){fl_dial_sync(d,raw);return FL_NO_EDGE;}
    if(!d->valid && (raw==5 || !(live->ui->active&8u))){fl_dial_sync(d,raw);return FL_NO_EDGE;}
    U last=d->last;
    if(d->valid && last==raw)return FL_NO_EDGE;
    if(d->valid && ((last==5 && (raw==4||raw==6)) || (raw==5 && (last==4||last==6))))
        return advance(d,raw>last?1:-1,movie,reflect);
    /* Non-adjacent transition: no fabricated detents. Keep existing Sony choice. */
    if((live->ui->active&8u) && raw!=5){
        int rc=fl_bypass(live->ui,0,live->ops);
        if(rc!=FL_OK)return rc;
        fl_forget_preview();
    }
    fl_dial_sync(d,raw);
    return FL_NO_EDGE;
}
