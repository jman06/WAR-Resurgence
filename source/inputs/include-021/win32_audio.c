#include "win32_audio.h"
#include "live_phase_audit221.h"
#include "host_options.h"
#include <string.h>
#include <stdio.h>
static inline bool audio_api_result286(WarAudio *a,const char *operation,MMRESULT result,
    unsigned rate,unsigned slot,const WAVEHDR *header)
{
    if(result==MMSYSERR_NOERROR)return true;
    a->failed=true;
    fprintf(stderr,"HOST audio-api-failure operation=%s mmresult=%u rate=%u slot=%u flags=%08lx frames=%lu\n",
        operation,(unsigned)result,rate,slot,header?(unsigned long)header->dwFlags:0ul,
        header?(unsigned long)(header->dwBufferLength/4u):0ul);
    return false;
}


bool war_audio_close(WarAudio *a)
{
    if (!a) return false;
    war_phase_drop(WPA_PENDING,a->pending_frames,a->pending_rate,a);
    a->dropped_frames+=a->pending_frames;
    a->pending_frames=a->pending_rate=0;
    if (!a->device) return true;
    war_phase_audio_event(WPA_CLOSE,a);
    if (!audio_api_result286(a,"reset-close",waveOutReset(a->device),a->rate,WAR_AUDIO_SLOTS,NULL)) { a->failed=true; return false; }
    for (unsigned n=0;n<WAR_AUDIO_SLOTS;++n) {
        WAVEHDR *h=&a->header[n];
        if ((h->dwFlags&WHDR_PREPARED) &&
            !audio_api_result286(a,"unprepare-close",waveOutUnprepareHeader(a->device,h,sizeof *h),a->rate,n,h)) {
            a->failed=true; return false;
        }
    }
    if (!audio_api_result286(a,"close",waveOutClose(a->device),a->rate,WAR_AUDIO_SLOTS,NULL)) { a->failed=true; return false; }
    a->device=NULL; a->rate=0; a->priming=false; memset(a->header,0,sizeof a->header); return true;
}
/* WinMM updates completion flags asynchronously. Read one current snapshot
 * per header; the caller owns the fixed sample buffers until reset/close. */
static unsigned audio_queued_frames(const WarAudio *a)
{
    unsigned frames=0;
    for(unsigned n=0;n<WAR_AUDIO_SLOTS;++n) {
        const volatile WAVEHDR *h=&a->header[n];
        const DWORD flags=h->dwFlags;
        if((flags&WHDR_INQUEUE) && !(flags&WHDR_DONE)) frames+=h->dwBufferLength/4u;
    }
    return frames;
}

bool war_audio_set_suspended(WarAudio *a,bool suspended)
{
    if(!a || a->failed)return false;
    if(a->suspended==suspended)return true;
    if(suspended) {
        if(a->device && !audio_api_result286(a,"pause-explicit",waveOutPause(a->device),a->rate,WAR_AUDIO_SLOTS,NULL))return false;
        a->suspended=true;if(a->suspend_calls<UINT64_MAX)++a->suspend_calls;
        return true;
    }
    if(a->device) {
        const unsigned queued=audio_queued_frames(a);
        /* An explicit pause must not turn an empty queue into tiny bursts. */
        if(!queued)a->priming=true;
        if(queued && (!a->priming || queued>=(a->rate*80u+999u)/1000u)) {
            if(!audio_api_result286(a,"restart-explicit",waveOutRestart(a->device),a->rate,WAR_AUDIO_SLOTS,NULL))return false;
            if(a->priming && a->restarts<UINT64_MAX)++a->restarts;
            a->priming=false;
        }
    }
    a->suspended=false;if(a->resume_calls<UINT64_MAX)++a->resume_calls;
    return true;
}

static bool audio_open633(WarAudio *a,unsigned rate)
{
        WAVEFORMATEX format={0}; format.wFormatTag=WAVE_FORMAT_PCM; format.nChannels=2;
        format.nSamplesPerSec=rate; format.wBitsPerSample=16; format.nBlockAlign=4;
        format.nAvgBytesPerSec=rate*4u;
        if (!audio_api_result286(a,"open",waveOutOpen(&a->device,WAVE_MAPPER,&format,0,0,CALLBACK_NULL),rate,WAR_AUDIO_SLOTS,NULL)) {
            a->device=NULL; a->failed=true; return false;
        }
        a->rate=rate;
        ++a->device_opens;
        war_phase_audio_event(WPA_OPEN,a);
        if (!audio_api_result286(a,"pause-start",waveOutPause(a->device),a->rate,WAR_AUDIO_SLOTS,NULL)) { a->failed=true;return false; }
        a->priming=true;
    return true;
}

