/* Stack-owned complete x87/SSE state; no cached cross-fiber assumptions. */
#ifndef WAR_RENDERER_OWNED_ENVIRONMENT235_H
#define WAR_RENDERER_OWNED_ENVIRONMENT235_H
#include "renderer_environment_guard.h"
#if defined(__GNUC__) && defined(__x86_64__) && !defined(WAR_RENDERER_OWNED_PORTABLE)
typedef struct {
    _Alignas(16) unsigned char x87[28];
    unsigned mxcsr;
} WarRendererEnvironment;
static inline bool war_renderer_owned_begin(WarRendererEnvironment *saved)
{
    if(!saved)return false;
    saved->mxcsr=_mm_getcsr();
    /* FNSTENV saves the full legacy environment and masks x87 exceptions.
       Clear pending exceptions before selecting nearest. Precision and all
       other controls retain their original values, including FTZ and DAZ. */
    __asm__ volatile("fnstenv %0\n\tfnclex":"=m"(saved->x87)::"memory");
    unsigned short control;
    __asm__ volatile("fnstcw %0":"=m"(control));
    control=(unsigned short)((control|0x003fu)&~0x0c00u);
    __asm__ volatile("fldcw %0"::"m"(control):"memory");
    _mm_setcsr((saved->mxcsr|0x1f80u)&~0x603fu);
    return true;
}
static inline bool war_renderer_owned_end(const WarRendererEnvironment *saved)
{
    if(!saved)return false;
    __asm__ volatile("fldenv %0"::"m"(saved->x87):"memory");
    _mm_setcsr(saved->mxcsr);
    return true;
}
#else
typedef struct { fenv_t state; } WarRendererEnvironment;
static inline bool war_renderer_owned_begin(WarRendererEnvironment *saved)
{return saved && war_renderer_environment_begin(&saved->state);}
static inline bool war_renderer_owned_end(const WarRendererEnvironment *saved)
{return saved && fesetenv(&saved->state)==0;}
#endif
#endif
