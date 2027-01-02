/* Card-only settings. Executed by menu owner, never in a UI or capture callback. */
extern void ext_restore_pc(u32,u32);
extern int ext_read(u32,void*,u32);
extern int ext_replace(u32,const void*,u32);
extern int ext_available(void);
typedef struct { u32 magic,version,gen,field[14],crc; } ExtCfg;      /* v6: 72 B on card */
typedef struct { u32 magic,version,gen,field[13],crc; } ExtCfgOld;   /* v5: 68 B legacy */
_Static_assert(sizeof(ExtCfg)==72,"config layout");
_Static_assert(sizeof(ExtCfgOld)==68,"legacy config layout");
static struct {
    ExtCfg want;
    u32 loaded,dirty,pending,tries,blocked,errors;
    u64 due,retry,apply;
} pref;
/* Owner thread only. Wait until saved OFF is known, even if H10 is ready first. */
int r30_selected(void){
    return burst_choice && !(pref.pending & 128u) && (pref.loaded || (pref.dirty & 128u));
}
static u32 pref_crc(const void *r,u32 len){
    u32 v=~0u;
    for(u32 i=0;i<len-4;i++){
        v^=((const u8*)r)[i];
        for(int j=0;j<8;j++) v=(v>>1)^(0xedb88320u & (0u-(v&1u)));
    }
    return ~v;
}
/* Range check shared by legacy 13-field records and current 14-field records. */
static int pref_fields(const u32 *f,u32 n){
    if(!(f[0]<=1 && f[1]<=1 && f[2]<=8 && (f[3]==0||f[3]==2) && f[4]<=1 &&
         f[5]<=1 && f[6]<=2 && f[7]<=1 && settings_allowed(V2_DURATION,f[8]) && f[8] &&
         f[9]>=2 && f[9]<=900 && f[10]<=4 && f[11]<=1 && f[12]<=1))return 0;
    return n<14 || f[13]<=1;
}
static int pref_valid(const ExtCfg *r){
    if(r->magic!=0x58453141u || r->version!=6 || !r->gen || r->crc!=pref_crc(r,72))return 0;
    return pref_fields(r->field,14);
}
static int pref_valid_old(const ExtCfgOld *r){
    if(r->magic!=0x58453141u || r->version!=5 || !r->gen || r->crc!=pref_crc(r,68))return 0;
    return pref_fields(r->field,13);
}
static int pref_equal(const void *x,const void *y,u32 n){
    for(u32 i=0;i<n;i++)if(((const u8*)x)[i]!=((const u8*)y)[i])return 0;
    return 1;
}
/* -1 I/O error, -2 divergent generations or unsupported version, 0 empty, 1 valid.
 * Current v6 record pair: A1EX5A.CFG / A1EX5B.CFG, 72 bytes each. */
static int pref_pair(ExtCfg *out,u32 *dest){
    ExtCfg slot[2]={0};
    int valid[2]={0};
    for(u32 i=0;i<2;i++){
        int n=ext_read(i,&slot[i],72);
        if(n<0)return -1;
        if(n && (slot[i].magic!=0x58453141u || slot[i].version!=6))return -2;
        valid[i]=n && pref_valid(&slot[i]);
    }
    if(!valid[0] && !valid[1]){*dest=0;return 0;}
    if(valid[0] && valid[1] && slot[0].gen==slot[1].gen && !pref_equal(slot,slot+1,72))return -2;
    u32 src=valid[1] && (!valid[0] || slot[1].gen>slot[0].gen);
    *out=slot[src];*dest=1-src;
    return 1;
}
/* Older on-card formats, migrated in memory to v6 (HL field defaults to 0).
 * origin 0 = v5 68 B (A1EX5), 8 = v4 (A1EX4), 6 = v3 (A1EX3), 4 = v2 (A1EX2), 2 = v1 (A1EXT).
 * Callers force gen=0 for migrated records so the next save rewrites a clean v6 slot. */
static int pref_legacy(ExtCfg *out,u32 *dest,u32 origin) {
    ExtCfgOld slot[2]={0};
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
        valid[i]=n && pref_valid_old(&slot[i]);
    }
    if(!valid[0] && !valid[1]){*dest=0;return 0;}
    if(valid[0] && valid[1] && slot[0].gen==slot[1].gen && !pref_equal(slot,slot+1,68))return -2;
    u32 src=valid[1] && (!valid[0] || slot[1].gen>slot[0].gen);
    memset(out,0,sizeof *out);
    out->magic=slot[src].magic;out->version=6;out->gen=slot[src].gen;
    memcpy(out->field,slot[src].field,sizeof slot[src].field);
    out->crc=pref_crc(out,72);
    *dest=1-src;
    return 1;
}
static int pref_latest(ExtCfg *out,u32 *dest){return pref_pair(out,dest);}
/* Field index 0..13 -> live value. Field 13 is the histogram-level toggle. */
static u32 pref_get(u32 row){
    if(!row)return uprecap_get_enabled();
    if(row==8)return uprecap_get_win_ms();
    if(row==9)return a1_bulb_choice;
    if(row==13)return settings_get(EXT_HL);
    if(row>8)row--;
    if(row>=NR_ROWS)return 0;
    return settings_get(g_nr_row_key[row]);
}
/* Menu row -> config field. Rows 8..12 share fields 9..12 (BULB dials both map to
 * field 9); row 13 (histogram level) owns field 13 and persists like any other row. */
