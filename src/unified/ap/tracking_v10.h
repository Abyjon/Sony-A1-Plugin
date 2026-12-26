/* Included once from unified_ai.c. Single AP coordinator writer.
 * Keep AP monotonic and CP counter timestamps in their own domains.
 * The 2 MHz conversion follows P1S3_MAX_TICK_AGE; retain raw capture ticks.
 * The status prefix and both archived image offsets are unchanged. */
#define V10_MAGIC 0x30315452u
#define V10_N 256u
enum { F_AREA=1, F_ACTIVE=2, F_STOCK=4, F_KF=8, F_MATCH=16, F_PREDICT=32,
       F_SEND=64, F_PERMIT=128, F_STALE=256, F_LOCAL=512, F_TARGET=1024,
       F_S1=2048, F_NEW_ANCHOR=4096, F_CONFLICT=8192, F_SHOOT=16384, F_RESNAP_FAIL=32768 };
typedef struct {
    u64 tick, ap_ns;
    u32 seq, gen, native_id, subject, cls, flags;
    u32 kf_seq, kf_age_us, position_age_us, ap_cost_us;
    u32 guard, af_guard, yc_guard, hud;
    u16 x,y,w,h, nx,ny,nw,nh;
} V10Event;
typedef char check_v10_record[sizeof(V10Event)==88 ? 1:-1];
typedef char check_v10_header[__builtin_offsetof(P1S3StatusHeader,v10)==752 ? 1:-1];
static struct {
    V10Event ring[V10_N];
    u32 magic, count, bytes, tail;
} v10_log;
static struct {
    u64 last_tick, observation, kf_tick;
    u32 seq, mode, frame_us, kf_seq, obs_id, guard_start, pressed, press_no;
} v10;
static u32 v10_us(u64 ticks) {
    return ticks/2>0xfffffffeu ? 0xfffffffeu : (u32)(ticks/2);
}
static void v10_hist(u32 *h, u32 us) {
    static const u32 upper[]={9000,18000,25000,35000,50000,100000,200000};
    u32 i=0;
    while (i<7 && us>upper[i]) ++i;
    ++h[i];
}
static u32 *v10_bins(void) { return &g_st.v10[4+32*v10.mode]; }
#include "press_history.h"
static void v10_init(void) {
    press_init();
    memset(&v10,0,sizeof(v10));
    memset(&v10_log,0,sizeof(v10_log));
    v10_log.magic=g_st.v10[0]=V10_MAGIC;
    v10_log.tail=~V10_MAGIC;
    v10_log.bytes=sizeof(V10Event);
}
__attribute__((used,noinline)) static int v10_begin(const P1S3HistSlot *cur, u32 mode) {
    if (!cur->capture_tick || !cur->seq || cur->seq==v10.seq || cur->capture_tick<=v10.last_tick) return 0;
    u32 same=v10.seq && v10.mode==mode;
    v10.frame_us=v10.seq?v10_us(cur->capture_tick-v10.last_tick):16667;
    v10.mode=mode;
    u32 *b=v10_bins();
    ++b[0];
    if (same) {
        v10_hist(b+8,v10.frame_us);
        if (v10.frame_us>b[7]) b[7]=v10.frame_us;
        if (cur->seq>v10.seq) b[1]+=cur->seq-v10.seq-1;
    }
    if (!same || v10.frame_us>150000) v10.kf_seq=v10.obs_id=0;
    v10.last_tick=cur->capture_tick;
    v10.seq=cur->seq;
    v10.guard_start=g_prop_commit;
    return 1;
}
static void v10_record(u32 flags, u64 start) {
    const P1S3RtState *rt=&g_cp_snap.rt;
    u32 *b=v10_bins();
    V10Event *r=&v10_log.ring[v10_log.count++ % V10_N];
    memset(r,0,sizeof(*r));
    r->tick=v10.last_tick; r->ap_ns=start; r->seq=v10.seq;
    r->gen=rt->cp_generation; r->native_id=rt->rt_stock_id;
    if (r->native_id) {
        r->nx=rt->raw_x; r->ny=rt->raw_y; r->nw=rt->raw_w; r->nh=rt->raw_h;
    }
    if (g_trk.active) {
        r->subject=g_trk.trk_id; r->cls=g_trk.class_id;
        r->x=g_trk.box[0]; r->y=g_trk.box[1];
        r->w=g_trk.box[2]-r->x; r->h=g_trk.box[3]-r->y;
    }
    r->flags=flags|(v10.mode?F_AREA:0)|(rt->rt_active?F_ACTIVE:0);
    if ((r->flags&F_S1) && !v10.pressed) ++v10.press_no;
    v10.pressed=(r->flags&F_S1)!=0;
    r->flags|=v10.press_no<<16;
    if (g_prop_commit!=v10.guard_start && !g_prop_uncertain) {
        r->guard=g_prop_commit&~1u;
        if (g_prop_active_on_cp) {
            r->flags |= F_SEND;
            if (g_cur_rt_engaged) r->flags |= F_PERMIT;
        }
    }
    r->af_guard=g_cp_snap.applied_guard[0]; r->yc_guard=g_cp_snap.applied_guard[1];
    r->hud=uhud_v10_sample();
    r->kf_seq=v10.kf_seq;
    r->kf_age_us=r->kf_seq?v10_us(r->tick-v10.kf_tick):0xffffffffu;
    r->position_age_us=0xffffffffu;
    r->ap_cost_us=(u32)((clock_ns(CLOCK_MONOTONIC)-start)/1000ull);
    if (flags&F_KF) { ++b[2]; v10_hist(b+16,r->kf_age_us); }
    if (flags&F_MATCH) ++b[3];
    if (flags&F_PREDICT) ++b[4];
    if (flags&F_STALE) ++b[5];
    if (r->flags&F_PERMIT) ++b[6];
    if (r->subject && (flags&F_TARGET)) {
        if (flags&F_MATCH) { v10.observation=r->tick; v10.obs_id=r->subject; }
        else if (flags&F_NEW_ANCHOR) { v10.observation=v10.kf_tick; v10.obs_id=r->subject; }
        if (v10.obs_id==r->subject) {
            r->position_age_us=v10_us(r->tick-v10.observation);
            v10_hist(b+24,r->position_age_us);
        }
    }
    press_frame(r);
    g_st.v10[1]=v10_log.count;
    g_st.v10[2]=r->seq;
    g_st.v10[3]=r->flags;
}
/* Velocity is expressed per nominal 16.67 ms. Limit extrapolation on stalls. */
static i32 v10_predict(i32 velocity) {
    return velocity*iclamp_s32((i32)v10.frame_us,4000,50000)/16667;
}
static i32 v10_velocity(i32 delta) {
    return iclamp_s32(delta*16667/iclamp_s32((i32)v10.frame_us,4000,100000),-12,12);
}
static i32 velocity_filter(i32 previous,i32 delta) {
    i32 now=v10_velocity(delta);
    if (v10.frame_us>50000 || now*previous<0) return now;
    return (previous+now)/2;
}
/* Filtration stays in Q4 L0 px per 8.333 ms until the final wire step.
 * +13/20 current velocity. Reject direction reversals and outlier jumps
 * in BOTH axes. A full four-tick lead is limited to 30% of the side. */
