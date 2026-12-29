/* Empty independent-DSP slices execute no floating-point work. */
#ifndef WAR_DSP_ENVIRONMENT_GUARD_H
#define WAR_DSP_ENVIRONMENT_GUARD_H
#include <stdbool.h>
#include <stdint.h>
#include <fenv.h>
#include "host_rounding.h"
typedef struct { fenv_t saved; bool active; } WarDspEnvironment;
static inline bool war_dsp_environment_begin(WarDspEnvironment *environment,uint32_t cycles)
{
    environment->active=cycles!=0;
    if(!environment->active)return true;
    return fegetenv(&environment->saved)==0 && war_host_set_rounding(0);
}
static inline bool war_dsp_environment_end(WarDspEnvironment *environment)
{
    return !environment->active || fesetenv(&environment->saved)==0;
}
#endif
