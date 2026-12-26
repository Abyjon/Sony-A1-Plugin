/* AP single writer, CP +920 is a receipt, never a request. */
typedef struct {
    u64 born, tick, until;
    u32 guard,seq,subject,cls,shoot,down;
} WideOwner;
static WideOwner wide;
typedef struct {
    u32 seq,press,shoot,window,focus,guard,receipt,green,age_us,age_frames,subject,stock;
} WindowSample;
static struct {
    WindowSample row[128];
    u32 magic,count,after,tail;
} shot_log;
/* Legacy classifier retained for offline comparisons only.
 * No renewal of the CP capture timestamp or extrapolation past four steps. */
__attribute__((used,noinline)) static int wide_steady(u32 score,u32 hits,u32 w,u32 h,u32 delta_us,
                                                     u64 kf_ticks,u32 motion,u32 pan) {
    return score>=600 && score<=1000 && hits>=2 && w>=64 && w<=640 && h>=48 && h<=426 &&
           delta_us && delta_us<=50000 && kf_ticks<=700000ull && motion<=4 && pan<=4;
}
__attribute__((used,noinline)) static int wide_prefer_l1(u32 shooting,u32 down,u32 active,u32 interval_us) {
    return shooting || (down && active && interval_us>25000u);
}
static void wide_drop(void) {
    wide.guard=0; wide.until=0;
}
__attribute__((used,noinline)) static void wide_publish(u32 guard,u32 flags,u32 seq,u64 tick) {
    /* Trust is decided once, before sending. Publish only an ACKed live ticket. */
    if (!(flags&P1S3_PF_AF_EN) || (flags&P1S3_PF_RT) || !g_trk.active ||
        !g_trk.trk_id || !guard || !seq || !tick) { wide_drop();return; }
    if (wide.subject!=g_trk.trk_id || wide.cls!=g_trk.class_id) wide_drop();
    wide.subject=g_trk.trk_id;wide.cls=g_trk.class_id;
    wide.guard=guard;wide.seq=seq;wide.tick=tick;wide.born=g_last_detect_ns;
}
/* One clock contract with H3-H6. S2 changes are telemetry, never revocations.
 * A publication for the same track can finish painting its last confirmed
 * sample, but a poll must see the actual current guard to renew green. */
__attribute__((used,noinline)) static u32 wide_poll(u64 now,u32 focus,u32 down,u32 shooting,u32 window,u32 cp_focus) {
    u32 receipt=g_cp_snap.wide_guard,seq=g_cp_snap.latest.seq;
    u64 tick=g_cp_snap.latest.capture_tick;
    wide.shoot=shooting;wide.down=down;
    const u64 life=P1S3_WIDE_TICKS*500ull;
    int valid=focus && down && window!=2 && !g_cp_snap.rt.rt_area_mode &&
        g_trk.active && wide.subject==g_trk.trk_id && wide.cls==g_trk.class_id &&
        wide.guard && wide.guard==(g_prop_commit&~1u) && g_prop_active_on_cp && !g_prop_uncertain &&
        seq>=wide.seq && seq-wide.seq<=P1S3_WIDE_FRAMES &&
        tick>=wide.tick && tick-wide.tick<=P1S3_WIDE_TICKS && now>=wide.born && now-wide.born<life;
    int fresh=valid && receipt==wide.guard;
    wide.until=fresh ? wide.born+life : 0;
    return fresh;
}
/* Last shutter window plus separate rolling prehistory. No writes to storage
 * inside the loop. Recorded colour is the AP decision, not an EVF readback. */
/* Keep wide S1 polls even without a shoot-property transition.
 * Append this optional block directly before PF12, after the shutter trace. */
static struct {
    WindowSample row[256];
    u32 magic,count,bytes,tail;
} half_log;
/* Sample cumulative H9 tag errors, not every callback. CP writes its last
 * observation independently of AP sampling. No imputed tag sequence. */
static struct {
    u32 row[256][8],magic,count,bytes,tail;
} pair_log;
__attribute__((used,noinline)) static void pair_sample(void) {
    if (!g_cp_snap.rt.rt_active) return;
    u32 *r=pair_log.row[pair_log.count++&255];
    r[0]=g_cp_snap.latest.seq; r[1]=g_cp_snap.rt.cp_generation;
    r[2]=g_cp_snap.native_kept; r[3]=g_cp_snap.diag[1][10];
    r[4]=g_cp_snap.reject_tag; r[5]=g_cp_snap.reject_local;
    r[6]=g_cp_snap.reject_age; r[7]=g_cp_snap.rt.rt_stock_id;
    pair_log.magic=0x32355452u;pair_log.tail=~pair_log.magic;pair_log.bytes=sizeof(pair_log);
}
static WindowSample pre_shot[32];
static u32 pre_count;
__attribute__((used,noinline)) static void shot_sample(u64 now,u32 down,u32 shooting,u32 window,u32 cp_focus,u32 edge,u32 green) {
    WindowSample s={g_cp_snap.latest.seq,down,shooting,window,cp_focus,g_prop_commit&~1u,
        g_cp_snap.wide_guard,green,wide.guard?(u32)((now-wide.born)/1000):~0u,
        wide.guard?g_cp_snap.latest.seq-wide.seq:~0u,g_trk.trk_id,
        (!g_cp_snap.stock.eye_clear)|((!g_cp_snap.stock.human_clear)<<1)};
    if (!g_cp_snap.rt.rt_area_mode && (down || shooting || edge)) {
        half_log.magic=0x32355748u;
        half_log.tail=~half_log.magic;
        half_log.bytes=sizeof(half_log);
        half_log.row[half_log.count++&255]=s;
    }
    if (edge && shooting) {
        shot_log.magic=0x37355357u;shot_log.tail=~shot_log.magic;shot_log.count=0;
        for(u32 i=pre_count>32?pre_count-32:0;i<pre_count;++i)
            shot_log.row[shot_log.count++]=pre_shot[i&31];
    }
    pre_shot[pre_count++&31]=s;
    if (!shot_log.magic) return;
    if (shooting) shot_log.after=64;
    if (shooting || shot_log.after) {
        shot_log.row[shot_log.count++&127]=s;
        if (!shooting) --shot_log.after;
    }
}
