/* Optional bounded owner-thread observation. No audio/device/guest mutation. */
#ifndef WAR_LIVE_PHASE_AUDIT221_H
#define WAR_LIVE_PHASE_AUDIT221_H
#include "win32_audio.h"
#include <stdio.h>
#include <stdint.h>
enum { WPA_WINDOWS=512,WPA_EVENTS=128,WPA_BINS=64 };
enum { WPA_AUDIO,WPA_PRESENT,WPA_PUMP,WPA_SLEEP,WPA_DSP,WPA_SCOPES };
enum { WPA_FULL,WPA_RATE,WPA_PENDING,WPA_DROP_REASONS };
enum { WPA_EMPTY,WPA_RESTART,WPA_OPEN,WPA_CLOSE };
bool war_phase_start(bool enabled);
void war_phase_context(uint64_t instructions,uint32_t pc,unsigned swaps,bool gameplay,
                       uint64_t pace_epoch,uint64_t dsp_cycles,bool dsp_valid);
void war_phase_poll(const WarAudio *audio);
void war_phase_pcm(unsigned frames,unsigned rate);
void war_phase_submitted(unsigned frames,unsigned rate);
void war_phase_drop(unsigned reason,unsigned frames,unsigned rate,const WarAudio *audio);
void war_phase_audio_event(unsigned event,const WarAudio *audio);
void war_phase_queue(const WarAudio *audio);
uint64_t war_phase_enter(unsigned scope);
uint64_t war_phase_dsp_sample(void);
void war_phase_leave(unsigned scope,uint64_t start);
void war_phase_present(void);
void war_phase_dump(FILE *out,const WarAudio *audio);

#ifdef WAR_PHASE_IMPLEMENTATION
#include <inttypes.h>
#include <limits.h>
#include <string.h>
typedef struct {
    uint64_t hole_starts,hole_ends,hole_ticks,hole_max_ticks;
    uint64_t pcm[2],submitted[2],drops[WPA_DROP_REASONS][2];
    uint64_t scope_ticks[WPA_SCOPES],scope_calls[WPA_SCOPES],dsp_calls,presents;
} WarPhaseTotals;
typedef struct {
    uint64_t endpoint_samples,endpoint_tick,endpoint_epoch;
    unsigned endpoint_rate;bool endpoint_valid;
    uint64_t tick,instructions,dsp_cycles,pace_epoch,index;
    uint32_t pc,swaps;bool gameplay,dsp_valid;
    WarPhaseTotals totals;
    uint64_t queue_min_us,queue_max_us,queue_samples,poll_max_ticks,swap_max_ticks,present_max_ticks;
    uint64_t lag_max_ticks,lead_max_ticks,drop_lag_max_ticks,drop_lead_max_ticks;
    uint64_t drop_lag_events,drop_lead_events,drop_pace_unavailable;
    uint64_t swap_hist[WPA_BINS],present_hist[WPA_BINS];
} WarPhaseWindow;
typedef struct { uint64_t index,tick,instructions,lag,lead,queue_us;unsigned kind,frames,rate;bool pace_valid; } WarPhaseEvent;
static struct {
    bool enabled,valid;uint64_t frequency,start_tick,last_window,last_poll,last_present,last_swap;
    uint64_t instructions,dsp_cycles,pace_epoch;uint32_t pc,swaps;bool gameplay,dsp_valid;
    uint64_t hole_start,endpoint_samples,endpoint_tick,endpoint_epoch;
    uint32_t endpoint_raw;unsigned endpoint_rate;
    bool hole_active,endpoint_valid,endpoint_initialized;
    WarPhaseTotals totals;WarPhaseWindow current,windows[WPA_WINDOWS];
    WarPhaseEvent events[WPA_EVENTS];uint64_t window_count,event_count;
} war_phase_state;

