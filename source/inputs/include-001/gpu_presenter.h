#ifndef WAR_GPU_PRESENTER_H
#define WAR_GPU_PRESENTER_H
#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "host_options.h"
#include "voodoo_scanout.h"
typedef struct WarPresenter WarPresenter;
typedef enum { WAR_PRESENT_OK, WAR_PRESENT_BUSY, WAR_PRESENT_FAILED } WarPresentResult;
/* One owner thread. Owns bounded copies/resources, never guest pointers.
   NULL HWND creates an offscreen target for exact diagnostic comparisons. */
WarPresenter *war_presenter_open(HWND window,unsigned width,unsigned height);
WarPresentResult war_presenter_submit(WarPresenter *p,const uint16_t *pixels,size_t words,
    unsigned width,unsigned height,unsigned stride,const WarScanout *scanout);
/* Both filters resolve original gamma/palette before sampling output. */
bool war_presenter_filter(WarPresenter *p,bool smooth);
WarPresentResult war_presenter_draw(WarPresenter *p,unsigned width,unsigned height,const WarViewport *viewport);
/* Diagnostic only: one staging readback, never called by the live path. */
bool war_presenter_readback(WarPresenter *p,uint32_t *pixels,size_t words);
void war_presenter_report(const WarPresenter *p);
void war_presenter_close(WarPresenter *p);
#endif
