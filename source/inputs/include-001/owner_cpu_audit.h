/* Optional owner snapshots; CPU durations and cycles are distinct units. */
#ifndef WAR_OWNER_CPU_AUDIT_H
#define WAR_OWNER_CPU_AUDIT_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t tick,steps,user_100ns,kernel_100ns,cycles;
    bool cycles_valid;
} WarOwnerCpuSample;

typedef struct {
    uint64_t ticks,steps,cpu_100ns,cycles;
    bool cycles_valid;
} WarOwnerCpuDelta;

static inline bool war_owner_cpu_delta(const WarOwnerCpuSample *a,
    const WarOwnerCpuSample *b,WarOwnerCpuDelta *out)
{
    if (!a || !b || !out || b->tick<a->tick || b->steps<a->steps ||
        b->user_100ns<a->user_100ns || b->kernel_100ns<a->kernel_100ns) return false;
    const uint64_t user=b->user_100ns-a->user_100ns,kernel=b->kernel_100ns-a->kernel_100ns;
    if (user>UINT64_MAX-kernel) return false;
    WarOwnerCpuDelta next={.ticks=b->tick-a->tick,.steps=b->steps-a->steps,
        .cpu_100ns=user+kernel,.cycles_valid=a->cycles_valid && b->cycles_valid};
    if (next.cycles_valid) {
        if (b->cycles<a->cycles) return false;
        next.cycles=b->cycles-a->cycles;
    }
    *out=next;return true;
}
#endif
