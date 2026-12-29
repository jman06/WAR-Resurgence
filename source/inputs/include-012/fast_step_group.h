/* Only verified, straight runs of unobserved nontrapping register instructions
 * may use this helper. Instruction bodies stay in their original order. The
 * cached boundary excludes all device, IRQ, profile and budget observations. */
#ifndef WAR_FAST_STEP_GROUP_H
#define WAR_FAST_STEP_GROUP_H
#include "fast_step_clock.h"
#include "step_observation_sites.h"
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline bool war_step_try_group(uint32_t first,unsigned count)
{
    if(count<2 || count>8 || (first&3u) || first<UINT32_C(0x80000000) ||
       first>UINT32_C(0x80100000)-count*4u)return false;
    for(unsigned n=0;n<count;++n)
        if(first+n*4u==UINT32_C(0x80011050) || war_step_has_observation(first+n*4u))return false;
    const WarFastStepClock *clock=&war_fast_step_clock;
#if !defined(WAR_NATIVE_FAST_CLOCK_OWNER) || !WAR_NATIVE_FAST_CLOCK_OWNER
    if(!clock->deadline || !clock->instructions || !clock->limit || !clock->next_irq_poll ||
       !clock->pc || !clock->status || !clock->cause || !clock->profile ||
       !clock->exception_active || !clock->timer || *clock->profile)return false;
#endif
    const uint64_t before=*clock->instructions,boundary=*clock->deadline;
    if(before>boundary || count>boundary-before)return false;
    const uint64_t after=before+count;
    if(clock->deferred_count && *clock->deferred_count) {
        *clock->instructions=after;*clock->pc=first+(count-1u)*4u;return true;
    }
    const uint32_t ticks=(uint32_t)((after>>1)-(before>>1));
    const uint32_t old_count=clock->timer->count;
    const uint32_t distance=clock->timer->compare-old_count;
    /* At most four ticks: distance zero means the next match is a full wrap
       away. This is exactly the union of the individual tick comparisons. */
    if(distance && distance<=ticks)clock->timer->interrupt_pending=true;
    clock->timer->count=old_count+ticks;
    *clock->instructions=after;
    *clock->pc=first+(count-1u)*4u;
    return true;
}
#endif
