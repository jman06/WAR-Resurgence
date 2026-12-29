/* Host diagnostic counters only: no guest state or timing is changed. */
#ifndef WAR_CPU_GPU_PROFILE_H
#define WAR_CPU_GPU_PROFILE_H
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint64_t dsp_ticks, audio_ticks, device_ticks, device_render_ticks;
    uint64_t dsp_calls, device_calls;
} WarCpuGpuProfile;
static inline bool war_profile_add(uint64_t *total,uint64_t start,uint64_t end)
{
    if(!total || end<start || UINT64_MAX-*total<end-start)return false;
    *total+=end-start;
    return true;
}
/* Renderer intervals inside advance_devices must be excluded from its other
 * cost. DSP/audio are measured separately and sequentially on the owner thread. */
static inline bool war_profile_device_other(const WarCpuGpuProfile *before,
    const WarCpuGpuProfile *after,uint64_t elapsed,uint64_t renderer,uint64_t *other)
{
    if(!before || !after || !other || after->dsp_ticks<before->dsp_ticks ||
        after->audio_ticks<before->audio_ticks)return false;
    const uint64_t dsp=after->dsp_ticks-before->dsp_ticks,audio=after->audio_ticks-before->audio_ticks;
    if(dsp>elapsed || audio>elapsed-dsp || renderer>elapsed-dsp-audio)return false;
    *other=elapsed-dsp-audio-renderer;
    return true;
}
#endif
