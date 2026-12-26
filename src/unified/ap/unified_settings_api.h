#ifndef UNIFIED_SETTINGS_API_H
#define UNIFIED_SETTINGS_API_H
#include <stdint.h>
/* Menu owner thread only. Native UI callbacks must marshal actions to this
 * owner, never hold these pointers after unload. Time values use milliseconds. */
enum V2Setting { V2_DURATION,V2_AI,V2_SUBJECT,V2_SPEED,V2_RT,V2_INTERP,V2_FTDMF,V2_COUNT };
typedef struct {
 uint32_t (*get)(uint32_t key);
 int (*allowed)(uint32_t key,uint32_t value);
 int (*set)(uint32_t key,uint32_t value,uint32_t sony_subject,uint64_t now_ns);
} UnifiedSettings;
const UnifiedSettings *unified_settings(void);
#endif