static bool wpa_add(uint64_t *to,uint64_t value)
{ if(*to>UINT64_MAX-value){war_phase_state.valid=false;return false;}*to+=value;return true; }
static uint64_t wpa_tick(void)
{
    LARGE_INTEGER now;
    if(!QueryPerformanceCounter(&now) || now.QuadPart<0){war_phase_state.valid=false;return 0;}
    return (uint64_t)now.QuadPart;
}
static unsigned wpa_rate(unsigned rate)
{ if(rate==15625)return 0;if(rate==31250)return 1;war_phase_state.valid=false;return 0; }
static bool wpa_pace(uint64_t now,uint64_t *lag,uint64_t *lead)
{
    *lag=*lead=0;if(!war_phase_state.pace_epoch)return false;
    const uint64_t hz=war_phase_state.frequency,steps=war_phase_state.instructions;
    const uint64_t seconds=steps/UINT64_C(250000000),part=steps%UINT64_C(250000000);
    if(seconds>UINT64_MAX/hz || part>UINT64_MAX/hz){war_phase_state.valid=false;return false;}
    const uint64_t whole=seconds*hz,fraction=part*hz/UINT64_C(250000000);
    if(whole>UINT64_MAX-fraction || war_phase_state.pace_epoch>UINT64_MAX-whole-fraction) {
        war_phase_state.valid=false;return false;
    }
    const uint64_t due=war_phase_state.pace_epoch+whole+fraction;
    if(now>due)*lag=now-due;else *lead=due-now;return true;
}
static bool wpa_queue_us(const WarAudio *a,uint64_t *result)
{
    *result=0;if(!a)return true;
    uint64_t frames=0;
    if(a->device) {
    for(unsigned n=0;n<WAR_AUDIO_SLOTS;++n) {
        const volatile WAVEHDR *h=&a->header[n];const DWORD flags=h->dwFlags;
        if((flags&WHDR_INQUEUE) && !(flags&WHDR_DONE)) {
            const DWORD bytes=h->dwBufferLength;
            if(bytes>WAR_AUDIO_FRAMES*4u || bytes%4u){war_phase_state.valid=false;return false;}
            frames+=bytes/4u;
        }
    }
    if(a->rate!=15625 && a->rate!=31250){war_phase_state.valid=false;return false;}
    *result=frames*UINT64_C(1000000)/a->rate;
    }
    if(a->pending_frames) {
        if(a->pending_frames>=WAR_AUDIO_FRAMES || (a->pending_rate!=15625 && a->pending_rate!=31250)) {
            war_phase_state.valid=false;return false;
        }
        *result+=(uint64_t)a->pending_frames*UINT64_C(1000000)/a->pending_rate;
    }
    return true;
}
static void wpa_hist(uint64_t *hist,uint64_t delta)
{
    const uint64_t hz=war_phase_state.frequency;
    /* One-ms bins 0..62; bin 63 means >=63ms. Never multiply a long gap. */
    const unsigned bin=delta>=hz?WPA_BINS-1u:(unsigned)(delta*1000u/hz);
    (void)wpa_add(&hist[bin>=WPA_BINS?WPA_BINS-1u:bin],1);
}
static void wpa_endpoint(const WarAudio *a,uint64_t now)
{
    war_phase_state.endpoint_valid=false;
    if(!a || !a->device || (a->rate!=15625 && a->rate!=31250))return;
    MMTIME position={0};position.wType=TIME_SAMPLES;
    if(waveOutGetPosition(a->device,&position,sizeof position)!=MMSYSERR_NOERROR ||
        position.wType!=TIME_SAMPLES)return;
    const uint32_t raw=position.u.sample;
    if(!war_phase_state.endpoint_initialized) {
        war_phase_state.endpoint_samples=raw;war_phase_state.endpoint_initialized=true;
    } else {
        const uint32_t delta=raw-war_phase_state.endpoint_raw;
        if(delta>UINT32_C(0x7fffffff) ||
           !wpa_add(&war_phase_state.endpoint_samples,delta)) {
            war_phase_state.endpoint_initialized=false;
            (void)wpa_add(&war_phase_state.endpoint_epoch,1);return;
        }
    }
    war_phase_state.endpoint_raw=raw;war_phase_state.endpoint_tick=now;
    war_phase_state.endpoint_rate=a->rate;war_phase_state.endpoint_valid=true;
}

