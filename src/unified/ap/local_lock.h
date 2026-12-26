/* Six optional class-specific FAST7 body nets. Only the AP detector owns class.
 * Do not turn a local foreground peak into a new AF target, part, or eye. */
#include "fast.h"
static const u8 local_class[]={0,1,3,4,5,6,0,2}; /* P1 -> FAST7 */
static u8 local_weights[200080] __attribute__((aligned(64)));
static int8_t local_arena[46080] __attribute__((aligned(64)));
static A1F_Job local_job;
static A1F_Result local_result[8];
static u32 local_owner,local_pool,local_subject,local_side;
/* Last actual body inference, independent of intervening local refinements. */
static u32 last_key_tele;
/* Optional telemetry ahead of the unchanged SL11 / PH11 / RT10 footers. */
static struct {
    struct { u32 seq,score,hits,decision,pre_us,dma_us,vision_us,post_us,loop_us,roi; } row[256];
    u32 local[9], issued_zoom, skip_focus, magic, size, tail;
} perf11;
static u32 roi_event;
enum { L_NONE,L_NO_MATCH,L_EMPTY,L_AGE,L_HISTORY,L_SCORE,L_SHAPE,L_OFFSET,L_USED };

static struct {
    u32 magic,loaded,issued,runs,accepted,rejected,expired,last_us,last_score,tele,corner,
        lead,io_fail,invalid,bytes,tail;
} small_log;
static void local_init(void) {
    memset(&perf11,0,sizeof(perf11));
    perf11.magic=0x32314650u; perf11.size=sizeof(perf11); perf11.tail=~perf11.magic;
    local_side=96;
    memset(&small_log,0,sizeof(small_log));
    small_log.magic=0x31314c53u;
    small_log.bytes=sizeof(small_log);
    small_log.tail=~small_log.magic;
    local_owner=local_pool=0;
}
static int local_valid(u32 cls,u32 n) {
    const A1F_Header *h=(const A1F_Header *)local_weights;
    return cls<8 && local_class[cls] && n==sizeof(local_weights) &&
        h->class_id==local_class[cls] && h->stage==2 && h->arch==5 &&
        h->arena<=sizeof(local_arena) && a1f_check(local_weights,n)==0;
}
/* Called only on a real specialist cache miss, while the worker pool is idle. */
__attribute__((used,noinline)) static void local_load(u32 cls) {
    static const char *const path[]={0,":/A1MODELS/BIRD_L0_FAST7.BIN",":/A1MODELS/ANIMAL_L0_FAST7.BIN",
        ":/A1MODELS/INSECT_L0_FAST7.BIN",":/A1MODELS/PLANE_L0_FAST7.BIN",
        ":/A1MODELS/CAR_L0_FAST7.BIN",0,":/A1MODELS/HUMAN_L0_FAST7.BIN"};
    u8 drv=0; u32 n=0;
    small_log.loaded=local_owner=0;
    if (cls>=8 || !path[cls]) return;
    if (load_any_drive_suffix(path[cls],local_weights,sizeof(local_weights),&n,&drv)!=0) {
        ++small_log.io_fail; return;
    }
    if (!local_valid(cls,n)) { ++small_log.invalid; return; }
    small_log.loaded=local_owner=cls;
}
