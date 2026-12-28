/* Build an unpublished replacement view. Owner publishes the complete view at
 * a quiescent UI boundary only. Never use a logical UID to subscript Sony's 16 cells. */
#include "fl_ap.h"
typedef FlU U;
static const U base_icon[]={0x2003bb2,0x2003bd0,0x20023ad,0x20023d1};
static uintptr_t getptr(const U *w,U off){return w[off/4]|((uintptr_t)w[off/4+1]<<32);}
static void putptr(U *w,U off,uintptr_t v){w[off/4]=(U)v;w[off/4+1]=(U)(v>>32);}
int fl_icon_state(FlView *v,U uid){
    int k=fl_index(uid);
    for(U i=0;i<4;i++){
        U id=k>0 ? 0x2004024u+i*14+(k-1)*7 : base_icon[i];
        __atomic_store_n(&v->icon[i][42],id,__ATOMIC_RELEASE);
    }
    return k>=0;
}
int fl_build_view(FlView *v,const FlMount *m,FlCallbacks cb){
    if(!v||!m||m->verified!=1||!cb.get||!cb.set||!cb.select||!m->parent||!m->rows||
       m->settings!=1344||m->options!=5163||m->parents!=5163||
       (m->language!=0&&m->language!=1&&m->language!=25)||m->portrait>1)return 0;
    const U *p=m->parent->words;
    uintptr_t b=m->base;
    if(p[0]!=0x200a2fd||p[8]!=198||p[20]!=17||p[25]!=0x633||
       getptr(p,88)!=b+0x4eae1e8||getptr(p,120)!=b+0x18c0340||
       getptr(p,128)!=b+0x192218c||getptr(p,136)!=b+0x19457e8||
       getptr(p,168)!=b+0x18dde6c||getptr(m->rows[5].words,144)!=b+0x18de10c)return 0;
    for(U i=0;i<17;i++){
        const U *x=m->rows[i].words;
        if(x[0]!=1925+i||x[22]!=i||x[23]!=0x633)return 0;
    }
    for(U i=0;i<4;i++)if(!m->icons[i]||m->icons[i][42]!=base_icon[i])return 0;
    for(U i=0;i<4;i++)for(U k=0;k<77;k++)v->icon[i][k]=m->icons[i][k];
    v->parent=*m->parent;
    U *w=v->parent.words;
    w[20]=19;
    putptr(w,88,(uintptr_t)v->rows);
    putptr(w,120,cb.get);putptr(w,128,cb.set);putptr(w,136,cb.select);
    for(U i=0;i<17;i++)v->rows[i+(i>=6?2:0)]=m->rows[i];
    v->rows[0].words[0]=FL_ST;
    for(U i=0;i<2;i++){
        v->rows[6+i]=m->rows[5];
        U *x=v->rows[6+i].words;
        x[0]=FL_X2+i;x[1]=i?0x200a7b9:0x200a754;
        x[3]=0x21c6de6-i;x[16]=0x2004040+7*i;x[17]=0x200404eu+7*i;
        x[22]=17+i;
    }
    v->anchor=v->parent;
    v->anchor.words[20]=8;
    putptr(v->anchor.words,88,(uintptr_t)v->aliases);
    v->aliases[0]=m->rows[1];v->aliases[1]=m->rows[2];v->aliases[2]=m->rows[0];
    for(U i=3;i<8;i++)v->aliases[i]=v->rows[i];
    /* Detail input is owned by our dispatcher. Hidden aliases are read-only
       routing descriptors; Sony's native edit/commit path must be suppressed. */
    v->aliases[6].words[22]=v->aliases[7].words[22]=5;
    return 1;
}
