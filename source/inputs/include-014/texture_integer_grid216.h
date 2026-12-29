/* A conservative proof for the scalar's modulo-int64 row initialization and
 * subsequent exact IEEE binary64 additions. Every accepted wide value is on
 * a 1024-integer grid and stays in signed64 through the sampled span. */
#ifndef WAR_TEXTURE_INTEGER_GRID216_H
#define WAR_TEXTURE_INTEGER_GRID216_H
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>
static inline int64_t war_tx_signed64(uint64_t value)
{
    return value<=INT64_MAX?(int64_t)value:INT64_MIN+(int64_t)(value-(UINT64_C(1)<<63));
}
static inline uint64_t war_tx_magnitude(int64_t value)
{ return value<0?UINT64_C(0)-(uint64_t)value:(uint64_t)value; }
static inline bool war_tx_exact_grid_span(int64_t start,int64_t dx,int64_t dy,
    int32_t column,int32_t row,unsigned count,int64_t *first,int64_t *last)
{
    if(!first || !last || !count || count>512)return false;
    const uint64_t raw=(uint64_t)start+(uint64_t)(int64_t)column*(uint64_t)dx+
                       (uint64_t)(int64_t)row*(uint64_t)dy;
    if(raw&UINT64_C(1023))return false;
    const int64_t initial=war_tx_signed64(raw);
    if(count==1){*first=*last=initial;return true;}
    if((uint64_t)dx&UINT64_C(1023))return false;
    const uint64_t magnitude=war_tx_magnitude(dx),steps=count-1u;
    if(magnitude>UINT64_MAX/steps)return false;
    const uint64_t travel=magnitude*steps;
    const uint64_t room=dx>=0?(uint64_t)INT64_MAX-(uint64_t)initial:
                              (uint64_t)initial-(uint64_t)INT64_MIN;
    if(travel>room)return false;
    const int64_t terminal=war_tx_signed64(raw+steps*(uint64_t)dx);
    *first=initial;*last=terminal;return true;
}
/* The new perspective case retains the existing positive, exact W proof.
 * This extra margin keeps the rounded double coordinate conversion strictly
 * inside signed64; affine division by 2^24 is always bounded for signed64. */
static inline bool war_tx_perspective_bound(int64_t first_s,int64_t last_s,
    int64_t first_t,int64_t last_t,int64_t minimum_w)
{
    if(minimum_w<=0)return false;
    if(minimum_w>=1024)return true;
    const uint64_t limit=(uint64_t)minimum_w<<54;
    return war_tx_magnitude(first_s)<=limit && war_tx_magnitude(last_s)<=limit &&
           war_tx_magnitude(first_t)<=limit && war_tx_magnitude(last_t)<=limit;
}
#endif
