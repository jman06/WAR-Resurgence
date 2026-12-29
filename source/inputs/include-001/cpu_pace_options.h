/* Explicit opt-in policy; evaluated before opening any host device or view. */
#ifndef WAR_CPU_PACE_OPTIONS_H
#define WAR_CPU_PACE_OPTIONS_H
#include <stdbool.h>
#include <stdint.h>

static inline bool war_cpu_pace_options_valid(bool enabled, bool live,
    bool offscreen, bool independent_dsp, bool sound_rom, uint64_t limit)
{
    if (!enabled) return true;
    return live != offscreen && independent_dsp && sound_rom &&
        limit > 0 && limit <= UINT64_C(50000000000);
}
#endif
