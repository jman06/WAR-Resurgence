#ifndef WAR_WIN32_AUDIO_H
#define WAR_WIN32_AUDIO_H
#include "win32_input.h"
#include <mmsystem.h>
#include <stddef.h>
enum { WAR_AUDIO_SLOTS=32, WAR_AUDIO_FRAMES=256 };
/* Caller-owned fixed buffers remain alive until the device is closed. waveOut
   receives only our copies, never guest pointers. No callback or worker thread. */
typedef struct {
    WAVEHDR header[WAR_AUDIO_SLOTS];
    int16_t samples[WAR_AUDIO_SLOTS][WAR_AUDIO_FRAMES*2];
    int16_t pending[WAR_AUDIO_FRAMES*2];
    unsigned pending_frames,pending_rate;
    HWAVEOUT device;
    unsigned rate;
    uint64_t submitted_frames,dropped_frames,rate_changes;
    uint64_t underruns,restarts;
    uint64_t device_opens,disabled_frames;
    /* Fixed for the session, before the first enqueue. This test mode consumes
       host PCM without opening a device or changing the original DSP. */
    bool playback_disabled;
    bool failed,priming,suspended;
    uint64_t suspend_calls,resume_calls;
    uint64_t submit_calls,submit_ticks,submit_max_ticks;
    bool submit_timing_initialized,submit_timing_valid;
} WarAudio;
/* Open/pause only: no synthetic PCM, submitted frames or guest clock changes. */
bool war_audio_warmup(WarAudio *audio,unsigned rate);
bool war_audio_submit(WarAudio *audio,const int16_t *pcm,unsigned frames,unsigned rate,
                      unsigned volume,bool muted);
bool war_audio_close(WarAudio *audio);
bool war_audio_set_suspended(WarAudio *audio,bool suspended);
bool war_audio_enqueue(WarAudio *audio,const int16_t *pcm,unsigned frames,unsigned rate,
                       unsigned volume,bool muted);
#endif
