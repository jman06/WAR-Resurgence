/* Absolute boundary for host bookkeeping. Every guest instruction and Count
 * tick still executes; this never changes the guest's instruction stream. */
#ifndef WAR_FAST_STEP_DEADLINE_H
#define WAR_FAST_STEP_DEADLINE_H
#include <stdbool.h>
#include <stdint.h>
static inline uint64_t war_fast_step_deadline(uint64_t instructions,uint64_t limit,
    uint64_t next_irq_poll,uint32_t status,uint32_t cause,bool profile,bool exception)
{
    if(profile)return 0;
    uint64_t boundary=instructions|UINT64_C(0xffff);
    if(limit<boundary)boundary=limit;
    if(!exception && (status&7u)==1u) {
        if(cause&status&0x300u)return 0;
        if(next_irq_poll<boundary)boundary=next_irq_poll;
    }
    return boundary;
}
#endif
