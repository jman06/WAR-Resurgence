/* Host scheduling for the original independent 16MHz sound CPU, live opt-in. */
#ifndef WAR_LIVE_DSP_CLOCK_H
#define WAR_LIVE_DSP_CLOCK_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    uint64_t frequency,last_tick,remainder,cycles,discontinuities,discarded_ticks;
    bool initialized;
} WarLiveDspClock;
static inline bool war_live_dsp_advance(WarLiveDspClock *s,uint64_t tick,uint64_t frequency,uint32_t *cycles)
{
    if (!s || !cycles || !frequency || frequency>1000000000u) return false;
    *cycles=0;
    if (!s->initialized) {
        s->initialized=true;s->frequency=frequency;s->last_tick=tick;return true;
    }
    if (frequency!=s->frequency || tick<s->last_tick) return false;
    uint64_t elapsed=tick-s->last_tick;s->last_tick=tick;
    /* A debugger, dragged window or suspension must not request unbounded
       catch-up. Keep at most 100ms of sound CPU work and record lost host time. */
    uint64_t maximum=frequency/10u;
    if (!maximum) maximum=1;
    if (elapsed>maximum) {
        const uint64_t lost=elapsed-maximum;
        if (s->discarded_ticks>UINT64_MAX-lost || s->discontinuities==UINT64_MAX) return false;
        s->discarded_ticks+=lost;++s->discontinuities;elapsed=maximum;
    }
    const uint64_t numerator=elapsed*UINT64_C(16000000)+s->remainder;
    const uint64_t count=numerator/frequency;
    if (count>UINT32_MAX || s->cycles>UINT64_MAX-count) return false;
    s->remainder=numerator%frequency;s->cycles+=count;*cycles=(uint32_t)count;return true;
}
#endif