static void pref_mark(u32 row,u64 now){
    if(row>13)return;
    u32 f;
    if(row==13)f=13;
    else if(row==12)f=9;          /* Both BULB dials save the same duration field. */
    else if(row>=8)f=row+1;       /* Rows 8..11 -> fields 9..12. */
    else f=row;                   /* Rows 0..7 -> fields 0..7. */
    u32 mask=1u<<f;
    if(!row)mask|=1u<<8;
    if(row==2)mask|=1u<<3;
    for(u32 i=0;i<14;i++)if(mask&(1u<<i))pref.want.field[i]=pref_get(i);
    pref.pending&=~mask;pref.dirty|=mask;
    pref.due=now+500000000ull;pref.tries=0;
}
static void pref_apply(u32 subj,u64 now){
    u32 *v=pref.want.field;
    if(pref.pending&1u){ext_restore_pc(v[8],v[0]);pref.pending&=~257u;}
    const u8 order[]={6,5,1,2,3,4,7,13,9,10,11,12};
    for(u32 j=0;j<sizeof(order);j++){
        u32 i=order[j];
        if(i>NR_ROWS || !(pref.pending&(1u<<i)))continue;
        if(i==3 && (pref.pending&(1u<<2)))continue;
        if(i>=2 && i<=4 && !uai_get_enabled())continue;
        u32 key=i==9?EXT_BULB:i==13?EXT_HL:g_nr_row_key[i-(i>8)];
        if(pref_get(i)==v[i] || settings_set(key,v[i],subj,now))
            pref.pending&=~(1u<<i);
    }
    pref.apply=now+450000000ull;
}
__attribute__((noinline,used)) static void pref_tick(u32 subj,u64 now){
    if(pref.blocked || now<pref.retry || (!pref.loaded && !now))return;
    if(!pref.loaded){
        ExtCfg old={0};u32 target;
        int rc=pref_pair(&old,&target);
        if(!rc){
            rc=pref_legacy(&old,&target,0);   /* v5 68-byte files (same A1EX5 slots) */
            if(rc==1)old.gen=0;
        }
        if(!rc){
            rc=pref_legacy(&old,&target,8);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            rc=pref_legacy(&old,&target,6);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            rc=pref_legacy(&old,&target,4);
            if(rc==1)old.gen=0;
        }
        if(!rc){
            /* v1 field 7 may be a placeholder from RT915. Import only the other fields. */
            rc=pref_legacy(&old,&target,2);
            if(rc==1){old.gen=0;old.field[7]=1;}
        }
        pref.retry=now+500000000ull;
        if(rc<0){if(rc==-2){pref.blocked=1;uprecap_log_pref(2u,0xFFFFFFFDu,target);}return;}
        if(rc==0 && pref.tries<3){pref.tries++;return;}
        pref.loaded=1;pref.tries=0;
        uprecap_log_pref(6u,rc?1u:0u,(u32)old.gen);
        for(u32 i=0;i<14;i++)if(!(pref.dirty&(1u<<i)))pref.want.field[i]=rc?old.field[i]:pref_get(i);
        pref.want.gen=old.gen;
        if(rc)pref.pending=((1u<<14)-1u)&~pref.dirty;
    }
    if(pref.pending && now>=pref.apply)pref_apply(subj,now);
    if(!pref.dirty || now<pref.due || pref.tries>=4)return;
    ExtCfg old={0},next=pref.want;
    u32 dest;
    int rc=pref_latest(&old,&dest);
    pref.retry=now+1000000000ull;pref.tries++;
    if(rc==-1){pref.errors++;uprecap_log_pref(1u,pref.errors,(u32)pref.want.gen);return;}
    if(rc<0){pref.blocked=1;uprecap_log_pref(2u,(u32)rc,(u32)dest);return;}
    /* Card generation is authoritative. Adopting it (instead of latching
     * blocked) recovers both a reboot race and a write whose confirmation was
     * lost; the next attempt then writes gen+1 to the free slot. */
    if(old.gen!=pref.want.gen || old.gen==~0u){
        pref.want.gen=(old.gen==~0u)?0u:old.gen;
        pref.tries=0;pref.retry=now;
        uprecap_log_pref(3u,old.gen,(u32)dest);
        return;
    }
    next.magic=0x58453141u;next.version=6;next.gen=old.gen+1u;
    next.crc=pref_crc(&next,72);
    if(!pref_valid(&next) || !ext_replace(dest,&next,sizeof next)){
        pref.errors++;uprecap_log_pref(4u,pref.errors,(u32)dest);return;
    }
    pref.want=next;pref.tries=0;pref.dirty=0;
    uprecap_log_pref(5u,next.gen,(u32)dest);
}
static void pref_idle(u32 subj,u64 now){
    if(pref.blocked || now<pref.retry || (pref.loaded && !pref.dirty && !pref.pending))return;
    if(!ext_available())return;
    pref_tick(subj,now);
}
