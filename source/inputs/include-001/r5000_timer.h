#ifndef R5000_TIMER_H
#define R5000_TIMER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t count;
    uint32_t compare;
    bool interrupt_pending;
} R5000Timer;

/* The caller supplies the initial register values and elapsed Count ticks. */
void r5000_timer_advance(R5000Timer *timer, uint64_t count_ticks);

/* Exactly one Count tick: compare is reached after increment, with the same
 * wrap and latched interrupt behavior as r5000_timer_advance(timer,1). */
static inline void r5000_timer_tick(R5000Timer *timer)
{
    ++timer->count;
    if (timer->count==timer->compare) timer->interrupt_pending=true;
}

void r5000_timer_write_compare(R5000Timer *timer, uint32_t compare);

#endif
