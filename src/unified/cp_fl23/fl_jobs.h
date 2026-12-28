#pragma once
#include "fl_rt842.h"
/* Call under RT842's single lifecycle / admission dispatcher. */
enum { FL_JOBS=128, FL_BUFFER=1, FL_RAW=2, FL_JPEG=4, FL_LIVE=8, FL_VIDEO=16 };
typedef struct { FlU id,token,refs; FlState frozen; } FlJob;
typedef struct { FlU closed,count; FlJob jobs[FL_JOBS]; } FlQueue;
typedef struct { uint16_t kind,key; FlU token,value; } FlPacket;
typedef struct {
    FlQueue queue;
    FlUi *ui;
    void *owner;
    int (*fence)(void *owner); /* 1 means closed AND all firmware queues idle */
    void (*resume)(void *owner);
    int (*send9)(void *owner,const FlPacket *,FlU movie); /* readback required */
    FlU request_id;
    /* fence saves the actual previous packet set, including non-family styles. */
    int (*restore_previous)(void *owner);
    int (*stock_destination)(void *owner);
} FlBridge;
int fl_admit(FlQueue *,const FlUi *,FlU job,FlU consumers);
int fl_transition(FlQueue *,FlU job,FlU token,FlU remove,FlU add);
int fl_packets(const FlState *,FlU id,FlPacket out[9]);
int fl_bridge(FlBridge *,FlOps *);
typedef struct {
    void *ctx;
    int (*read)(void *,FlU slot,FlRecord *);
    int (*replace_sync)(void *,FlU slot,const FlRecord *);
} FlStorage;
int fl_save(const FlUi *,const FlStorage *);
int fl_load(FlUi *,const FlStorage *);
