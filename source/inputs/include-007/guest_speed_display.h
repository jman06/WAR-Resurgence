#ifndef WAR_GUEST_SPEED_DISPLAY_H
#define WAR_GUEST_SPEED_DISPLAY_H
#include <stdbool.h>
#include <stdint.h>

/* Title-only measurement of the existing 250 MHz instruction clock.
   Integer microseconds avoid changing the guest's floating-point environment.
   Microsecond quantization is below the title's 0.1% display precision. */
static inline bool war_guest_speed_tenths(uint64_t instructions,uint64_t elapsed,
    uint64_t frequency,uint32_t *out)
{
    if(!out || !elapsed || !frequency || frequency>UINT64_C(1000000000))return false;
    const uint64_t seconds=elapsed/frequency,remaining=elapsed%frequency;
    if(seconds>UINT64_MAX/UINT64_C(1000000))return false;
    const uint64_t partial=remaining*UINT64_C(1000000)/frequency;
    const uint64_t whole=seconds*UINT64_C(1000000);
    if(partial>UINT64_MAX-whole)return false;
    const uint64_t host_us=whole+partial,guest_us=instructions/250u;
    if(!host_us || guest_us>(UINT64_MAX-host_us/2u)/1000u)return false;
    const uint64_t tenths=(guest_us*1000u+host_us/2u)/host_us;
    if(tenths>UINT32_MAX)return false;
    *out=(uint32_t)tenths;return true;
}
#endif
