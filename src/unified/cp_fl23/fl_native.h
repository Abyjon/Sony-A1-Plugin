#pragma once
#include "fl_ap.h"
/* One instance per appFw.so. Events must be delivered on the same UI queue. */
typedef struct {
    FlUi *ui;
    FlView *view;
    const FlOps *ops;
    FlU (*get_stock)(void);
    FlU (*set_stock)(FlU);
    FlU (*select_stock)(FlU);
    FlU (*locked)(void);
    FlU (*fl_locked)(void);
    FlU (*leave_family)(FlU key,FlU by_id);
    FlU source, picked;
} FlNative;
enum { FL_ACCEPT=1, FL_BACK, FL_HALF, FL_ABORT, FL_MODE, FL_DETAIL, FL_RESET };
int fl_attach(FlNative *,const FlMount *);
void fl_detach(void);
int fl_input(FlU ticket, FlU event, FlU field,int value);
FlU fl_show(FlU source);
FlU fl_get(void);
FlU fl_set(FlU);
FlU fl_select(FlU);
