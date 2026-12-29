#ifndef WAR_WIN32_DPI_SCOPE_H
#define WAR_WIN32_DPI_SCOPE_H
#include <windows.h>
#include <stdbool.h>
typedef struct { DPI_AWARENESS_CONTEXT previous; bool changed; unsigned mode; } WarDpiScope;
/* Thread-local only. The game window, raw absolute input and clip rectangles
   use physical pixels; no system display/security/power setting is changed. */
static inline bool war_dpi_enter(WarDpiScope *scope) {
    if(!scope || scope->changed)return false;
    DPI_AWARENESS_CONTEXT prior=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    unsigned mode=2;
    if(!prior){prior=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);mode=1;}
    if(!prior)return false;
    scope->previous=prior;scope->changed=true;scope->mode=mode;return true;
}
static inline bool war_dpi_leave(WarDpiScope *scope) {
    if(!scope)return false;
    if(!scope->changed)return true;
    if(!SetThreadDpiAwarenessContext(scope->previous))return false;
    scope->changed=false;return true;
}
#endif