bool war_audio_warmup(WarAudio *a,unsigned rate)
{
    if(!a || (rate!=15625 && rate!=31250) || a->failed || a->pending_frames)return false;
    if(a->playback_disabled)return !a->device;
    if(a->device)return a->rate==rate;
    if(audio_open633(a,rate))return true;
    /* This optional setup queued no samples. If cleanup succeeds, leave the
       original lazy path available for the actual firmware-selected rate. */
    if(war_audio_close(a) && !a->device)a->failed=false;
    return false;
}

static bool war_audio_submit_phase_body(WarAudio *a,const int16_t *pcm,unsigned frames,unsigned rate,
                      unsigned volume,bool muted)
{
    if (!a || !pcm || !frames || frames>WAR_AUDIO_FRAMES ||
        (rate!=15625 && rate!=31250) || volume>100 || a->failed) return false;
    if (a->playback_disabled) {
        /* Runtime toggling is deliberately unsupported: no live buffers may
           remain owned by waveOut when this session test mode is active. */
        if (a->device || a->pending_frames || a->pending_rate ||
            a->disabled_frames>UINT64_MAX-frames) return false;
        a->disabled_frames+=frames;
        return true;
    }
    if (a->device && a->rate!=rate) {
        for (unsigned n=0;n<WAR_AUDIO_SLOTS;++n)
            if ((a->header[n].dwFlags&WHDR_INQUEUE) && !(a->header[n].dwFlags&WHDR_DONE))
                { war_phase_drop(WPA_RATE,a->header[n].dwBufferLength/4u,a->rate,a);
                  a->dropped_frames+=a->header[n].dwBufferLength/4u; }
        if (!war_audio_close(a)) return false;
        ++a->rate_changes;
    }
    if (!a->device && !audio_open633(a,rate)) return false;
    const unsigned queued_frames=audio_queued_frames(a);
    war_phase_queue(a);
    if (!a->suspended && !a->priming && !queued_frames) {
        if (!audio_api_result286(a,"pause-underrun",waveOutPause(a->device),a->rate,WAR_AUDIO_SLOTS,NULL)) { a->failed=true;return false; }
        a->priming=true; ++a->underruns;
        war_phase_audio_event(WPA_EMPTY,a);
    }
    unsigned slot=WAR_AUDIO_SLOTS;
    for (unsigned n=0;n<WAR_AUDIO_SLOTS;++n) {
        const DWORD flags=((const volatile WAVEHDR *)&a->header[n])->dwFlags;
        if ((flags&WHDR_INQUEUE) && !(flags&WHDR_DONE)) continue;
        /* A completed prepared header can be written again. Its fixed
           sample storage remains owned by this session until reset/close.
           Do not unprepare/reprepare it on every 8 ms PCM block. */
        slot=n; break;
    }
    /* Output cannot stall or modify the original guest/device clock. A full
       queue drops this host copy, with an explicit counter for pacing analysis. */
    if (slot==WAR_AUDIO_SLOTS) { war_phase_drop(WPA_FULL,frames,rate,a);a->dropped_frames+=frames; return true; }
    WAVEHDR *h=&a->header[slot];
    if (!war_host_scale_pcm(a->samples[slot],WAR_AUDIO_FRAMES*2,pcm,frames*2u,volume,muted)) return false;
    if (!(h->dwFlags&WHDR_PREPARED)) {
        memset(h,0,sizeof *h);h->lpData=(LPSTR)a->samples[slot];
        /* Prepare the entire owned capacity once. WinMM allows subsequent
           writes to reduce dwBufferLength up to that prepared capacity. */
        h->dwBufferLength=WAR_AUDIO_FRAMES*4u;
        if(!audio_api_result286(a,"prepare",waveOutPrepareHeader(a->device,h,sizeof *h),rate,slot,h))
            return false;
    }
    h->dwBufferLength=frames*4u;
    if (!audio_api_result286(a,"write",waveOutWrite(a->device,h,sizeof *h),rate,slot,h)) {
        a->failed=true; return false;
    }
    a->submitted_frames+=frames;
    war_phase_submitted(frames,rate);
    /* About 80 ms absorbs bounded renderer/loading jitter. On underrun,
       re-prime instead of emitting isolated tiny bursts. PCM stays unchanged. */
    if (!a->suspended && a->priming && queued_frames+frames>=(rate*80u+999u)/1000u) {
        if (!audio_api_result286(a,"restart",waveOutRestart(a->device),a->rate,WAR_AUDIO_SLOTS,NULL)) { a->failed=true;return false; }
        a->priming=false; ++a->restarts;
        war_phase_audio_event(WPA_RESTART,a);
    }
    return true;
}

