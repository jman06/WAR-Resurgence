/* No shadow cache: Windows fibers save their own floating point environment. */
#ifndef WAR_HOST_ROUNDING_H
#define WAR_HOST_ROUNDING_H
#include <stdbool.h>
#include <stdint.h>
#include <fenv.h>
#if defined(__GNUC__) && defined(__x86_64__) && !defined(WAR_HOST_ROUNDING_PORTABLE)
#include <xmmintrin.h>
#endif
static inline bool war_host_set_rounding(uint32_t fcsr)
{
    static const int modes[4]={FE_TONEAREST,FE_TOWARDZERO,FE_UPWARD,FE_DOWNWARD};
    const unsigned mode=fcsr&3u;
#if defined(__GNUC__) && defined(__x86_64__) && !defined(WAR_HOST_ROUNDING_PORTABLE)
    static const unsigned controls[4]={0x0000u,0x0c00u,0x0800u,0x0400u};
    unsigned short x87;
    /* Read both actual controls. Never assume a prior fiber's cached mode;
       unrelated masks, precision, FTZ and DAZ are untouched. */
    __asm__ volatile ("fnstcw %0" : "=m" (x87));
    const unsigned sse=_mm_getcsr();
    if (((unsigned)x87&0x0c00u)==controls[mode] &&
        (sse&0x6000u)==(controls[mode]<<3)) return true;
#endif
    return fesetround(modes[mode])==0;
}
#endif
