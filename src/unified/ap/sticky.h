/* L1 coordinates at inference submission, never the live worker's tracker. */
#ifndef UNIFIED_STICKY_H
#define UNIFIED_STICKY_H
#include <stdint.h>
typedef struct { uint32_t mask,x,y,radius; } Stick;
static inline uint32_t keep_min(uint32_t base) {return base>80?base-80:base;}
static inline int near_lock(const Stick *s,unsigned cls,unsigned x,unsigned y) {
    if (!s || !s->radius || cls>7 || !(s->mask&(1u<<cls))) return 0;
    int dx=(int)x-(int)s->x,dy=(int)y-(int)s->y;
    return (unsigned)(dx*dx+dy*dy)<=s->radius*s->radius;
}
static inline int eligible(const Stick *s,unsigned cls,unsigned x,unsigned y,unsigned score,unsigned base) {
    return score>=base || (score>=keep_min(base) && near_lock(s,cls,x,y));
}
#endif
