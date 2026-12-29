/* Owned complete x87/SSE environment for independent-DSP slices. */
#ifndef WAR_DSP_ENVIRONMENT_GUARD_H
#define WAR_DSP_ENVIRONMENT_GUARD_H
#include <stdbool.h>
#include <stdint.h>
#include <fenv.h>
#include "host_rounding.h"
#if defined(__GNUC__) && defined(__x86_64__) && !defined(WAR_DSP_ENVIRONMENT_PORTABLE)
#include <xmmintrin.h>
typedef struct {
    _Alignas(16) unsigned char x87[28];
    unsigned mxcsr;
    bool active;
} WarDspEnvironment;
static inline bool war_dsp_environment_begin(WarDspEnvironment *environment,uint32_t cycles)
{
    environment->active=cycles!=0;
    if(!environment->active)return true;
    environment->mxcsr=_mm_getcsr();
    /* FNSTENV masks x87 exceptions; immediately reload the original complete
       environment before selecting nearest rounding. No FP register changes. */
    __asm__ volatile("fnstenv %0\n\tfldenv %0":"=m"(environment->x87)::"memory");
    return war_host_set_rounding(0);
}
static inline bool war_dsp_environment_end(WarDspEnvironment *environment)
{
    if(environment->active) {
        __asm__ volatile("fldenv %0"::"m"(environment->x87):"memory");
        _mm_setcsr(environment->mxcsr);
    }
    return true;
}
#else
typedef struct { fenv_t saved; bool active; } WarDspEnvironment;
static inline bool war_dsp_environment_begin(WarDspEnvironment *environment,uint32_t cycles)
{
    environment->active=cycles!=0;
    if(!environment->active)return true;
    return fegetenv(&environment->saved)==0 && war_host_set_rounding(0);
}
static inline bool war_dsp_environment_end(WarDspEnvironment *environment)
{ return !environment->active || fesetenv(&environment->saved)==0; }
#endif
#endif
