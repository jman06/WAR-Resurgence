#ifndef WAR_MOUSE_SLIDER758_H
#define WAR_MOUSE_SLIDER758_H
#include <stdbool.h>
enum { WAR_MOUSE_PERCENT_MIN758=5, WAR_MOUSE_PERCENT_MAX758=200,
       WAR_MOUSE_DEFAULT_SPEED758=800 };
/* 100% retains757's500-count reference. Lower percentages turn more slowly. */
static inline bool mouse_speed758(unsigned percent,unsigned *speed)
{
    if(!speed || percent<WAR_MOUSE_PERCENT_MIN758 || percent>WAR_MOUSE_PERCENT_MAX758)return false;
    *speed=(50000u+percent/2u)/percent;return true;
}
static inline unsigned mouse_percent758(unsigned speed)
{
    if(!speed || speed>16000u)return WAR_MOUSE_PERCENT_MIN758;
    unsigned value=(50000u+speed/2u)/speed;
    if(value<WAR_MOUSE_PERCENT_MIN758)value=WAR_MOUSE_PERCENT_MIN758;
    if(value>WAR_MOUSE_PERCENT_MAX758)value=WAR_MOUSE_PERCENT_MAX758;
    return value;
}
#endif
