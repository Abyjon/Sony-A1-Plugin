#ifndef A1_UNIFIED_V2_FL23_H
#define A1_UNIFIED_V2_FL23_H

#include "unified_shared.h"

/* ILCE-1 (gen-1) official 4.00 — FL2 / FL3 V2 Host Adapter (CP Page 3 @ 0x00114000).
 * Connects Codex 7.870 relocatable module (out/fl23_ap.o) to Sony appFw.so,
 * libObj.so ResourceManager, libInfraFsys.so SD dual-slot storage, and RT842 UIPC/DMA bus.
 *
 * Fail-closed: if any appFw.so / libObj.so / CP Page 3 / detail-vtable / UXC fingerprint
 * mismatches, leaves stock firmware 100% untouched. Zero .text writes, zero NOR/NVRAM writes,
 * zero writes to B+0x0728b808 display columns. */

void ufl23_boot_init(u64 appfw_base, u64 libobj_base, int card_mode, int test_mode);
int  ufl23_cp_ensure_installed(void);
void ufl23_cp_uninstall_clean(void);
void ufl23_pause_for_suspend(void);
void ufl23_resume_from_suspend(void);
void ufl23_reset(void);
void ufl23_detach(void);
void ufl23_owner_tick(u64 now_ns, int nr_installed, int test_mode);

/* Portrait EN/ZH short-name fallback hook invoked from native_menu_bridge.h TextSprite::setString */
const char *ufl23_short_fallback(u32 rid);

/* Diagnostics (read-only status word) */
u32  ufl23_get_status_word(void);

#endif /* A1_UNIFIED_V2_FL23_H */
