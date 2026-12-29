/* Conservative distance to the next observable board event. DSP is not deferred. */
#ifndef WAR_FIFO_EVENT743_H
#define WAR_FIFO_EVENT743_H
#include "vegas_bus.h"
#include <limits.h>
static inline uint64_t fifo_min743(uint64_t a,uint64_t b){return a<b?a:b;}
static inline uint64_t fifo_ceil743(uint64_t n,uint64_t d){return n/d+(n%d!=0);}
static inline uint64_t fifo_event_distance743(const VegasBus *b)
{
    if(!b || !b->voodoo_framebuffer || b->voodoo_fifo_failed || b->timekeeper_reset_pending ||
       b->ide.resetting || b->ide.delay || b->ide.pending || (b->ide.status&0x80u) ||
       b->pic_ready_reads || b->nile_clock_phase>=5 || b->voodoo_pci_phase>=15)return 0;
    /* Verify that the measured physical aperture still denotes FIFO readPtr. */
    const uint32_t config=b->nile[0x68/4],code=config&15u,base=config&0xffe00000u;
    if(code<5 || (b->nile[0xf8/4]&0x0eu)!=6u || !(b->voodoo_command&2u))return 0;
    const uint32_t span=UINT32_C(1)<<(36u-code),address=0x080001e8u;
    if(address<base || address-base>=span)return 0;
    const uint32_t pci_address=(b->nile[0xf8/4]&~(span-1u))|(address-base);
    if(pci_address<b->voodoo_bar || pci_address-b->voodoo_bar!=0x1e8u)return 0;
    if(!b->voodoo_busy_steps && (!b->voodoo_swap_waiting || !b->voodoo_fifo_wait))return 0;
    const VoodooTiming t=b->voodoo_timing_cache;
    const uint64_t period=(uint64_t)t.line_pixels*t.total_lines,sync=(uint64_t)t.line_pixels*t.sync_line;
    if(!t.line_pixels || !t.total_lines || !t.pixel_hz || !t.sync_line ||
       t.sync_line>t.total_lines || period>UINT_MAX || b->voodoo_beam_pixel>=period ||
       b->voodoo_pixel_phase>=250000000u)return 0;
    uint64_t limit=65535;
    if(b->voodoo_busy_steps)limit=fifo_min743(limit,b->voodoo_busy_steps);
    uint64_t pixels=period-b->voodoo_beam_pixel;
    const uint64_t until_sync=sync>b->voodoo_beam_pixel?sync-b->voodoo_beam_pixel:
                              period-b->voodoo_beam_pixel+sync;
    pixels=fifo_min743(pixels,until_sync);
    limit=fifo_min743(limit,fifo_ceil743(pixels*250000000u-b->voodoo_pixel_phase,t.pixel_hz));
    if(b->pic_ready_steps)limit=fifo_min743(limit,b->pic_ready_steps);
    if(b->smc_tx_steps)limit=fifo_min743(limit,b->smc_tx_steps);
    if(b->timekeeper_watchdog_steps)limit=fifo_min743(limit,b->timekeeper_watchdog_steps);
    if(!(b->timekeeper[0x7ff9]&0x80u)){
        if(b->timekeeper_clock_phase>=250000000u)return 0;
        limit=fifo_min743(limit,250000000u-b->timekeeper_clock_phase);
    }
    if(b->nile[0x1e4/4]&1u){
        if(b->measurement_ticks>UINT64_MAX/5u-1u)return 0;
        const uint64_t clocks=(b->measurement_ticks+1u)*5u;
        limit=fifo_min743(limit,fifo_ceil743(clocks-b->nile_clock_phase,2));
    }
    if(b->nile[0x1f4/4]&1u){
        if(!b->watchdog_ticks || b->watchdog_ticks>UINT64_MAX/5u)return 0;
        const uint64_t clocks=b->watchdog_ticks*5u;
        if(clocks<=b->nile_clock_phase)return 0;
        limit=fifo_min743(limit,fifo_ceil743(clocks-b->nile_clock_phase,2));
    }
    if((b->voodoo_process_control&0x10000000u) && b->voodoo_pci_counter){
        const uint64_t clocks=(uint64_t)b->voodoo_pci_counter*15u;
        if(clocks<=b->voodoo_pci_phase)return 0;
        limit=fifo_min743(limit,fifo_ceil743(clocks-b->voodoo_pci_phase,2));
    }
    return limit;
}
#endif
