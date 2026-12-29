#include "r5000_timer.h"

void r5000_timer_advance(R5000Timer *timer, uint64_t count_ticks)
{
    uint64_t ticks_until_compare = (uint32_t)(timer->compare - timer->count);
    if (ticks_until_compare == 0) {
        ticks_until_compare = UINT64_C(1) << 32;
    }
    if (count_ticks >= ticks_until_compare) {
        timer->interrupt_pending = true;
    }
    timer->count += (uint32_t)count_ticks;
}

void r5000_timer_write_compare(R5000Timer *timer, uint32_t compare)
{
    timer->compare = compare;
    timer->interrupt_pending = false;
}
