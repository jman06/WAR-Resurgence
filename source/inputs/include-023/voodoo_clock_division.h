/* Exact host arithmetic for validated, nonzero Voodoo timing divisors.
 * Specialize only the two divisors programmed by the original standard mode.
 * All other timings retain ordinary unsigned division. No clock change. */
#ifndef WAR_VOODOO_CLOCK_DIVISION_H
#define WAR_VOODOO_CLOCK_DIVISION_H
#include <assert.h>
#include <stdint.h>

static inline uint64_t war_voodoo_clock_quotient(uint64_t value,uint32_t divisor)
{
    assert(divisor!=0); /* Internal caller has already validated its timing. */
    if(divisor==UINT32_C(180880))return value/UINT64_C(180880);
    if(divisor==UINT32_C(646))return value/UINT64_C(646);
    return value/divisor;
}
#endif
