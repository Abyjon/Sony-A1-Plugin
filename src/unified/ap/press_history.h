/* AP coordinator only. Independent of RT10's sliding frame window. */
#define PH_N 128u
#define PH_MAGIC 0x31314850u
typedef struct {
    u64 start_ns,end_ns;
    u32 number,closed,physical,first_seq,last_seq,first_gen,last_gen,polls,active,frames,
        targets,permits,paired,last_score,first_id,last_id,reason[R_COUNT],lane[2][17];
    V10Event sample[4]; /* first active, first conflict, first permit, last */
} PressRecord;
_Static_assert(sizeof(PressRecord)==632,"PH11 layout");
static struct {
    PressRecord rows[PH_N];
    u32 magic,count,bytes,tail;
} press_log;
static struct {
    u32 open,latch,base[2][17],first_guard;
} ph;
static void press_init(void) {
    memset(&ph,0,sizeof(ph));
    memset(&press_log,0,sizeof(press_log));
    press_log.magic=PH_MAGIC; press_log.tail=~PH_MAGIC; press_log.bytes=sizeof(PressRecord);
}
static PressRecord *press_current(void) { return &press_log.rows[(press_log.count-1)%PH_N]; }
static u32 press_cp(u32 l,u32 i) {
    return i<15 ? g_cp_snap.diag[l][i+1] :
        (i==15 ? g_cp_snap.no_permit[l] : g_cp_snap.wrong_generation[l]);
}
static void press_poll(u32 down,u64 now) {
    const P1S3RtState *rt=&g_cp_snap.rt;
    if (!rt->rt_active) ph.latch=0;
    if (!ph.open) {
        if (!down && (!rt->rt_active || ph.latch)) return;
        ++press_log.count;
        PressRecord *r=press_current();
        memset(r,0,sizeof(*r));
        ph.open=1; ph.first_guard=0;
        r->start_ns=now; r->number=press_log.count; r->first_seq=g_cp_snap.latest.seq;
        for (u32 l=0;l<2;l++) for (u32 i=0;i<17;i++) ph.base[l][i]=press_cp(l,i);
    }
    PressRecord *r=press_current();
    if (down) r->physical=1;
    r->end_ns=now; r->last_seq=g_cp_snap.latest.seq; ++r->polls;
    if (rt->rt_active) {
        ++r->active;
        if (!r->first_gen) r->first_gen=rt->cp_generation;
        r->last_gen=rt->cp_generation;
        if (!r->first_id) r->first_id=rt->rt_stock_id;
        r->last_id=rt->rt_stock_id;
    }
    for (u32 l=0;l<2;l++) for (u32 i=0;i<17;i++) {
        u32 d=press_cp(l,i);
        r->lane[l][i]=d>=ph.base[l][i]?d-ph.base[l][i]:0xffffffffu;
    }
    u32 a=g_cp_snap.applied_guard[0];
    if (ph.first_guard && a>=ph.first_guard && a==g_cp_snap.applied_guard[1]) r->paired=a;
    if (!down && (r->physical || !rt->rt_active)) {
        r->closed=1; ph.open=0; ph.latch=rt->rt_active;
    }
}
/* Wide-only diagnostic in unused first-active tick, overwritten on real RT.
 * low: magic, initial & current mode, class and Sony selector. high: counts. */
static void press_diag(u32 sony,u32 mode,u32 cls,u32 completed,u32 candidates,u32 score,u32 stock) {
    if (!ph.open) return;
    PressRecord *r=press_current();
    if (r->active || r->sample[0].seq) return;
    u64 t=r->sample[0].tick;
    u32 a=(u32)t,b=(u32)(t>>32);
    u32 code=(mode&15)|((cls&15)<<4)|((sony&15)<<8);
    if(!a)a=0x71000000u|code;
    a=(a&0xff000fffu)|(code<<12);
    if(stock)a|=1u<<25;
    if(completed) {
        if ((b&255)<255)++b;
        if(candidates && ((b>>8)&255)<255)b+=256;
        if(score>1000)score=1000;
        if(score>(b>>16))b=(b&65535)|(score<<16);
    }
    r->sample[0].tick=((u64)b<<32)|a;
}
static void press_frame(const V10Event *ev) {
    if (!ph.open) return;
    PressRecord *r=press_current();
    ++r->frames;
    ++r->reason[g_prop_uncertain?R_IO:rt_reason];
    if (ev->flags&F_TARGET) { ++r->targets; r->last_score=g_trk.score; }
    if (ev->flags&F_PERMIT) {
        if (!r->permits++) { r->sample[2]=*ev; ph.first_guard=ev->guard; }
    }
    if (!r->sample[0].seq && (ev->flags&F_ACTIVE)) r->sample[0]=*ev;
    if (!r->sample[1].seq && (ev->flags&F_CONFLICT)) r->sample[1]=*ev;
    /* In wide mode there is no first RT permit. Leave its seq zero
       for legacy readers. A later actual permit always takes precedence. */
    if (!r->active && !r->permits && !(ev->flags&F_AREA)) {
        u32 d[22];
        memcpy(d,&r->sample[2],sizeof(d));
        d[0]=0x314b4c57u;  /* WLK1 */
        d[1]|=1u<<((active_large?2u:g_fast_mode)*2+!!active_interp);
        if(conflict_info) {
            /* First cause, cumulative subsequent causes. Age in 32ms units. */
            if(!(d[1]&0xff00u)) d[1]|=(conflict_info&255u)<<8;
            else d[1]|=(conflict_info&255u)<<16;
            u32 age=(conflict_info>>9)&127;
            d[1]=(d[1]&0xffffffu)|((age>31?31:age)<<24)|(((conflict_info>>16)&7u)<<29);
            d[1]|=1u<<(6+((conflict_info>>19)&1u));
        }
        d[2]+=!!(ev->flags&F_NEW_ANCHOR);
        d[3]+=!!(ev->flags&F_STALE);
        d[4]=0;
        for(u32 i=0;i<8;++i) d[i+5]+=!!(lock_event&(1u<<i));
        if (v10.frame_us>d[13]) d[13]=v10.frame_us;
        if (ev->kf_age_us!=~0u && ev->kf_age_us>d[14]) d[14]=ev->kf_age_us;
        if (g_trk.inter_frames>d[15]) d[15]=g_trk.inter_frames;
        if ((r->sample[3].flags&F_TARGET) && !(ev->flags&F_TARGET)) {
            ++d[16]; d[17]=ev->seq; d[18]=lock_event; d[19]=ev->flags;
        }
        d[20]+=!!(ev->flags&F_MATCH);
        d[21]+=!!(ev->flags&F_PREDICT);
        memcpy(&r->sample[2],d,sizeof(d));
    }
    r->sample[3]=*ev;
}
