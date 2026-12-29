/* Match the bundled rasterizer's integer row initialization before conversion.
   Products and addition explicitly retain the low 64 hardware bits. */
#ifndef WAR_VOODOO_INTEGER_ROW_H
#define WAR_VOODOO_INTEGER_ROW_H
#include <stdint.h>
#include <limits.h>
static inline double war_voodoo_integer_row(int64_t start,int32_t dx,int32_t dy,
    int64_t gradient_x,int64_t gradient_y)
{
    const uint64_t raw=(uint64_t)start+
        (uint64_t)(int64_t)dy*(uint64_t)gradient_y+
        (uint64_t)(int64_t)dx*(uint64_t)gradient_x;
    const int64_t value=raw<=INT64_MAX?(int64_t)raw:-(int64_t)(~raw)-1;
    return (double)value;
}
#endif
