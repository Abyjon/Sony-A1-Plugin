/* AP only. Integrate disjoint cells, avoiding isolated point samples.
 * Chroma shares each adjacent horizontal pixel pair. */
static void describe(SubjectLook *r) {
    int y=0,u=0,v=0,t=0;
    for(int k=0;k<16;k++){y+=r->f[k];u+=r->cu[k];v+=r->cv[k];}
    r->y=y/16;r->u=u/16;r->v=v/16;
    for(int k=0;k<16;k++)t+=iabs_s32(r->f[k]-r->y);
    r->texture=t/16;
}
static int subject_sample(SubjectLook *r) {
    const u16 *b=g_trk.box;
    int w=b[2]-b[0],h=b[3]-b[1];
    if(w<4 || h<4 || b[2]>g_trk.l1_w || b[3]>g_trk.l1_h)return 0;
    int x0=b[0]+w/8,y0=b[1]+h/8;
    w-=2*(w/8); h-=2*(h/8);
    for(int j=0;j<4;j++)for(int i=0;i<4;i++){
        int x1=x0+i*w/4,x2=x0+(i+1)*w/4;
        int y1=y0+j*h/4,y2=y0+(j+1)*h/4;
        int ysum=0,u=0,v=0,n=(x2-x1)*(y2-y1),k=j*4+i;
        for(int y=y1;y<y2;y++){
            int pos=y*g_trk.l1_w+x1;
            for(int x=x1;x<x2;x++,pos++){
                ysum+=g_cur_y[pos];u+=g_cur_u[pos/2];v+=g_cur_v[pos/2];
            }
        }
        r->f[k]=(ysum+n/2)/n;r->cu[k]=(u+n/2)/n;r->cv[k]=(v+n/2)/n;
    }
    describe(r);
    return 1;
}
static void subject_blend(SubjectLook *a,const SubjectLook *b){
    for(int k=0;k<16;k++){
        a->f[k]=(3*a->f[k]+b->f[k]+2)/4;
        a->cu[k]=(3*a->cu[k]+b->cu[k]+2)/4;
        a->cv[k]=(3*a->cv[k]+b->cv[k]+2)/4;
    }
    describe(a);
}
static int subject_visible(const SubjectLook *a,const SubjectLook *b,int strict){
    int shape=0,chroma=0;
    for(int k=0;k<16;k++){
        shape+=iabs_s32((a->f[k]-a->y)-(b->f[k]-b->y));
        chroma+=iabs_s32(a->cu[k]-b->cu[k])+iabs_s32(a->cv[k]-b->cv[k]);
    }
    return shape<=16*(strict?24:36) && chroma<=16*(strict?28:44) &&
           iabs_s32(a->y-b->y)<=(strict?40:65) &&
           !(a->texture>=8 && b->texture*4<a->texture);
}
/* A cap per step also bounds the total L1 travel (12 px or 3 px).
   Never turn a missing measurement into a new observation. */
