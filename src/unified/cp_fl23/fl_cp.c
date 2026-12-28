/* Linked on CP Page 3. Read-only routing; no writes to BK4 maps or WB knot.
 * Caller holds an admission barrier for the entire lifetime of a job group.
 * Stable metadata identity is a consequence of this barrier, not of a last-frame cache. */
#include "fl_wire.h"
typedef uint32_t U;
static inline unsigned variant(unsigned movie) {
    const volatile FlWire *s=(const volatile FlWire *)FL_CONTROL;
    if (s->magic!=FL_MAGIC) return 0;
    U w=__atomic_load_n(&s->active,__ATOMIC_ACQUIRE);
    /* Bit 3 authorizes processing only for a fully drained epoch. */
    if (!fl_valid(w) || ((w>>2)&1)!=movie || !(w&8)) return 0;
    return w&3;
}
U fl_bank(U sel,U original) {
    if ((sel!=41 && sel!=45) || original!=8+(sel==45)) return original;
    unsigned v=variant(sel==45);
    return v ? 20+2*v+(sel==45) : original;
}
U fl_knot(U original,U result,U caller,U unused) {
    if(caller!=0x6aa221 || unused!=0x6a9f01 || original!=0x33ad || !result) return original;
    const uint8_t *g=((const uint8_t *const *)result)[2];
    if (!g || (g[1]!=41 && g[1]!=45)) return original;
    return variant(g[1]==45) ? 0x33e3 : original;
}
static U newrow(U row,U slot,U old) {
    if ((row!=37 && row!=41) || slot>6 || (row==41 && slot!=6) ||
        old!=0xfce82c+row*28) return old;
    unsigned v=variant(row==41);
    return v ? FL_TABLE+32*(v-1)+64*(row==41):old;
}
U fl23_on_gamma_rowbase(U row,U slot,U old,U site) {
    (void)site;
    return newrow(row,slot,old);
}
U fl23_on_gamma_calc(U ctx,U sp,U old) {
    U row=*(const U *)(ctx+0x2c);
    U slot=*(const uint8_t *)(ctx+0x34);
    if (row!=37 && row!=41) return old;
    U base=0xfce82c+row*28;
    U candidate=newrow(row,slot,base);
    if (candidate==base || old!=((const U *)base)[slot]) return old;
    U ptr=((const U *)candidate)[slot];
    if (!ptr) return old;
    *(U *)(sp+0x34)=ptr;
    return ptr;
}
typedef struct { uint16_t tag,type; U count,value; } Entry;
typedef struct { U n; Entry e[]; } Directory;
typedef int (*Writer)(Directory*,U,U);
/* One aligned BL replaces the existing numeric setter call. The 16-byte
 * original FL name is already present. Do not change alternate RAW tags. */
int fl_tag(Directory *d,U tag,U value) {
    Writer write=(Writer)0x9f9db9;
    unsigned v=variant(0);
    if (!v || tag!=0xb029 || value!=18 || !d || d->n!=73)
        return write(d,tag,value);
    U pos=0, names=0, numbers=0;
    for (U i=0;i<d->n;i++) {
        const Entry *e=&d->e[i];
        if(e->tag==0xb020) {
            names++;
            if(e->type==2 && e->count==16) pos=e->value;
        }
        if(e->tag==0xb029) numbers+=(e->type==4 && e->count==1)?1:2;
    }
    if(names!=1 || numbers!=1 || pos!=0x4c8)
        return write(d,tag,value);
    uint8_t *name=(uint8_t *)d+pos;
    if (name[0]!='F'||name[1]!='L') return write(d,tag,value);
    for (U i=2;i<16;i++) if(name[i]) return write(d,tag,value);
    int rc=write(d,tag,21+v);
    if (!rc) name[2]=(uint8_t)('1'+v);
    return rc;
}
