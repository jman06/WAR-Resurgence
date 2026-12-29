#ifndef WAR_HOST_PAUSE_CLOCK_H
#define WAR_HOST_PAUSE_CLOCK_H
#include <stdint.h>
#include <stdbool.h>
typedef struct { uint64_t epoch,display_tick,duration; } WarPauseShift;
/* Only an explicit host menu/resize pause uses this. Guest initialization,
   mission movies and slow rendering never shift clocks through this helper. */
static inline bool war_host_pause_shift(uint64_t epoch,uint64_t display,
    uint64_t start,uint64_t end,WarPauseShift *out) {
    if(!out || end<start)return false;
    const uint64_t duration=end-start;
    if((epoch && epoch>UINT64_MAX-duration) || (display && display>UINT64_MAX-duration))return false;
    const WarPauseShift result={epoch?epoch+duration:0,display?display+duration:0,duration};
    *out=result;return true;
}
#endif
