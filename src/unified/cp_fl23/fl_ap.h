#pragma once
#include "fl_wire.h"
#include <stddef.h>
typedef uint32_t FlU;
typedef struct { int8_t p[8]; } FlLevels;
typedef struct { FlU selected; FlLevels look[3]; } FlState;
enum { FL_MENU=1, FL_FN, FL_TOUCH, FL_DIAL, FL_RESTORE };
enum { FL_REJECT=0, FL_OK=1, FL_BUSY=2, FL_UNKNOWN=-1 };
enum { FL_AUTO=1, FL_PP=2, FL_LOCK=4, FL_BURST=8, FL_PRECAP=16,
       FL_DEVELOP=32, FL_RECORDING=64, FL_SLEEP=128 };
enum { FL_KEY=451, FL_X2=5201, FL_X3=5202, FL_ST=5203, FL_OWNER=1481 };
typedef struct { _Alignas(8) FlU words[48]; } FlParent;
typedef struct { _Alignas(8) FlU words[44]; } FlOption;
typedef struct {
    FlParent parent,anchor;
    FlOption rows[19],aliases[8];
    FlU icon[4][77];
} FlView;
typedef struct {
    FlU generation, active, opened, movie, flags, epoch, ticket, first, ready;
    FlState current, draft;
} FlUi;
typedef struct { FlU magic,version,generation; FlState saved; FlU checksum; } FlRecord;
typedef struct {
    void *arg;
    /* Success=1. Hold both UI writer and capture admission until release.
       Must include buffered pre-capture, cancelled and developing frames. */
    int (*drain)(void *);
    int (*stage)(void *,const FlState *,FlU movie);
    int (*exchange)(void *,FlU expected,FlU desired);
    int (*rollback)(void *);
    void (*release)(void *);
} FlOps;
typedef struct {
    FlU settings,options,parents,verified,language,portrait;
    const FlParent *parent;
    const FlOption *rows;
    const FlU *icons[4];
    uintptr_t base;
} FlMount;
typedef struct { uintptr_t get,set,select; } FlCallbacks;
FlU fl_crc(const void *,size_t);
int fl_index(FlU uid);
int fl_dirty(const FlState *,FlU uid);
int fl_init(FlUi *,const FlLevels *stock,FlU gate);
void fl_cancel(FlUi *);
void fl_status(FlUi *,FlU flags);
FlU fl_begin(FlUi *,FlU source);
int fl_pick(FlUi *,FlU ticket,FlU uid);
int fl_adjust(FlUi *,FlU ticket,FlU field,int value);
int fl_commit(FlUi *,FlU ticket,FlU movie,FlU process,const FlOps *);
int fl_restore(FlUi *,const FlRecord *,const FlRecord *);
int fl_bypass(FlUi *,FlU flags,const FlOps *);
int fl_export(const FlUi *,FlRecord *);
int fl_build_view(FlView *,const FlMount *,FlCallbacks);
int fl_icon_state(FlView *,FlU uid);
FlU fl_uid(FlU key);
const FlLevels *fl_panel(const FlUi *,FlU uid);
int fl_images(void *dst,size_t capacity,const void *stock,size_t n);
size_t fl_image_size(void);
