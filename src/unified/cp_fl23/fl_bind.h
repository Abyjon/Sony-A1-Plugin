#pragma once
#include "fl_native.h"
/* Owner installs at a quiescent point, after RT842, before renderer caches.
 * Each replace checks expected ownership; failures must leave the slot unchanged. */
typedef struct {
    void *ctx;
    int (*seal)(void *,const void *,size_t);
    int (*replace)(void *,FlU kind,FlU key,uintptr_t old,uintptr_t value);
} FlRegistry;
enum { FL_SETTING=1, FL_OPTION, FL_PARENT, FL_OSD, FL_UXC };
typedef struct { FlU kind,key; uintptr_t old,value; } FlChange;
typedef struct {
    const void *bank;
    size_t size;
} FlBank;
typedef struct {
    FlBank old,overlay;
    FlChange changes[14];
    FlU count;
} FlBindings;
int fl_publish(FlBindings *,FlNative *,const FlMount *,const FlRegistry *,
               const void *stock,size_t bytes,void *ram,size_t size);
int fl_unpublish(FlBindings *,const FlRegistry *);
const char *fl_short(FlU rid,const char *resolved);
int fl_detail_read(const FlUi *,FlU uid,int32_t values[8],FlU *star);
