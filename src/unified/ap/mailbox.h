/* Only coordinator owns latest (g_yc_cur), history and diagnostics. The worker
 * acquires a frozen copy on g_async_gen, returns it on g_async_state DONE.
 * A pending frame is valid only within the current DMA iteration. */
typedef struct {u32 seq,epoch,mask,mode;u64 tick;} MailKey;
typedef struct {MailKey latest,flight;u64 sent,start,end;u32 id,returned,pending,failed;} Mail;
static Mail mb;
typedef struct {u32 id,seq,epoch,mode,flags,wake,run,collect,age,reason;} MailRow;
static struct {
 MailRow row[64];
 u32 overwritten,late,count,magic;
} mb_log;
static u64 protect_until;
static u32 mb_us(u64 end,u64 start){
 if(end<start)return ~0u;
 u64 v=(end-start)/1000;
 return v>=0xffffffffu?0xffffffffu:(u32)v;
}
__attribute__((used,noinline)) static int mb_offer(u32 seq,u64 tick,u32 epoch,u32 mask,u32 mode,u32 state){
 if(!seq||!tick||!mask||state>2)return 0;
 if(mb.latest.epoch==epoch && (seq<=mb.latest.seq||tick<=mb.latest.tick))return 0;
 if(mb.pending)++mb_log.overwritten;
 mb.latest=(MailKey){seq,epoch,mask,mode,tick};mb.pending=1;
 return state!=1;
}
__attribute__((used,noinline)) static int mb_send(u32 state,u64 now){
 if(!mb.pending||state==1||state>2)return 0;
 mb.flight=mb.latest;mb.pending=0;
 if(!++mb.id)++mb.id;
 mb.sent=now;mb.returned=mb.failed=0;
 return 1;
}
__attribute__((used,noinline)) static void mb_done(u64 end){
 mb.end=end;mb.returned=mb.id;
}
__attribute__((used,noinline)) static u32 mb_reason(u32 epoch,u32 mask,u32 mode,u32 seq,u64 tick){
 if(!mb.id||mb.returned!=mb.id)return 1;
 if(epoch!=mb.flight.epoch||mask!=mb.flight.mask||mode!=mb.flight.mode)return 2;
 if(seq<mb.flight.seq||tick<mb.flight.tick)return 3;
 if(mb.failed)return 4;
 return 0;
}
static void mb_record(u32 why,u32 flags,u64 tick,u64 now){
 MailRow*r=&mb_log.row[mb_log.count++%64];
 *r=(MailRow){mb.id,mb.flight.seq,mb.flight.epoch,mb.flight.mode,flags,
  mb_us(mb.start,mb.sent),mb_us(mb.end,mb.start),mb_us(now,mb.end),
  tick<mb.flight.tick?~0u:(u32)((tick-mb.flight.tick)/2),why};
}
