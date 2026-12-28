#include "fl_native.h"
typedef FlU U;
static FlNative *live;
static int allowed(void){
    return live && live->ui->ready && !live->ui->flags && !live->locked() && !live->fl_locked();
}
int fl_attach(FlNative *n,const FlMount *m){
    if(live||!n||!n->ui||!n->ui->ready||!n->ops||!n->get_stock||!n->set_stock||
       !n->select_stock||!n->locked||!n->fl_locked||!n->leave_family)return 0;
    FlCallbacks c={(uintptr_t)fl_get,(uintptr_t)fl_set,(uintptr_t)fl_select};
    if(!fl_build_view(n->view,m,c))return 0;
    live=n;
    fl_icon_state(n->view,n->ui->current.selected);
    return 1;
}
void fl_detach(void){
    if(live){
        fl_cancel(live->ui);
        fl_icon_state(live->view,5);
        live=NULL;
    }
}
U fl_get(void){
    if(!live)return 5;
    U stock=live->get_stock();
    if(!allowed())return stock;
    if(live->ui->opened && live->picked==live->ui->ticket)return live->ui->draft.selected;
    return stock==5 && (live->ui->active&3) ? live->ui->current.selected : stock;
}
U fl_show(U source){
    if(!allowed())return 0;
    live->picked=0;
    live->source=source;
    fl_icon_state(live->view,live->ui->current.selected);
    return fl_begin(live->ui,source);
}
static U choose(U uid,U key,U by_id){
    if(!live || uid>18 || uid==16)return 0;
    FlUi *a=live->ui;
    if(fl_index(uid)<0){
        fl_cancel(a);
        fl_icon_state(live->view,a->current.selected);
        if(a->active && (a->active&3)){
            if(live->leave_family(key,by_id)!=1)return 0;
            fl_icon_state(live->view,5);
            return 1;
        }
        return by_id?live->select_stock(key):live->set_stock(key);
    }
    if(!allowed()){
        fl_cancel(a);
        fl_icon_state(live->view,5);
        return 0;
    }
    if(!a->opened && !fl_show(FL_DIAL))return 0;
    if(!fl_pick(a,a->ticket,uid))return 0;
    live->picked=a->ticket;
    fl_icon_state(live->view,uid);
    return 1;
}
U fl_set(U uid){return choose(uid,uid,0);}
U fl_select(U key){return choose(fl_uid(key),key,1);}
int fl_input(U id,U event,U n,int value){
    if(!live)return 0;
    FlUi *a=live->ui;
    if(!a->opened || !id || id!=a->ticket)return 0;
    int rc=1;
    if(!allowed() || event==FL_HALF || event==FL_BACK || event==FL_ABORT || event==FL_MODE){
        fl_cancel(a);
    }else if(live->picked!=id && live->get_stock()!=5){
        fl_cancel(a);
        fl_icon_state(live->view,a->current.selected);
        return 0;
    }else if(event==FL_DETAIL){
        return fl_adjust(a,id,n,value);
    }else if(event==FL_RESET){
        int k=fl_index(a->draft.selected);
        if(k<0)return 0;
        a->draft.look[k]=(FlLevels){{0,0,0,k!=0,0,4,3,1}};
    }else if(event==FL_ACCEPT){
        if(n>1 || (value!=0 && value!=1))return 0;
        rc=fl_commit(a,id,n,(U)value,live->ops);
    }else return 0;
    fl_icon_state(live->view,!allowed()?5:(a->opened?a->draft.selected:a->current.selected));
    return rc;
}
