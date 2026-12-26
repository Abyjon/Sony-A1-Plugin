/* 96x96 L0: 16..64 L0 body pixels. Never delay a necessary global refresh. */
/* Subview of the same 96-square DMA. No padding, no second fetch.
 * L1 side -> L0 context rounded up in groups of 8. Keep full context
 * at borders and for classes with no paired context evaluation. */
__attribute__((used,noinline)) static u32 local_context(u32 cls,u32 side,u32 ox,u32 oy,u32 height) {
    if (!ox || !oy || ox>=544 || oy+96>=height || side<8 || side>32) return 96;
    u32 scale=cls==1 || cls==3 ? 6 : cls==4 ? 8 : (cls==2 || cls==5 || cls==7) ? 7 : 0;
    if (!scale) return 96;
    u32 n=((side*scale+15)/16)*8;
    return n<48?48:n>96?96:n;
}
/* Route by spatial confidence. A local result never extends the detector
 * age, a fresh position never extends identity, and a crop must be followed
 * by a full keyframe before another tele keyframe can be scheduled. */
enum { ROI_FULL, ROI_WIDE, ROI_PRECISE };
__attribute__((used,noinline)) static u32 roi_choice(u32 side,u32 anchor_us,u32 obs_us,
                                                    u32 misses,u32 movement,u32 confident) {
    if (side<4 || side>68 || anchor_us>450000 || obs_us>65000 || misses>=2 || movement>80)
        return ROI_FULL;
    if (misses || !confident || anchor_us>=210000 || obs_us>25000 || movement>12)
        return ROI_WIDE;
    return ROI_PRECISE;
}
static u32 current_roi_choice(void) {
    if (!g_trk.active || !g_trk.trk_id || g_trk.trk_id!=rt_anchor_id || !rt_anchor_tick ||
        v10.obs_id!=g_trk.trk_id || !v10.observation || !g_trk.kf_hits) return ROI_FULL;
    u32 side=g_trk.box[2]-g_trk.box[0],h=g_trk.box[3]-g_trk.box[1];
    if (side<h) side=h;
    const HistMotionSlot *m=&g_hist_ring[(g_hist_head+HIST_RING_LEN-1)%HIST_RING_LEN];
    u32 observed=m->valid && m->obj_ok && m->seq==v10.seq && m->epoch==g_track_epoch;
    u32 step=observed?2u*(iabs_s32(m->obj_dx)+iabs_s32(m->obj_dy)):0;
    u32 miss=g_trk.miss_keyframes+(g_trk.miss_streak!=0);
    u32 confident=observed && g_trk.score>=500 && v10.frame_us<=42000 &&
        (roi_event==L_NONE || roi_event==L_USED);
    return roi_choice(side,v10_us(v10.last_tick-rt_anchor_tick),
                      v10_us(v10.last_tick-v10.observation),miss,step,confident);
}
/* Reject truncated objects at internal crop boundaries before any remap.
 * A real sensor boundary is permitted. Candidate loss triggers a full scan. */
__attribute__((used,noinline)) static int tele_complete(const u16 *b,u32 x,u32 y,u32 h) {
    return b[0]<b[2] && b[1]<b[3] && b[2]<=320 && b[3]<=h &&
        (!x || b[0]>1) && (!y || b[1]>1) && (x==320 || b[2]+1u<320u) && (y==h || b[3]+1u<h);
}
static void tele_filter(P1DetResult *det,u32 x,u32 y,u32 h) {
    if ((det->body_valid && !tele_complete(det->body_box_l1,x,y,h)) ||
        (det->head_valid && !tele_complete(det->head_box_l1,x,y,h)))
        memset(det,0,sizeof(*det));
}
/* Use spare time after an accepted keyframe. A fast crop may correct
 * position but can never refresh the age of the class detector. */
