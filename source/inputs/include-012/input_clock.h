#ifndef WAR_INPUT_CLOCK_H
#define WAR_INPUT_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* Split before multiplying; both products and the final sum are checked. */
static inline bool war_input_clock_ms(uint64_t ticks, uint64_t frequency, uint64_t *out)
{
    if (!out || !frequency || frequency > UINT64_MAX / 1000u) return false;
    const uint64_t seconds = ticks / frequency;
    if (seconds > UINT64_MAX / 1000u) return false;
    const uint64_t whole = seconds * 1000u;
    const uint64_t fraction = (ticks % frequency) * 1000u / frequency;
    if (whole > UINT64_MAX - fraction) return false;
    *out = whole + fraction;
    return true;
}

#endif
