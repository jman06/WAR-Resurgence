#ifndef WAR_COUNT_EXECUTION_OPTIONS279_H
#define WAR_COUNT_EXECUTION_OPTIONS279_H
#include <stdbool.h>
#include <stdint.h>
/* Leave room for the deliberate budget-stop instruction and cached boundary.
 * This is a host counter bound, not a change to the guest clock. */
#define WAR_COUNT_SAFE_LIMIT (UINT64_MAX-UINT64_C(65536))
static inline bool war_count_execution_options_valid(bool enabled,uint64_t limit)
{
    return !enabled || (limit && limit<=WAR_COUNT_SAFE_LIMIT);
}
#endif