__attribute__((used,noinline)) static int local_budget(u32 side,u32 age,u32 lag,u32 step,u32 burst,u32 score) {
    return side>=8 && side<=36 && age<245000 && lag<=42000 && step<=12 &&
        burst<3 && score>=450 && (side>=12 || score>=550);
}
__attribute__((used,noinline)) static int local_eligible(u32 cls) {
    int w=g_trk.box[2]-g_trk.box[0], h=g_trk.box[3]-g_trk.box[1];
    int side=w>h?w:h;
    const HistMotionSlot *m=&g_hist_ring[(g_hist_head+HIST_RING_LEN-1)%HIST_RING_LEN];
    if (!m->valid || m->epoch!=g_track_epoch || m->seq!=v10.seq || (!m->obj_ok && v10.seq!=v10.kf_seq)) return 0;
    return cls && cls==local_owner && g_trk.active && g_trk.class_id==cls &&
        g_trk.trk_id && !g_trk.miss_keyframes && !g_trk.miss_streak && !g_trk.eye_valid &&
        g_trk.kf_hits && w>=4 && h>=4 && rt_recent_anchor() &&
        v10.obs_id==g_trk.trk_id && v10.observation && v10.last_tick==v10.observation &&
        (roi_event==L_NONE || roi_event==L_USED) &&
        local_budget(side,v10_us(v10.last_tick-rt_anchor_tick),v10.frame_us,
            2u*(iabs_s32(g_hist_ring[(g_hist_head+HIST_RING_LEN-1)%HIST_RING_LEN].obj_dx)+
                iabs_s32(g_hist_ring[(g_hist_head+HIST_RING_LEN-1)%HIST_RING_LEN].obj_dy)),
            g_spec_local_burst_cnt,g_trk.score);
}
__attribute__((used,noinline)) static int local_correct(u32 cls,u32 subject,const A1F_Result *r,u32 ox,u32 oy,i32 dx,i32 dy) {
    roi_event=L_SCORE;
    if (!cls || cls>=8 || cls!=local_owner || cls!=g_trk.class_id || subject!=g_trk.trk_id ||
        !g_trk.active || g_trk.eye_valid || g_trk.miss_streak || g_trk.miss_keyframes ||
        r->class_id!=local_class[cls] || r->score<550 || r->score>1000) return 0;
    roi_event=L_SHAPE;
    if (r->x1<=r->x0 || r->y1<=r->y0 || r->x1>local_side || r->y1>local_side) return 0;
    i32 w=g_trk.box[2]-g_trk.box[0],h=g_trk.box[3]-g_trk.box[1];
    i32 rw=r->x1-r->x0,rh=r->y1-r->y0;
    if (rw<w || rh<h || rw>4*w || rh>4*h) return 0;
    /* Match delayed observation to the current YUV track, not the crop centre. */
    i32 ex=(i32)(ox+(r->x0+r->x1)/2)+2*dx-g_trk.box[0]-g_trk.box[2];
    i32 ey=(i32)(oy+(r->y0+r->y1)/2)+2*dy-g_trk.box[1]-g_trk.box[3];
    roi_event=L_OFFSET;
    if (ex>w/2+2 || ex< -w/2-2 || ey>h/2+2 || ey< -h/2-2) return 0;
    roi_event=L_USED;
    tracker_shift_box(&g_trk,iclamp_s32(ex/4,-2,2),iclamp_s32(ey/4,-2,2));
    return 1;
}
__attribute__((used,noinline)) static void local_consume(int matched,u32 seq) {
    i32 dx=0,dy=0; u32 steps=0;
    ++small_log.runs;
    small_log.last_us=g_infer_us;
    small_log.last_score=g_infer_local_refined?local_result[0].score:0;
    u32 prior_burst=g_spec_local_burst_cnt;
    g_spec_local_burst_cnt=SPEC_LOCAL_BURST_MAX;
    /* v10_fresh_result independently requires <=60 ms. Monitor may run
     * at 120 Hz. Every AP motion sample in this interval must be observed. */
    if (!matched) roi_event=L_NO_MATCH;
    else if (!g_infer_local_refined) roi_event=L_EMPTY;
    else if (seq-g_infer_seq>7) roi_event=L_AGE;
    else {
        roi_event=L_HISTORY;
        int valid=hist_ring_propagate(g_infer_seq,seq,g_track_epoch,1,&dx,&dy,&steps);
        for (u32 k=0;k<steps && valid;++k) {
            const HistMotionSlot *m=&g_hist_ring[(g_hist_head+HIST_RING_LEN-1-k)%HIST_RING_LEN];
            if (!m->valid || !m->obj_ok || m->seq<=g_infer_seq || m->epoch!=g_track_epoch) valid=0;
        }
        if (valid) local_correct(g_infer_cls,local_subject,local_result,g_infer_local_ox,g_infer_local_oy,dx,dy);
    }
    ++perf11.local[roi_event];
    if (roi_event==L_USED) { ++small_log.accepted; g_spec_local_burst_cnt=prior_burst+1u; }
    else ++small_log.rejected;
}
