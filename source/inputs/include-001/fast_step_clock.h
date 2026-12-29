/* Every instruction remains counted. Only host call overhead changes. */
#ifndef WAR_FAST_STEP_CLOCK_H
#define WAR_FAST_STEP_CLOCK_H
#include "r5000_timer.h"

typedef struct {
    uint64_t *instructions,*limit,*next_irq_poll;
    uint32_t *pc,*status,*cause;
    bool *profile,*exception_active;
    R5000Timer *timer;
    const uint64_t *deadline;
    const bool *deferred_count;
} WarFastStepClock;
/* Defined only by the owning native executable, with fixed host-lifetime
 * pointers. Guest memory and external input cannot supply these bindings. */
extern const WarFastStepClock war_fast_step_clock;
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
static inline void war_step_fast(uint32_t pc,unsigned delay_slot)
{
    const WarFastStepClock *clock=&war_fast_step_clock;
#if defined(WAR_NATIVE_FAST_CLOCK_OWNER) && WAR_NATIVE_FAST_CLOCK_OWNER
    /* This build contract is enabled only for the native owner's generated
       code. All fields are static nonnull addresses in native_diagnostic.c;
       the binding is const and cannot be provided by guest/external input.
       The owner refreshes deadline at every budget/device/IRQ/profile boundary.
       Fixtures and other bindings retain all checks below. */
    if(*clock->instructions>=*clock->deadline || pc==0x80011050u) {
        war_step_unobserved(pc,delay_slot);return;
    }
    *clock->pc=pc;
    ++*clock->instructions;
    if((!clock->deferred_count || !*clock->deferred_count) &&
       (*clock->instructions&UINT64_C(1))==0)r5000_timer_tick(clock->timer);
    return;
#else
    /* Only the native owner publishes this optional cache. Legacy bindings
       retain their checked path, including malformed-binding probe fixtures. */
    if(clock->deadline && clock->instructions && clock->limit && clock->next_irq_poll &&
       clock->pc && clock->status && clock->cause && clock->profile &&
       clock->exception_active && clock->timer) {
        if(*clock->instructions>=*clock->deadline || pc==0x80011050u) {
            war_step_unobserved(pc,delay_slot);return;
        }
        *clock->pc=pc;
        ++*clock->instructions;
        if((!clock->deferred_count || !*clock->deferred_count) &&
       (*clock->instructions&UINT64_C(1))==0)r5000_timer_tick(clock->timer);
        return;
    }
    if (!clock->instructions || !clock->limit || !clock->next_irq_poll ||
        !clock->pc || !clock->status || !clock->cause || !clock->profile ||
        !clock->exception_active || !clock->timer || *clock->profile ||
        *clock->instructions>=*clock->limit ||
        ((*clock->instructions+UINT64_C(1))&UINT64_C(0xffff))==0) {
        war_step_unobserved(pc,delay_slot);return;
    }
#if !WAR_IMAGE_IS_FIXTURE
    if (!delay_slot && !*clock->exception_active && (*clock->status&7u)==1u &&
        ((*clock->cause&*clock->status&0x300u) || pc==0x80011050u ||
         *clock->instructions>=*clock->next_irq_poll)) {
        war_step_unobserved(pc,delay_slot);return;
    }
#endif
    *clock->pc=pc;
    ++*clock->instructions;
    if ((!clock->deferred_count || !*clock->deferred_count) &&
        (*clock->instructions&UINT64_C(1))==0)r5000_timer_tick(clock->timer);
#endif
}
#endif
