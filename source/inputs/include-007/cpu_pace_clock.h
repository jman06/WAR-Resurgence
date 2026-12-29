/* Experimental headless pacing only; no guest state or device clock writes. */
#ifndef WAR_CPU_PACE_CLOCK_H
#define WAR_CPU_PACE_CLOCK_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    uint64_t frequency,last_tick,last_steps,remainder;
    bool initialized;
} WarCpuPaceClock;
static inline bool war_cpu_pace_deadline(WarCpuPaceClock *s,uint64_t tick,
    uint64_t frequency,uint64_t steps,uint64_t *deadline)
{
    if (!s || !deadline || !frequency || frequency>1000000000u ||
        steps>UINT64_C(50000000000)) return false;
    if (!s->initialized) {
        *s=(WarCpuPaceClock){frequency,tick,steps,0,true};*deadline=tick;return true;
    }
    if (frequency!=s->frequency || tick<s->last_tick || steps<s->last_steps) return false;
    const uint64_t delta=steps-s->last_steps;
    const uint64_t whole=(delta/UINT64_C(250000000))*frequency;
    const uint64_t fraction=(delta%UINT64_C(250000000))*frequency+s->remainder;
    const uint64_t duration=whole+fraction/UINT64_C(250000000);
    if (s->last_tick>UINT64_MAX-duration) return false;
    const uint64_t due=s->last_tick+duration;
    /* A slow interval has already consumed its minimum wall time. Start the
       next interval here instead of permitting later CPU bursts to repay
       cumulative lateness while the independent DSP remains on wall time. */
    *deadline=due>tick?due:tick;
    s->last_tick=*deadline;s->last_steps=steps;
    s->remainder=fraction%UINT64_C(250000000);
    return true;
}
#endif
