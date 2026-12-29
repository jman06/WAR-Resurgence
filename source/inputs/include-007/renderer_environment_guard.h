/* Save/clear the complete environment; inspect real controls, never cache them. */
#ifndef WAR_RENDERER_ENVIRONMENT_GUARD_H
#define WAR_RENDERER_ENVIRONMENT_GUARD_H
#include "host_rounding.h"

static inline bool war_renderer_environment_begin(fenv_t *saved)
{
    if (!saved || feholdexcept(saved)!=0) return false;
    if (war_host_set_rounding(0)) return true;
    (void)fesetenv(saved);
    return false;
}
#endif
