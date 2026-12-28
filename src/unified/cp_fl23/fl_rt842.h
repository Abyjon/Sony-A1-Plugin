#pragma once
#include "fl_ap.h"
typedef struct { FlU addr,size; const uint8_t *bytes; } FlSpan;
typedef struct { FlU pc,expected,branch; } FlSite;
typedef struct {
    const FlSpan *data;
    const FlSite *sites;
    FlU ndata,nsites;
} FlPlan;
const FlPlan *fl_plan(void);
int fl_preflight(FlU page3_exclusive,FlU official400,FlU icons_valid);
int fl_exchange(void *,FlU previous,FlU next);
