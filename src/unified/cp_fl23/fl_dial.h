#pragma once
#include "fl_native.h"
/* No option IDs or physical dial positions are valid FlUi indexes. */
typedef struct {
    FlU valid,last;
} FlDial;
enum { FL_NO_EDGE=3 };
void fl_dial_bind(FlDial *d,int (*standby)(void));
void fl_dial_sync(FlDial *d, FlU raw);
int fl_dial_poll(FlDial *d, FlU raw, FlU movie, FlU reflect);
int fl_dial_step(FlDial *d, int direction, FlU movie, FlU reflect);
void fl_discard_preview(void);
void fl_forget_preview(void);
