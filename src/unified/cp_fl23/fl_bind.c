#include "fl_bind.h"
typedef FlU U;
static int put(FlBindings *b,const FlRegistry *r,U kind,U id,uintptr_t from,uintptr_t to){
    if(b->count>=14 || r->replace(r->ctx,kind,id,from,to)!=1)return 0;
    b->changes[b->count++]=(FlChange){kind,id,from,to};
    return 1;
}
int fl_unpublish(FlBindings *b,const FlRegistry *r){
    if(!b||!r||!r->replace)return FL_REJECT;
    if(!b->count)return FL_OK;
    while(b->count){
        FlChange *c=b->changes+b->count-1;
        if(r->replace(r->ctx,c->kind,c->key,c->value,c->old)!=1)return FL_UNKNOWN;
        b->count--;
    }
    fl_detach();
    return FL_OK;
}
int fl_publish(FlBindings *b,FlNative *n,const FlMount *m,const FlRegistry *r,
               const void *stock,size_t bytes,void *ram,size_t size){
    static const U refs[]={0x5063998,0x509c118,0x503a760,0x5097808};
    static const U data[]={0x30dcdf8,0x30dcf30,0x30dd068,0x30dd1a0};
    if(!b||b->count||!r||!r->seal||!r->replace||!n||!m||
       !fl_images(ram,size,stock,bytes)||r->seal(r->ctx,ram,fl_image_size())!=1||
       !fl_attach(n,m))return FL_REJECT;
    FlView *v=n->view;
    b->old=(FlBank){stock,bytes};
    b->overlay=(FlBank){ram,fl_image_size()};
    if(!put(b,r,FL_UXC,0x20008,(uintptr_t)&b->old,(uintptr_t)&b->overlay))goto fail;
    for(U i=0;i<4;i++)
        if(!put(b,r,FL_OSD,refs[i],m->base+data[i],(uintptr_t)v->icon[i]))goto fail;
    if(!put(b,r,FL_SETTING,FL_OWNER,0,(uintptr_t)&v->anchor))goto fail;
    for(U i=0;i<3;i++){
        U key=FL_X2+i;
        if(!put(b,r,FL_OPTION,key,0,(uintptr_t)&v->rows[i==2?0:6+i])||
           !put(b,r,FL_PARENT,key,0,i==2?FL_KEY:FL_OWNER))goto fail;
    }
    if(!put(b,r,FL_PARENT,1925,FL_KEY,FL_OWNER)||
       !put(b,r,FL_SETTING,FL_KEY,(uintptr_t)m->parent,(uintptr_t)&v->parent))goto fail;
    return FL_OK;
fail:
    if(!b->count)fl_detach();
    return fl_unpublish(b,r)==FL_OK?FL_REJECT:FL_UNKNOWN;
}
const char *fl_short(U rid,const char *s){
    if(s&&*s)return s;
    return rid==0x200a754?"FL2":rid==0x200a7b9?"FL3":s;
}
int fl_detail_read(const FlUi *a,U uid,int32_t values[8],U *star){
    if(!a||!values||!star)return 0;
    const FlLevels *p=fl_panel(a,uid);
    if(!p)return 0;
    for(U j=0;j<8;j++)values[j]=p->p[j];
    *star=(U)fl_dirty(a->opened?&a->draft:&a->current,uid);
    return 1;
}
