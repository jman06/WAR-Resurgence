/* Internal synchronous interface. Draw arguments are borrowed only for the
 * duration of this call; GPU/CPU queues retain their owned immutable snapshots.
 * FIFO decoding and hardware setup remain outside this backend interface. */
#ifndef WAR_RENDERER_COMMANDS_H
#define WAR_RENDERER_COMMANDS_H
typedef enum { WAR_RENDER_DRAW,WAR_RENDER_SYNC,WAR_RENDER_MATERIALIZE,WAR_RENDER_COUNTERS,WAR_RENDER_COMMAND_COUNT } WarRenderCommandKind;
typedef struct {
    WarRenderCommandKind kind;
    WarRenderBarrier reason;
    const poly_t *polygon;
    const int16_t *coordinates;
    unsigned coordinate_count;
} WarRenderCommand;

static uint64_t renderer_tick(voodoo_state_t *s)
{
#if defined(_WIN32)
    if(s && s->render_stats.profiling && s->render_stats.clock_valid) {
        LARGE_INTEGER value;
        if(QueryPerformanceCounter(&value) && value.QuadPart>=0)return (uint64_t)value.QuadPart;
        s->render_stats.clock_valid=false;
    }
#else
    (void)s;
#endif
    return 0;
}
static void renderer_elapsed(voodoo_state_t *s,uint64_t start,uint64_t *total)
{
    if(!start)return;
    const uint64_t end=renderer_tick(s);
    if(end>=start)*total+=end-start;
}
static bool renderer_materialize(voodoo_state_t *s,WarRenderBarrier reason,bool gpu_only)
{
    if((unsigned)reason>=WAR_BARRIER_COUNT)return false;
    if(!s)return true; /* Preserve the existing no-renderer barrier behavior. */
    ++s->render_stats.barrier_calls[reason];
    const uint64_t before=war_voodoo_gpu_stats(s).framebuffer_readbacks,start=renderer_tick(s);
    const bool accepted=gpu_only?gpu_pool_flush(s):renderer_flush_owners(s);
    const uint64_t after=war_voodoo_gpu_stats(s).framebuffer_readbacks;
    if(after>=before)s->render_stats.barrier_readbacks[reason]+=after-before;
    renderer_elapsed(s,start,&s->render_stats.barrier_ticks[reason]);
    return accepted;
}
static bool renderer_counter_observe(voodoo_state_t *s)
{
    if(!s)return true;
    ++s->render_stats.barrier_calls[WAR_BARRIER_COUNTER];
    const uint64_t before=war_voodoo_gpu_stats(s).framebuffer_readbacks,start=renderer_tick(s);
    const bool accepted=gpu_pool_counter_sync(s);
    const uint64_t after=war_voodoo_gpu_stats(s).framebuffer_readbacks;
    if(after>=before)s->render_stats.barrier_readbacks[WAR_BARRIER_COUNTER]+=after-before;
    renderer_elapsed(s,start,&s->render_stats.barrier_ticks[WAR_BARRIER_COUNTER]);
    return accepted;
}
static bool renderer_draw(voodoo_state_t *s,const poly_t *p,const int16_t *coordinates)
{
    if(s->gpu_pool) {
        const int gpu_result=gpu_try_enqueue(s,p,coordinates);
        if(gpu_result<0)return false;
        if(gpu_result>0)return true;
    }
    if(s->raster_pool && raster_parallel_safe(s,p,coordinates)) {
        /* Drain only the GPU owner; earlier CPU work can stay in its queue. */
        if(!renderer_materialize(s,WAR_BARRIER_CPU_OWNER,true))return false;
        return raster_enqueue(s,p,coordinates);
    }
    if(!renderer_materialize(s,WAR_BARRIER_CPU_OWNER,false))return false;
    if(s->raster_pool)++s->raster_fallbacks;
    RasterResult result={0};
    const bool accepted=raster_polygon(s,p,coordinates,0,1,&result);
    collect_raster_result(s,&result);
    return accepted;
}
static bool renderer_execute_body(voodoo_state_t *s,const WarRenderCommand *command)
{
    if(!command || (unsigned)command->kind>=WAR_RENDER_COMMAND_COUNT ||
       (unsigned)command->reason>=WAR_BARRIER_COUNT ||
       (command->kind==WAR_RENDER_COUNTERS && command->reason!=WAR_BARRIER_COUNTER) ||
       (command->kind==WAR_RENDER_DRAW && (!s || !command->polygon ||
            !command->coordinates || command->coordinate_count!=6)) ||
       (command->kind!=WAR_RENDER_DRAW && (command->polygon || command->coordinates || command->coordinate_count)) ||
       (command->kind==WAR_RENDER_SYNC && !s)) {
        if(s)++s->render_stats.rejected_commands;
        return false;
    }
    if(command->kind==WAR_RENDER_COUNTERS)return renderer_counter_observe(s);
    if(command->kind==WAR_RENDER_MATERIALIZE)return renderer_materialize(s,command->reason,false);
    if(command->kind==WAR_RENDER_SYNC) {
        ++s->render_stats.sync_commands;
        const uint64_t start=renderer_tick(s);
        const bool accepted=gpu_sync_device(s);
        renderer_elapsed(s,start,&s->render_stats.sync_ticks);
        return accepted;
    }
    ++s->render_stats.draw_commands;
    const uint64_t start=renderer_tick(s);
    const bool accepted=renderer_draw(s,command->polygon,command->coordinates);
    renderer_elapsed(s,start,&s->render_stats.draw_ticks);
    return accepted;
}
/* Count the union of owner-thread command intervals. Nested draws, barriers
 * and synchronization remain individually reported, but are not summed. */