bool war_audio_submit(WarAudio *a,const int16_t *pcm,unsigned frames,unsigned rate,
                      unsigned volume,bool muted)
{
    LARGE_INTEGER begin={0},end={0};
    const bool timing=a && QueryPerformanceCounter(&begin) && begin.QuadPart>=0;
    const uint64_t token=war_phase_enter(WPA_AUDIO);
    const bool accepted=war_audio_submit_phase_body(a,pcm,frames,rate,volume,muted);
    war_phase_leave(WPA_AUDIO,token);
    if(a) {
        if(a->submit_calls<UINT64_MAX)++a->submit_calls;
        if(!a->submit_timing_initialized){a->submit_timing_initialized=true;a->submit_timing_valid=true;}
        if(!timing || !QueryPerformanceCounter(&end) || end.QuadPart<begin.QuadPart) a->submit_timing_valid=false;
        else {
            const uint64_t duration=(uint64_t)(end.QuadPart-begin.QuadPart);
            if(a->submit_ticks>UINT64_MAX-duration)a->submit_timing_valid=false;
            else a->submit_ticks+=duration;
            if(duration>a->submit_max_ticks)a->submit_max_ticks=duration;
        }
    }
    return accepted;
}
/* A short DSP drain must not consume an entire waveOut slot. Preserve the
 * ordered samples in one bounded owned block; no resampling or silence is
 * inserted. Settings apply when samples arrive, not when a block is emitted. */
bool war_audio_enqueue(WarAudio *a,const int16_t *pcm,unsigned frames,unsigned rate,
                       unsigned volume,bool muted)
{
    if(!a || !pcm || !frames || frames>WAR_AUDIO_FRAMES ||
       (rate!=15625 && rate!=31250) || volume>100 || a->failed ||
       a->pending_frames>=WAR_AUDIO_FRAMES)return false;
    if(a->playback_disabled)return war_audio_submit(a,pcm,frames,rate,volume,muted);
    if(a->pending_frames && a->pending_rate!=rate) {
        const unsigned pending=a->pending_frames,old_rate=a->pending_rate;
        /* Detach the partial block before submit can close a changed device. */
        a->pending_frames=a->pending_rate=0;
        if(!war_audio_submit(a,a->pending,pending,old_rate,100,false))return false;
    }
    unsigned consumed=0;
    while(consumed<frames) {
        const unsigned available=WAR_AUDIO_FRAMES-a->pending_frames;
        const unsigned remaining=frames-consumed;
        const unsigned count=remaining<available?remaining:available;
        if(!war_host_scale_pcm(a->pending+a->pending_frames*2u,available*2u,
            pcm+consumed*2u,count*2u,volume,muted))return false;
        a->pending_rate=rate;a->pending_frames+=count;consumed+=count;
        if(a->pending_frames==WAR_AUDIO_FRAMES) {
            a->pending_frames=a->pending_rate=0;
            if(!war_audio_submit(a,a->pending,WAR_AUDIO_FRAMES,rate,100,false))return false;
        }
    }
    /* A running queue with at most one block left should receive samples
       already produced by the DSP, rather than wait for the next full block.
       Startup/re-prime and explicit pause keep their existing 80 ms policy.
       PCM order, arrival-time volume and the original guest clock are unchanged. */
    if(a->device && !a->priming && !a->suspended && a->pending_frames &&
       audio_queued_frames(a)<=WAR_AUDIO_FRAMES) {
        const unsigned pending=a->pending_frames,pending_rate=a->pending_rate;
        a->pending_frames=a->pending_rate=0;
        if(!war_audio_submit(a,a->pending,pending,pending_rate,100,false))return false;
    }
    return true;
}
