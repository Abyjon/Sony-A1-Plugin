#pragma once
#include <stdint.h>
/* LE, RT842 Page 3. Only the commit word is mutable after setup.
 * Never reuse an epoch before detach + drain. */
#define FL_CONTROL 0x00115000u
#define FL_TABLE 0x00115800u
#define FL_MAGIC 0x334c4641u
#define FL_LIMIT 0x00ffffffu
enum { FL_PHOTO=0, FL_MOVIE=1 };
typedef struct { uint32_t magic,active; } FlWire;
static inline uint32_t fl_token(uint32_t epoch,unsigned variant,unsigned movie,unsigned reflect) {
    if (!epoch || epoch>FL_LIMIT || variant>2 || movie>1 || reflect>1) return 0;
    unsigned low=variant|(movie<<2)|(reflect<<3);
    return (epoch<<8)|((15^low)<<4)|low;
}
static inline unsigned fl_valid(uint32_t w) {
    return (w>>8) && ((w&3)!=3) && (((w>>4)^w)&15)==15;
}