static bool renderer_execute(voodoo_state_t *s,const WarRenderCommand *command)
{
    if(!s || !s->render_stats.profiling || !s->render_stats.clock_valid)
        return renderer_execute_body(s,command);
    const bool outer=s->render_stats.profile_depth==0;
    const uint64_t start=outer?renderer_tick(s):0;
    if(s->render_stats.profile_depth==UINT32_MAX) {
        s->render_stats.clock_valid=false;
        return renderer_execute_body(s,command);
    }
    ++s->render_stats.profile_depth;
    const bool accepted=renderer_execute_body(s,command);
    --s->render_stats.profile_depth;
    if(outer && start) {
        const uint64_t end=renderer_tick(s);
        if(end<start || UINT64_MAX-s->render_stats.outer_command_ticks<end-start)
            s->render_stats.clock_valid=false;
        else s->render_stats.outer_command_ticks+=end-start;
    }
    return accepted;
}
bool war_voodoo_barrier(voodoo_state_t *s,WarRenderBarrier reason)
{
    const WarRenderCommand command={WAR_RENDER_MATERIALIZE,reason,NULL,NULL,0};
    return renderer_execute(s,&command);
}
bool war_voodoo_sync_counters(voodoo_state_t *s)
{
    const WarRenderCommand command={WAR_RENDER_COUNTERS,WAR_BARRIER_COUNTER,NULL,NULL,0};
    return renderer_execute(s,&command);
}
bool war_voodoo_flush(voodoo_state_t *s) { return war_voodoo_barrier(s,WAR_BARRIER_EXPLICIT); }
bool war_voodoo_set_profiling(voodoo_state_t *s,bool enabled)
{
    if(!s)return false;
    s->render_stats.profiling=enabled;
#if defined(_WIN32)
    LARGE_INTEGER frequency;
    s->render_stats.clock_valid=enabled && QueryPerformanceFrequency(&frequency) && frequency.QuadPart>0;
    if(s->render_stats.clock_valid)s->render_stats.clock_frequency=(uint64_t)frequency.QuadPart;
#else
    s->render_stats.clock_valid=false;
#endif
    return !enabled || s->render_stats.clock_valid;
}
WarRenderStats war_voodoo_render_stats(const voodoo_state_t *s)
{ return s?s->render_stats:(WarRenderStats){0}; }
#endif
