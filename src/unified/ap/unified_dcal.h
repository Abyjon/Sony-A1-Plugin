/* SPDX-License-Identifier: GPL-3.0-or-later
 * AP-side DCL3 v3 LCD Color Calibration loader, CP Page 5 manager, and menu glue.
 */
#ifndef A1_UNIFIED_DCAL_H
#define A1_UNIFIED_DCAL_H

#include "unified_shared.h"
#include "../cp_dcal/dcal_proto.h"

int  a1_dcal_parse(const u8 *bytes, u32 len, struct a1_dcal_profile *out_lcd, u32 *out_master);

void udcal_reset(void);
void udcal_detach(void);
void udcal_pause_for_suspend(void);
void udcal_on_cp_cold_reload(void);
void udcal_resume_from_suspend(void);
int  udcal_cp_ensure_installed(void);
void udcal_cp_uninstall_clean(void);
void udcal_owner_tick(u64 now_ns, int test_mode);

int  udcal_is_available(void);
u32  udcal_get_enabled(void);
int  udcal_set_enabled(u32 on);

#endif /* A1_UNIFIED_DCAL_H */