__attribute__((used,noinline)) static int prediction_ok(int down,u32 misses,int dx,int dy,int w,int h,u64 ticks){
    int bound=(w<h?w:h)/6+1;
    if(bound>(down?6:3))bound=down?6:3;
    return misses<(down?2u:1u) && ticks<=(down?160000ull:80000ull)
        && dx*dx+dy*dy<=bound*bound;
}
static void subject_begin(int down) {
    if (!down || v10.mode || v10.last_tick-hold.seen>1000000ull) hold.id=hold.doubt=hold.competition=0;
    if (down && !v10.mode && !hold.id && g_trk.active && g_trk.kf_hits>=2 &&
        !g_trk.miss_streak && hold.last==g_trk.trk_id && v10.last_tick-hold.seen<=300000ull)
        hold.id=hold.last;
}
static int subject_accept(int anchor,int down) {
    SubjectLook look;
    hold.passive=0;
    int x=(g_trk.box[0]+g_trk.box[2])/2,y=(g_trk.box[1]+g_trk.box[3])/2;
    int w=g_trk.box[2]-g_trk.box[0],h=g_trk.box[3]-g_trk.box[1];
    if (v10.mode) return 1;
    if (!subject_sample(&look)) {
        if(hold.id) {lock_event|=LOCK_REJECT; conflict_info|=128;}
        return !hold.id;
    }
    if (!down && !anchor && hold.last==g_trk.trk_id && look.texture>=5)
        hold.passive=subject_visible(&hold.ref,&look,1);
    /* No identity evidence on a featureless field, even with a detector hit. */
    if (look.texture<2) {
        int uv=0;
        for(int k=0;k<16;k++)uv+=iabs_s32(look.cu[k]-look.u)+iabs_s32(look.cv[k]-look.v);
        if(uv<32){
            /* A flat paint panel may still have a real outline. Check raw
               variation across the full box before declaring empty. */
            int flat=1;
            for(int j=g_trk.box[1];flat && j<g_trk.box[3];j++)
                for(int i=g_trk.box[0];i<g_trk.box[2];i++){
                    int pos=j*g_trk.l1_w+i;
                    if(iabs_s32(g_cur_y[pos]-look.y)>8 ||
                       iabs_s32(g_cur_u[pos/2]-look.u)+iabs_s32(g_cur_v[pos/2]-look.v)>10){
                        flat=0;break;
                    }
                }
            if(flat){
                lock_event|=LOCK_BLANK|LOCK_REJECT;
                if(!conflict_info)conflict_info=128u|(anchor<<19);
                return 0;
            }
        }
    }
    int update=1;
    if (hold.id) {
        int recover=hold.gap || v10.last_tick-hold.seen>300000ull;
        int dx=iabs_s32(x-hold.x),dy=iabs_s32(y-hold.y);
        int iw=(hold.w+w)/2-dx,ih=(hold.h+h)/2-dy;
        if(iw>w)iw=w;
        if(iw>hold.w)iw=hold.w;
        if(ih>h)ih=h;
        if(ih>hold.h)ih=hold.h;
        int overlap=iw>0 && ih>0?iw*ih:0;
        int near=3*overlap>=hold.w*hold.h+w*h && 4*dx<=hold.w+4 &&
            4*dy<=hold.h+4 && 3*w>=2*hold.w && 2*w<=3*hold.w &&
            3*h>=2*hold.h && 2*h<=3*hold.h;
        /* Interframe motion alone cannot authorize a discontinuous color jump. */
        int jump=!anchor && iabs_s32(look.u-hold.ref.u)+iabs_s32(look.v-hold.ref.v)>96;
        int tight=recover || hold.competition || !near || jump;
        /* At a crossing do not learn the other object's appearance.
           A confirmed unique, continuous anchor always adapts. */
        update=!hold.competition && (near || recover);
        if (!tight && anchor && g_trk.score<400) update=0;
        int slack=recover?32:16;
        if (hold.cls!=g_trk.class_id || w>hold.w*2 || h>hold.h*2 ||
            w*2<hold.w || h*2<hold.h || iabs_s32(x-hold.x)>hold.w/2+slack ||
            iabs_s32(y-hold.y)>hold.h/2+slack ||
            (tight && !subject_visible(&hold.ref,&look,1))) {
            u32 why=(hold.cls!=g_trk.class_id) |
                ((w>hold.w*2 || h>hold.h*2 || w*2<hold.w || h*2<hold.h)<<1) |
                ((iabs_s32(x-hold.x)>hold.w/2+slack || iabs_s32(y-hold.y)>hold.h/2+slack)<<2) |
                ((iabs_s32(look.y-hold.ref.y)>(tight?40:65))<<3) |
                ((iabs_s32(look.u-hold.ref.u)+iabs_s32(look.v-hold.ref.v)>(tight?28:44))<<4) |
                ((hold.ref.texture>=8 && look.texture*4<hold.ref.texture)<<5);
            u32 age=(u32)((v10.last_tick-hold.anchor)/32000ull);
            u32 misses=g_trk.miss_keyframes;
            if(!conflict_info) conflict_info=(why?why:64u) | ((age>255?255:age)<<8) |
                           ((misses>7?7:misses)<<16) | (anchor<<19);
            lock_event|=LOCK_REJECT;
            return 0;
        }
        if (recover) lock_event|=LOCK_BACK;
        if (anchor) {
            g_trk.trk_id=hold.id;
            if (g_trk.kf_hits<2) g_trk.kf_hits=2;
            if (photo.epoch) nc_id=hold.id;
        }
    }
    if (anchor) {
        if (!hold.id || hold.last!=hold.id) hold.ref=look;
        else if(update) subject_blend(&hold.ref,&look);
        hold.anchor=v10.last_tick;
        if (down && g_trk.kf_hits>=2) hold.id=g_trk.trk_id;
    }
    hold.x=x;hold.y=y;hold.w=w;hold.h=h;hold.seen=v10.last_tick;
    hold.last=g_trk.trk_id;hold.cls=g_trk.class_id;hold.gap=0;
    return 1;
}
static int subject_continuous(void) {
    return hold.id && hold.id==g_trk.trk_id && hold.anchor &&
        v10.last_tick-hold.anchor<=6000000ull && v10.last_tick-hold.seen<=300000ull;
}

__attribute__((used,noinline)) static int soft_conflict(u32 streak,u64 elapsed) {
    return streak<=2 && elapsed<=200000ull;
}
__attribute__((used,noinline)) static int keep_verified(int match,u32 doubt,u32 misses,u64 age,int refused) {
    if (!match || doubt || age>6000000ull) return 0;
    return refused || (misses<6 && age<=2400000ull);
}
__attribute__((used,noinline)) static int review_allowed(int down,int crop,u64 age,u32 delta,int valid) {
    return valid && down && !crop && age>500000ull && age<=850000ull &&
        delta && delta<HIST_RING_LEN;
}