static void wpa_snapshot(uint64_t now)
{
    if(war_phase_state.window_count==UINT64_MAX){war_phase_state.valid=false;return;}
    WarPhaseWindow *r=&war_phase_state.windows[war_phase_state.window_count%WPA_WINDOWS];
    *r=war_phase_state.current;r->tick=now;r->instructions=war_phase_state.instructions;
    r->index=war_phase_state.window_count++;r->pc=war_phase_state.pc;r->swaps=war_phase_state.swaps;
    r->gameplay=war_phase_state.gameplay;r->dsp_cycles=war_phase_state.dsp_cycles;
    r->dsp_valid=war_phase_state.dsp_valid;r->pace_epoch=war_phase_state.pace_epoch;r->totals=war_phase_state.totals;
    r->endpoint_samples=war_phase_state.endpoint_samples;r->endpoint_tick=war_phase_state.endpoint_tick;
    r->endpoint_epoch=war_phase_state.endpoint_epoch;r->endpoint_rate=war_phase_state.endpoint_rate;
    r->endpoint_valid=war_phase_state.endpoint_valid;
    if(war_phase_state.hole_active) {
        if(now<war_phase_state.hole_start)war_phase_state.valid=false;
        else (void)wpa_add(&r->totals.hole_ticks,now-war_phase_state.hole_start);
    }
    memset(&war_phase_state.current,0,sizeof war_phase_state.current);
    war_phase_state.current.queue_min_us=UINT64_MAX;war_phase_state.last_window=now;
}
bool war_phase_start(bool enabled)
{
    memset(&war_phase_state,0,sizeof war_phase_state);if(!enabled)return true;
    LARGE_INTEGER hz;if(!QueryPerformanceFrequency(&hz) || hz.QuadPart<=0 || hz.QuadPart>1000000000)return false;
    war_phase_state.frequency=(uint64_t)hz.QuadPart;war_phase_state.valid=true;war_phase_state.enabled=true;
    const uint64_t tick=wpa_tick();if(!war_phase_state.valid)return false;
    war_phase_state.start_tick=war_phase_state.last_window=tick;
    war_phase_state.current.queue_min_us=UINT64_MAX;wpa_snapshot(tick);return true;
}
void war_phase_context(uint64_t instructions,uint32_t pc,unsigned swaps,bool gameplay,
                       uint64_t pace_epoch,uint64_t dsp_cycles,bool dsp_valid)
{
    if(!war_phase_state.enabled)return;
    war_phase_state.instructions=instructions;war_phase_state.pc=pc;war_phase_state.gameplay=gameplay;
    war_phase_state.pace_epoch=pace_epoch;war_phase_state.dsp_cycles=dsp_cycles;war_phase_state.dsp_valid=dsp_valid;
    if(swaps!=war_phase_state.swaps) {
        const uint64_t now=wpa_tick();
        if(war_phase_state.last_swap && now>=war_phase_state.last_swap)
            wpa_hist(war_phase_state.current.swap_hist,now-war_phase_state.last_swap);
        if(war_phase_state.last_swap && now>=war_phase_state.last_swap &&
           now-war_phase_state.last_swap>war_phase_state.current.swap_max_ticks)
            war_phase_state.current.swap_max_ticks=now-war_phase_state.last_swap;
        war_phase_state.last_swap=now;war_phase_state.swaps=swaps;
    }
}
void war_phase_queue(const WarAudio *a)
{
    if(!war_phase_state.enabled)return;
    uint64_t us;
    if(!wpa_queue_us(a,&us))return;
    WarPhaseWindow *w=&war_phase_state.current;
    if(us<w->queue_min_us)w->queue_min_us=us;
    if(us>w->queue_max_us)w->queue_max_us=us;
    (void)wpa_add(&w->queue_samples,1);
}
void war_phase_poll(const WarAudio *a)
{
    if(!war_phase_state.enabled)return;
    const uint64_t now=wpa_tick();
    if(now<war_phase_state.last_window || (war_phase_state.last_poll && now<war_phase_state.last_poll)) {
        war_phase_state.valid=false;return;
    }
    if(war_phase_state.last_poll && now-war_phase_state.last_poll>war_phase_state.current.poll_max_ticks)
        war_phase_state.current.poll_max_ticks=now-war_phase_state.last_poll;
    war_phase_state.last_poll=now;war_phase_queue(a);
    uint64_t lag,lead;if(wpa_pace(now,&lag,&lead)) {
        if(lag>war_phase_state.current.lag_max_ticks)war_phase_state.current.lag_max_ticks=lag;
        if(lead>war_phase_state.current.lead_max_ticks)war_phase_state.current.lead_max_ticks=lead;
    }
    if(now-war_phase_state.last_window>=war_phase_state.frequency) {
        wpa_endpoint(a,now);wpa_snapshot(now);
    }
}
void war_phase_pcm(unsigned frames,unsigned rate)
{
    if(!war_phase_state.enabled)return;
    if(!frames || frames>WAR_AUDIO_FRAMES){war_phase_state.valid=false;return;}
    (void)wpa_add(&war_phase_state.totals.pcm[wpa_rate(rate)],frames);
}
void war_phase_submitted(unsigned frames,unsigned rate)
{
    if(!war_phase_state.enabled)return;
    if(!frames || frames>WAR_AUDIO_FRAMES){war_phase_state.valid=false;return;}
    (void)wpa_add(&war_phase_state.totals.submitted[wpa_rate(rate)],frames);
}
static void wpa_event(unsigned kind,unsigned frames,unsigned rate,const WarAudio *a)
{
    if(!war_phase_state.enabled)return;
    if(war_phase_state.event_count==UINT64_MAX){war_phase_state.valid=false;return;}
    WarPhaseEvent *r=&war_phase_state.events[war_phase_state.event_count%WPA_EVENTS];
    *r=(WarPhaseEvent){0};r->index=war_phase_state.event_count++;r->tick=wpa_tick();
    r->instructions=war_phase_state.instructions;r->kind=kind;r->frames=frames;r->rate=rate;
    r->pace_valid=wpa_pace(r->tick,&r->lag,&r->lead);(void)wpa_queue_us(a,&r->queue_us);
}
void war_phase_drop(unsigned reason,unsigned frames,unsigned rate,const WarAudio *a)
{
    if(!war_phase_state.enabled || !frames)return;
    if(reason>=WPA_DROP_REASONS || frames>WAR_AUDIO_FRAMES){war_phase_state.valid=false;return;}
    (void)wpa_add(&war_phase_state.totals.drops[reason][wpa_rate(rate)],frames);
    uint64_t lag,lead;const bool known=wpa_pace(wpa_tick(),&lag,&lead);
    WarPhaseWindow *w=&war_phase_state.current;
    if(reason==WPA_FULL) {
        if(!known)(void)wpa_add(&w->drop_pace_unavailable,1);
        else if(lag){(void)wpa_add(&w->drop_lag_events,1);if(lag>w->drop_lag_max_ticks)w->drop_lag_max_ticks=lag;}
        else {(void)wpa_add(&w->drop_lead_events,1);if(lead>w->drop_lead_max_ticks)w->drop_lead_max_ticks=lead;}
    }
    wpa_event(10u+reason,frames,rate,a);
}
void war_phase_audio_event(unsigned event,const WarAudio *a)
{
    if(!war_phase_state.enabled)return;
    if(event>WPA_CLOSE){war_phase_state.valid=false;return;}
    const uint64_t now=wpa_tick();
    if(event==WPA_EMPTY && !war_phase_state.hole_active) {
        war_phase_state.hole_active=true;war_phase_state.hole_start=now;
        (void)wpa_add(&war_phase_state.totals.hole_starts,1);
    }
    if((event==WPA_RESTART || event==WPA_CLOSE) && war_phase_state.hole_active) {
        if(now<war_phase_state.hole_start)war_phase_state.valid=false;
        else {
            const uint64_t duration=now-war_phase_state.hole_start;
            (void)wpa_add(&war_phase_state.totals.hole_ticks,duration);
            (void)wpa_add(&war_phase_state.totals.hole_ends,1);
            if(duration>war_phase_state.totals.hole_max_ticks)
                war_phase_state.totals.hole_max_ticks=duration;
        }
        war_phase_state.hole_active=false;
    }
    if(event==WPA_OPEN || event==WPA_CLOSE) {
        war_phase_state.endpoint_valid=war_phase_state.endpoint_initialized=false;
        if(event==WPA_OPEN)(void)wpa_add(&war_phase_state.endpoint_epoch,1);
    }
    wpa_event(event,0,a?a->rate:0,a);
}

