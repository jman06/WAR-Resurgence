/* Owner-only Count bookkeeping. Guest instructions are never skipped. */
#ifndef WAR_DEFERRED_COUNT277_H
#define WAR_DEFERRED_COUNT277_H
#include "r5000_timer.h"

/* Commit before any observation or write of the timer. The slow step owns its
 * current tick and records its epoch before invoking device callbacks, keeping
 * that tick at its original position after those callbacks. No guest code is
 * reentered from those device callbacks. */
static inline bool war_deferred_count_commit(R5000Timer *timer,uint64_t *epoch,
                                             uint64_t instructions)
{
    if(!timer || !epoch || *epoch>instructions)return false;
    const uint64_t ticks=(instructions>>1)-(*epoch>>1);
    if(ticks)r5000_timer_advance(timer,ticks);
    *epoch=instructions;
    return true;
}
#endif