typedef struct {
    i32 x,y,vx,vy;
    u32 subject,prev,epoch,primed;
} WideLead;
static WideLead wide_motion;
static i32 lead_axis(i32 speed,i32 side) {
    i32 lim=iclamp_s32(side*3/20,0,3);
    return iclamp_s32((speed+(speed>=0?8:-8))/16,-lim,lim);
}
__attribute__((used,noinline)) static void lead_step(WideLead *m,i32 dx,i32 dy,i32 dt,i32 w,i32 h) {
    lead_x=lead_y=0;
    if (dt<7500 || dt>42000) { m->primed=0; return; }
    dx=(dx*133328+(dx>=0?dt/2:-dt/2))/dt;
    dy=(dy*133328+(dy>=0?dt/2:-dt/2))/dt;
    if (dx>256 || dx< -256 || dy>256 || dy< -256) { m->primed=0; return; }
    i32 ex=dx-m->vx,ey=dy-m->vy;
    if (!m->primed || dx*m->vx+dy*m->vy<0 || ex*ex+ey*ey>=40*40) {
        m->vx=dx; m->vy=dy; m->primed=1;
        return;
    }
    m->vx=(13*dx+7*m->vx)/20;
    m->vy=(13*dy+7*m->vy)/20;
    lead_x=lead_axis(m->vx,w);
    lead_y=lead_axis(m->vy,h);
}
static void wide_lead(int matched) {
    WideLead *m=&wide_motion;
    lead_x=lead_y=0;
    if (v10.mode || !matched || !g_trk.active || !g_trk.trk_id || g_trk.eye_valid ||
        g_trk.kf_hits<2 || g_trk.score<400 || !rt_recent_anchor()) {
        m->subject=m->primed=0; return;
    }
    i32 cx=g_trk.box[0]+g_trk.box[2],cy=g_trk.box[1]+g_trk.box[3];
    if (m->subject==g_trk.trk_id && m->epoch==g_track_epoch &&
        v10.seq>m->prev && v10.seq-m->prev<=5)
        lead_step(m,cx-m->x,cy-m->y,(i32)v10.frame_us,
                  g_trk.box[2]-g_trk.box[0],g_trk.box[3]-g_trk.box[1]);
    else m->primed=0;
    m->epoch=g_track_epoch; m->subject=g_trk.trk_id; m->prev=v10.seq; m->x=cx; m->y=cy;
}
static int v10_coast_ok(const L1Tracker *t) {
    if (!t->active || !t->trk_id || v10.obs_id!=t->trk_id || v10.last_tick<v10.observation) return 0;
    u32 w=t->box[2]-t->box[0], h=t->box[3]-t->box[1];
    u32 budget=(w<16 || h<16 || t->score<400 || t->kf_hits<2)?65000:
               (w<32 || h<32 || t->score<500)?125000:250000;
    if (v10.mode) budget=65000;
    return v10_us(v10.last_tick-v10.observation)<=budget;
}
__attribute__((used,noinline)) static int v10_fresh_result(const P1S3HistSlot *cur, int local) {
    return g_infer_cap_tick && cur->capture_tick>=g_infer_cap_tick &&
        cur->capture_tick-g_infer_cap_tick<=(local?120000ull:(v10.mode||g_cp_snap.rt.rt_active?900000ull:(next_job_large?850000ull:500000ull))) &&
        cur->seq>=g_infer_seq && cur->seq-g_infer_seq<HIST_RING_LEN &&
        (!g_cp_snap.rt.rt_active || g_infer_seq>=g_cp_snap.rt.cp_generation ||
         (!local && g_infer_seq+16u>=g_cp_snap.rt.cp_generation && cur->capture_tick-g_infer_cap_tick<=500000ull));
}