uint64_t war_phase_enter(unsigned scope)
{
    if(!war_phase_state.enabled)return 0;
    if(scope>=WPA_SCOPES){war_phase_state.valid=false;return 0;}
    (void)wpa_add(&war_phase_state.totals.scope_calls[scope],1);return wpa_tick();
}
uint64_t war_phase_dsp_sample(void)
{
    if(!war_phase_state.enabled)return 0;
    if(!wpa_add(&war_phase_state.totals.dsp_calls,1) || war_phase_state.totals.dsp_calls%1024u)return 0;
    return war_phase_enter(WPA_DSP);
}
void war_phase_leave(unsigned scope,uint64_t start)
{
    if(!start || !war_phase_state.enabled)return;
    const uint64_t now=wpa_tick();
    if(scope>=WPA_SCOPES || now<start){war_phase_state.valid=false;return;}
    (void)wpa_add(&war_phase_state.totals.scope_ticks[scope],now-start);
}
void war_phase_present(void)
{
    if(!war_phase_state.enabled)return;
    const uint64_t now=wpa_tick();
    if(war_phase_state.last_present && now>=war_phase_state.last_present)
        wpa_hist(war_phase_state.current.present_hist,now-war_phase_state.last_present);
    if(war_phase_state.last_present && now>=war_phase_state.last_present &&
       now-war_phase_state.last_present>war_phase_state.current.present_max_ticks)
        war_phase_state.current.present_max_ticks=now-war_phase_state.last_present;
    war_phase_state.last_present=now;(void)wpa_add(&war_phase_state.totals.presents,1);
}
void war_phase_dump(FILE *out,const WarAudio *audio)
{
    if(!war_phase_state.enabled || !out)return;
    const uint64_t now=wpa_tick();if(now>war_phase_state.last_window)wpa_snapshot(now);
    fprintf(out,"PHASE audit version=1 valid=%u frequency=%" PRIu64 " windows=%" PRIu64 " events=%" PRIu64
        " max-windows=%u max-events=%u dsp-sample-stride=1024 scopes-inclusive=1\n",
        war_phase_state.valid,war_phase_state.frequency,war_phase_state.window_count,war_phase_state.event_count,WPA_WINDOWS,WPA_EVENTS);
    const uint64_t first=war_phase_state.window_count>WPA_WINDOWS?war_phase_state.window_count-WPA_WINDOWS:0;
    for(uint64_t n=first;n<war_phase_state.window_count;++n) {
        const WarPhaseWindow *r=&war_phase_state.windows[n%WPA_WINDOWS];const WarPhaseTotals *t=&r->totals;
        fprintf(out,"PHASE window index=%" PRIu64 " tick=%" PRIu64 " instructions=%" PRIu64 " pc=%08" PRIx32
            " swaps=%u gameplay=%u dsp-valid=%u dsp-cycles=%" PRIu64 " presents=%" PRIu64
            " pcm15625=%" PRIu64 " pcm31250=%" PRIu64 " submitted15625=%" PRIu64 " submitted31250=%" PRIu64
            " full15625=%" PRIu64 " full31250=%" PRIu64 " rate15625=%" PRIu64 " rate31250=%" PRIu64
            " pending15625=%" PRIu64 " pending31250=%" PRIu64 " queue-min-us=%" PRIu64 " queue-max-us=%" PRIu64
            " queue-samples=%" PRIu64 " poll-max-ticks=%" PRIu64 " lag-max=%" PRIu64 " lead-max=%" PRIu64
            " full-lag-events=%" PRIu64 " full-lead-events=%" PRIu64 " full-unknown-events=%" PRIu64
            " full-lag-max=%" PRIu64 " full-lead-max=%" PRIu64 " dsp-calls=%" PRIu64 " pace-valid=%u"
            " swap-max-ticks=%" PRIu64 " present-max-ticks=%" PRIu64 "\n",
            r->index,r->tick,r->instructions,r->pc,r->swaps,r->gameplay,r->dsp_valid,r->dsp_cycles,t->presents,
            t->pcm[0],t->pcm[1],t->submitted[0],t->submitted[1],t->drops[0][0],t->drops[0][1],
            t->drops[1][0],t->drops[1][1],t->drops[2][0],t->drops[2][1],
            r->queue_samples?r->queue_min_us:0,r->queue_max_us,r->queue_samples,r->poll_max_ticks,
            r->lag_max_ticks,r->lead_max_ticks,r->drop_lag_events,r->drop_lead_events,r->drop_pace_unavailable,
            r->drop_lag_max_ticks,r->drop_lead_max_ticks,t->dsp_calls,r->pace_epoch!=0,r->swap_max_ticks,r->present_max_ticks);
        fprintf(out,"PHASE delivery window=%" PRIu64 " hole-starts=%" PRIu64
            " hole-ends=%" PRIu64 " hole-ticks=%" PRIu64 " hole-max-ever=%" PRIu64
            " endpoint-valid=%u endpoint-samples=%" PRIu64 " endpoint-tick=%" PRIu64
            " endpoint-epoch=%" PRIu64 " endpoint-rate=%u\n",n,t->hole_starts,t->hole_ends,
            t->hole_ticks,t->hole_max_ticks,r->endpoint_valid,r->endpoint_samples,r->endpoint_tick,
            r->endpoint_epoch,r->endpoint_rate);
        for(unsigned s=0;s<WPA_SCOPES;++s)fprintf(out,"PHASE scope window=%" PRIu64 " scope=%u calls=%" PRIu64 " ticks=%" PRIu64 "\n",n,s,t->scope_calls[s],t->scope_ticks[s]);
        for(unsigned kind=0;kind<2;++kind)for(unsigned b=0;b<WPA_BINS;++b) {
            const uint64_t count=kind?r->present_hist[b]:r->swap_hist[b];
            if(count)fprintf(out,"PHASE histogram window=%" PRIu64 " kind=%u ms-bin=%u count=%" PRIu64 "\n",n,kind,b,count);
        }
    }
    const uint64_t event_first=war_phase_state.event_count>WPA_EVENTS?war_phase_state.event_count-WPA_EVENTS:0;
    for(uint64_t n=event_first;n<war_phase_state.event_count;++n) {
        const WarPhaseEvent *r=&war_phase_state.events[n%WPA_EVENTS];
        fprintf(out,"PHASE event index=%" PRIu64 " tick=%" PRIu64 " instructions=%" PRIu64 " kind=%u frames=%u rate=%u"
            " lag=%" PRIu64 " lead=%" PRIu64 " pace-valid=%u queue-us=%" PRIu64 "\n",
            r->index,r->tick,r->instructions,r->kind,r->frames,r->rate,r->lag,r->lead,r->pace_valid,r->queue_us);
    }
    if(audio)fprintf(out,"PHASE device opens=%" PRIu64 " underruns=%" PRIu64 " restarts=%" PRIu64 " dropped=%" PRIu64 " submitted=%" PRIu64 " disabled=%u failed=%u\n",
        audio->device_opens,audio->underruns,audio->restarts,audio->dropped_frames,audio->submitted_frames,audio->playback_disabled,audio->failed);
    war_phase_state.enabled=false;
}
#endif
#endif
