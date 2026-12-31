/* Card-only settings. Executed by menu owner, never in a UI or capture callback. */
extern void ext_restore_pc(u32,u32);
extern int ext_read(u32,void*,u32);
extern int ext_replace(u32,const void*,u32);
extern int ext_available(void);
typedef struct { u32 magic,version,gen,field[13],crc; } ExtCfg;
_Static_assert(sizeof(ExtCfg)==68,"config layout");
static struct {
    ExtCfg want;
    u32 loaded,dirty,pending,tries,blocked,errors;
    u64 due,retry,apply;
} pref;
/* Owner thread only. Wait until saved OFF is known, even if H10 is ready first. */
int r30_selected(void){
    return burst_choice && !(pref.pending & 128u) && (pref.loaded || (pref.dirty & 128u));
}
static u32 pref_crc(const ExtCfg *r,u32 len){
    u32 v=~0u;
    for(u32 i=0;i<len-4;i++){
        v^=((const u8*)r)[i];
        for(int j=0;j<8;j++) v=(v>>1)^(0xedb88320u & (0u-(v&1u)));
    }
    return ~v;
}
static int pref_valid(const ExtCfg *r){
    const u32 *f=r->field;
    if(r->magic!=0x58453141u || r->version!=5 || !r->gen || r->crc!=pref_crc(r,68))return 0;
    return f[0]<=1 && f[1]<=1 && f[2]<=8 && (f[3]==0||f[3]==2) && f[4]<=1 &&
      f[5]<=1 && f[6]<=2 && f[7]<=1 && settings_allowed(V2_DURATION,f[8]) && f[8] && f[9]>=2 && f[9]<=900 && f[10]<=4 && f[11]<=1 && f[12]<=1;
}
static int pref_equal(const ExtCfg *x,const ExtCfg *y){
    for(unsigned i=0;i<sizeof(*x);i++)if(((const u8*)x)[i]!=((const u8*)y)[i])return 0;
    return 1;
}
/* -1 I/O error, -2 divergent generations or unsupported version, 0 empty, 1 valid. */
static int pref_pair(ExtCfg *out,u32 *dest,u32 origin) {
    ExtCfg slot[2]={0};
    int valid[2]={0};
    for(u32 i=0;i<2;i++){
        int n=ext_read(origin+i,&slot[i],origin==8?68:origin==6?64:origin?52:68);
        if(n<0)return -1;
        if(n && (slot[i].magic!=0x58453141u || slot[i].version!=(origin==2?1u:origin==4?2u:origin==6?3u:origin==8?4u:5u)))return -2;
        if(n && origin){
            u32 *v=slot[i].field;
            if(origin==8){
                if(slot[i].crc!=pref_crc(&slot[i],68))continue;
            }else if(origin==6){
                if(v[12]!=pref_crc(&slot[i],64))continue;
                if(!v[9])v[9]=7;
            }else{
                if(v[9]!=pref_crc(&slot[i],52))continue;
                v[9]=7;v[10]=0;v[11]=1;
            }
            /* Old C-key selection cannot consent to changing the shutter button. */
            if(origin!=8)v[12]=0;
            if(v[9]>8 || v[10]>1)continue;
            /* No file lookup. A legacy SD selection must be confirmed again. */
            static const u32 seconds[]={2,5,30,60,120,300,600,900,5};
            if(v[9]==8)v[12]=0;
            v[9]=seconds[v[9]];slot[i].version=5;
            slot[i].crc=pref_crc(&slot[i],68);
        }
        valid[i]=n && pref_valid(&slot[i]);
    }
    if(!valid[0] && !valid[1]){*dest=0;return 0;}
    if(valid[0] && valid[1] && slot[0].gen==slot[1].gen && !pref_equal(slot,slot+1))return -2;
    u32 src=valid[1] && (!valid[0] || slot[1].gen>slot[0].gen);
    *out=slot[src];*dest=1-src;
    return 1;
}
static int pref_latest(ExtCfg *out,u32 *dest){return pref_pair(out,dest,0);}
static u32 pref_get(u32 row){
    if(!row)return uprecap_get_enabled();
    if(row==8)return uprecap_get_win_ms();
    if(row==9)return a1_bulb_choice;
    if(row>8)row--;
    if(row>=NR_ROWS)return 0;
    return settings_get(g_nr_row_key[row]);
}
static void pref_mark(u32 row,u64 now){
    if(row==12)row=8; /* Both dials save the same duration. */
    u32 mask=1u<<(row+(row>=8));
    if(!row)mask|=1u<<8;
    if(row==2)mask|=1u<<3;
    for(u32 i=0;i<13;i++)if(mask&(1u<<i))pref.want.field[i]=pref_get(i);
    pref.pending&=~mask;pref.dirty|=mask;
    pref.due=now+500000000ull;pref.tries=0;
}
static void pref_apply(u32 subj,u64 now){
    u32 *v=pref.want.field;
    if(pref.pending&1u){ext_restore_pc(v[8],v[0]);pref.pending&=~257u;}
    const u8 order[]={6,5,1,2,3,4,7,9,10,11,12};
    for(u32 j=0;j<sizeof(order);j++){
        u32 i=order[j];
        if(i>NR_ROWS || !(pref.pending&(1u<<i)))continue;
        if(i==3 && (pref.pending&(1u<<2)))continue;
        if(i>=2 && i<=4 && !uai_get_enabled())continue;
        if(pref_get(i)==v[i] || settings_set(i==9?EXT_BULB:g_nr_row_key[i-(i>8)],v[i],subj,now))
            pref.pending&=~(1u<<i);
    }
    pref.apply=now+450000000ull;
}
__attribute__((noinline,used)) static void pref_tick(u32 subj,u64 now){
    if(pref.blocked || now<pref.retry || (!pref.loaded && !now))return;
    if(!pref.loaded){
        ExtCfg old={0};u32 target;
        int rc=pref_latest(&old,&target);
        if(!rc){
            rc=pref_pair(&old,&target,8);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            rc=pref_pair(&old,&target,6);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            rc=pref_pair(&old,&target,4);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            /* v1 field 7 may be a placeholder from RT915. Import only the other fields. */
            rc=pref_pair(&old,&target,2);
            if(rc==1){old.gen=0;old.field[7]=1;}
        }
        pref.retry=now+500000000ull;
        if(rc<0){if(rc==-2)pref.blocked=1;return;}
        if(rc==0 && pref.tries<3){pref.tries++;return;}
        pref.loaded=1;pref.tries=0;
        for(u32 i=0;i<13;i++)if(!(pref.dirty&(1u<<i)))pref.want.field[i]=rc?old.field[i]:pref_get(i);
        pref.want.gen=old.gen;
        if(rc)pref.pending=((1u<<13)-1u)&~pref.dirty;
    }
    if(pref.pending && now>=pref.apply)pref_apply(subj,now);
    if(!pref.dirty || now<pref.due || pref.tries>=4)return;
    ExtCfg old={0},check={0},next=pref.want;
    u32 dest;
    int rc=pref_latest(&old,&dest);
    pref.retry=now+1000000000ull;pref.tries++;
    if(rc==-1){pref.errors++;return;}
    if(rc<0 || old.gen!=pref.want.gen || old.gen==~0u){pref.blocked=1;return;}
    next.magic=0x58453141u;next.version=5;next.gen++;
    next.crc=pref_crc(&next,68);
    if(!pref_valid(&next) || !ext_replace(dest,&next,sizeof next) ||
       ext_read(dest,&check,sizeof check)!=1 || !pref_equal(&next,&check)){pref.errors++;return;}
    pref.want=next;pref.tries=0;pref.dirty=0;
}
static void pref_idle(u32 subj,u64 now){
    if(pref.blocked || now<pref.retry || (pref.loaded && !pref.dirty && !pref.pending))return;
    if(!ext_available())return;
    pref_tick(subj,now);
}
