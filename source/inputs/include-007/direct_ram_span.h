/* An internal fast path for the existing full 8 MB Nile RAM window only.
 * Other mappings and invalid accesses retain the original checked path. */
#ifndef WAR_DIRECT_RAM_SPAN_H
#define WAR_DIRECT_RAM_SPAN_H
#include <stdbool.h>
#include <stdint.h>
#define WAR_DIRECT_RAM_BYTES UINT32_C(8388608)
static inline bool war_direct_ram_span(uint64_t address,unsigned width,
    uint32_t nile_config,uint32_t *offset)
{
    const uint32_t virtual=(uint32_t)address;
    const unsigned code=nile_config&15u;
    if(!offset || (width!=1 && width!=2 && width!=4 && width!=8) ||
       (address!=virtual && address!=(uint64_t)(int64_t)(int32_t)virtual) ||
       (virtual&(width-1u)) || (virtual&UINT32_C(0xc0000000))!=UINT32_C(0x80000000) ||
       (nile_config&UINT32_C(0xffe00000)) || code<5 || code>13)return false;
    const uint32_t physical=virtual&UINT32_C(0x1fffffff);
    if(physical>WAR_DIRECT_RAM_BYTES-width)return false;
    *offset=physical;
    return true;
}
#endif
