/* ILCE-1 4.00, graphics thread only. One complete text layer or the old RLE panel. */
typedef struct {const char *s; u8 px,advance;} NtGlyph;
#include "notice_fonts.h"
#define NT_CALL(name,ret,...) ((ret(*)(__VA_ARGS__))(g_hud_libobj_base+NT_##name))
#define NT_ONE(name,p) NT_CALL(name,void,void *)(p)
#define NT_SET(name,p,v) NT_CALL(name,void,void *,u32)(p,v)
enum { NT_CAP=24 };
typedef struct { u16 x,y; u32 id; Ink ink; } NtCmd;
typedef struct {
    /* appFw Text widget embeds MultiLineTextSprite at +828, next field +a08. */
    u8 mem[0x200] __attribute__((aligned(16)));
    NtCmd last;
    u8 valid,visible;
} NtSlot;
static NtSlot nt_pool[NT_CAP];
static NtCmd nt_cmd[NT_CAP];
static u32 nt_n,nt_used,nt_collect,nt_broken,nt_checked,nt_pending;
static int nt_available(u32 expected_face) {
    if (nt_broken) return 0;
    if (!nt_checked) {
        for (u32 i=0;i<sizeof(nt_words)/sizeof(nt_words[0]);i++)
            if (rd_le32((void *)(g_hud_libobj_base+nt_words[i][0]))!=nt_words[i][1]) {
                return 0;
            }
        nt_checked=1;
    }
    /* ResourceManager's own successfully registered font names, not a file handle.
       11a214..11a224 publishes the count, table and namespace flag. */
    const u8 *rm=*(const u8 *volatile *)(g_hud_libobj_base+0x2d2168u);
    if (!rm || ((u64)rm&7u) || !*(void *const *)(rm+0x20) || rm[0x41]!=1 ||
        !rm[0x40] || rm[0x40]>32 || *(const u8 *const *)(rm+0x38)!=rm+0x90) return 0;
    for (u32 i=0;i<rm[0x40];i++)
        if (rd_le32(rm+0x90+4*i)==expected_face) return 1;
    return 0;
}
static void nt_hide_from(u32 first) {
    for(u32 i=first;i<nt_used;i++) if(nt_pool[i].visible) {
        g_obj_visible(nt_pool[i].mem,0);nt_pool[i].visible=0;
    }
}
static void nt_release(void) {
    nt_hide_from(0);
    while(nt_used){
        NtSlot *p=&nt_pool[--nt_used];
        g_obj_detach(p->mem);NT_ONE(dtor,p->mem);
        memset(p,0,sizeof(*p));
    }
    nt_collect=nt_pending=nt_checked=nt_broken=0;
}
static void nt_put(u32 id,u32 x,u32 y,int center,Ink c) {
    if(nt_n>=NT_CAP){nt_broken=1;return;}
    const NtGlyph *g=nt_glyphs+id;
    nt_cmd[nt_n++]=(NtCmd){(u16)(x-(center?g->advance/2:0)),(u16)(y-g->px/2),id,c};
}
static int nt_style(u8 *s,const NtGlyph *g,Ink color) {
    u64 writer[10]={0},ref[2]={0};
    NT_ONE(font_ctor,writer);
    u32 id=(u32)(g-nt_glyphs);
    NT_SET(face,writer,id<=NT_CAMERA?0x02066003u:0x02066000u+notice_faces[(id-NT_CAMERA-1)/4]);
    NT_SET(size,writer,g->px);
    NT_SET(width,writer,g->px);
    NT_CALL(color,void,void *,const Ink *)(writer,&color);
    NT_ONE(rec_ctor,ref);
    int ok=NT_CALL(create,u8,const void *,void *)((const void *)writer[0],ref) && ref[0];
    if(ok) {
        u32 id=NT_CALL(rec_id,u32,const void *)(ref);
        ok=id!=0xffffffffu;
        if(ok) {
            /* Resolve the FontAttribute record through the stock ID list path. */
            NT_CALL(font,void,void *,u32 *,u8)(s,&id,1);
            ok=*(u64 *)(s+0xb0)!=0;
        }
    }
    NT_ONE(rec_end,ref);
    NT_ONE(font_end,writer);
    return ok;
}
static int nt_apply(NtSlot *slot,NtCmd next) {
    u8 *s=slot->mem;
    const NtGlyph *g=nt_glyphs+next.id;
    NtCmd old=slot->last;
    int fresh=!slot->valid;
    int change=fresh || old.id!=next.id || rd_le32(&old.ink)!=rd_le32(&next.ink);
    if(fresh || old.x!=next.x || old.y!=next.y) {
        struct hud_v2 pos={(float)next.x,(float)next.y};
        NT_CALL(pos,void,void *,const struct hud_v2 *)(s,&pos);
    }
    if(change){
        slot->valid=0;
        NT_CALL(clip,void,void *,float,float)(s,(float)(g->advance+6),(float)(g->px+6));
        if(!nt_style(s,g,next.ink)) return 0;
        if(fresh){
            u64 layout[2]={0};
            NT_ONE(lay_ctor,layout);
            NT_CALL(layout,void,void *,const void *)(s,(void *)layout[0]);
            NT_ONE(lay_end,layout);
            if(!*(u64 *)(s+0xc0))return 0;
        }
        if(fresh || old.id!=next.id)
            NT_CALL(string,void,void *,const char *)(s,g->s);
        if(!*(u64 *)(s+0xd0) || !NT_CALL(draw,u8,void *)(s))return 0;
        NT_ONE(freeze,s);
        if(!*(u64 *)(s+0xe8)) {
            if(s[0xa8]&8u)return 0;
            nt_pending=1;
        }
    }
    slot->last=next;slot->valid=1;
    return 1;
}
static int nt_commit(void) {
    nt_collect=0;
    nt_pending=0;
    if(nt_broken || !nt_n)return 0;
    for(u32 i=0;i<nt_n;i++) {
        NtSlot *p=nt_pool+i;
        if(i==nt_used) {
            NT_ONE(ctor,p->mem);
            g_obj_visible(p->mem,0);
            NT_CALL(attach,void,void *,void *)(p->mem,g_hud_root);
            nt_used++;
        }
        if(!nt_apply(p,nt_cmd[i]))return 0;
    }
    nt_hide_from(nt_n);
    for(u32 i=0;i<nt_n;i++) if(!nt_pool[i].visible) {
        g_obj_visible(nt_pool[i].mem,1);nt_pool[i].visible=1;
    }
    if(nt_pending)g_obj_invalidate();
    return 1;
}
/* Deferred TextSprite engines get one full stock framebuffer pass. */
static void nt_review(void) {
    if(!nt_pending)return;
    nt_pending=0;
    for(u32 i=0;i<nt_used;i++)
        if(nt_pool[i].visible && !*(u64 *)(nt_pool[i].mem+0xe8)) {
            nt_broken=1;g_hud_drawn_seq=0xffffffffu;nt_hide_from(0);break;
        }
}
