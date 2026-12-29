/* Host maintenance cadence only; never skips a guest device update. */
#ifndef WAR_HOST_POLL_CADENCE206_H
#define WAR_HOST_POLL_CADENCE206_H
#include <stdint.h>
#include <stdbool.h>
enum { WAR_HOST_POLL_STEPS=65536 };
typedef struct { uint64_t last_step;bool initialized; } WarHostPollCadence;
static inline bool war_host_poll_due(WarHostPollCadence *state,uint64_t steps)
{
    if(!state)return false;
    if(!state->initialized || steps<state->last_step || steps-state->last_step>=WAR_HOST_POLL_STEPS) {
        state->last_step=steps;state->initialized=true;return true;
    }
    return false;
}
#endif
