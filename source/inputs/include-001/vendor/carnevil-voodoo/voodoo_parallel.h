/* Private bounded Windows row queue. Included after the shared scalar raster.
 * All pixel equations remain in vegas_voodoo.c. No guest state or clock change. */
#ifndef WAR_VOODOO_PARALLEL_H
#define WAR_VOODOO_PARALLEL_H
#include <float.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdatomic.h>

enum { WAR_RASTER_CAPACITY=256, WAR_RASTER_MAX_WORKERS=8,WAR_RASTER_STRIPES=16,WAR_RASTER_ROWS=1024 };
typedef struct { int32_t y,left,right; } RasterSpan;
typedef struct {
    voodoo_state_t state;
    poly_t polygon;
    int16_t coordinates[6];
    RasterSpan spans[WAR_RASTER_ROWS];
    unsigned span_start[WAR_RASTER_STRIPES],span_count[WAR_RASTER_STRIPES];
    uint32_t excluded_pixels[WAR_RASTER_STRIPES];
    bool spans_valid;
} RasterJob;
typedef struct {
    WarRasterPool *pool;
    unsigned index;
    HANDLE thread, start, done;
    RasterResult result;
} RasterWorker;
struct WarRasterPool {
    unsigned workers, count;
    atomic_uint submitted,next_stripe;
    atomic_bool stopping, failed;
    bool joined;
    RasterWorker worker[WAR_RASTER_MAX_WORKERS];
    RasterJob job[WAR_RASTER_CAPACITY];
};

static bool raster_lookup_known(const tmu_t *t)
{
    if (t->lookup==t->palette[0] || t->lookup==t->palette[1] ||
        t->lookup==t->ncc[0] || t->lookup==t->ncc[1]) return true;
    for (unsigned n=0;n<16;++n) if (t->lookup && t->lookup==t_texel[n]) return true;
    return false;
}

/* A linear iterator is bounded by its values at the quantized vertices.
 * Covered pixel centers are inside that triangle. The expanded error bound
 * also covers nearest-double arithmetic and scanline additions. Uncertain
 * cases execute serially at the original command rather than queuing faults. */
static bool raster_texture_safe(const poly_t *p,const tmu_t *t,uint32_t mode,
                                const int16_t coordinates[6])
{
    if (!raster_lookup_known(t)) return false;
    const vregs_t *r=&t->r;
    const double start[3]={(double)r->starts,(double)r->startt,(double)r->startw};
    const double dx[3]={(double)r->dsdx,(double)r->dtdx,(double)r->dwdx};
    const double dy[3]={(double)r->dsdy,(double)r->dtdy,(double)r->dwdy};
    double low[3]={DBL_MAX,DBL_MAX,DBL_MAX},high[3]={-DBL_MAX,-DBL_MAX,-DBL_MAX};
    double margin[3];
    for (unsigned k=0;k<3;++k)
        /* Expand the coverage hull by two pixels for float edge/rounding
           uncertainty, in addition to the double iterator error bound. */
        margin[k]=2.0*(fabs(dx[k])+fabs(dy[k]))+
            (fabs(start[k])+4098.0*(fabs(dx[k])+fabs(dy[k])))*DBL_EPSILON*65536.0;
    for (unsigned i=0;i<3;++i) {
        const double x=(double)coordinates[i*2]/16.0-0.5-(p->ax>>4);
        const double y=(double)coordinates[i*2+1]/16.0-0.5-(p->ay>>4);
        for (unsigned k=0;k<3;++k) {
            const double value=start[k]+y*dy[k]+x*dx[k];
            if (!isfinite(value) || !isfinite(margin[k])) return false;
            if (value<low[k]) low[k]=value;
            if (value>high[k]) high[k]=value;
        }
    }
    /* Integer row initialization wraps at 64 bits. Queue only a hull whose
       expanded raw S/T/W ranges cannot wrap; uncertain commands stay serial
       so their original failure site remains observable. */
    for (unsigned k=0;k<3;++k)
        if (!(low[k]-margin[k]>-0x1p63 && high[k]+margin[k]<0x1p63)) return false;
    const double max_s=fmax(fabs(low[0]),fabs(high[0]))+margin[0];
    const double max_t=fmax(fabs(low[1]),fabs(high[1]))+margin[1];
    if (!BIT(mode,0,1))
        return max_s/(1u<<24)<0x1p63 && max_t/(1u<<24)<0x1p63;
    if (BIT(mode,3,1) && high[2]+margin[2]<0) return true;
    const double min_w=low[2]-margin[2];
    if (!(min_w>0)) return false;
    const double bound_s=max_s*256.0/min_w,bound_t=max_t*256.0/min_w;
    return isfinite(bound_s) && isfinite(bound_t) && bound_s<0x1p63 && bound_t<0x1p63;
}

static bool raster_parallel_safe(const voodoo_state_t *s,const poly_t *p,
                                 const int16_t coordinates[6])
{
    if (!s->raster_pool || !p->dest || !p->depth || !BIT(p->fbzmode,0,1) ||
        !s->rowpixels || s->rowpixels>1024 || s->fbmask==UINT32_MAX ||
        p->clipleft<0 || p->clipright>(int32_t)s->rowpixels ||
        p->cliptop<0 || p->clipbottom<p->cliptop) return false;
    const uint32_t bytes=s->fbmask+1u;
    const uint32_t plane=s->rgboffs[0]>s->rgboffs[1]?s->rgboffs[0]:s->rgboffs[1];
    if (!plane || plane>bytes/3u || plane%(s->rowpixels*2u) ||
        (s->rgboffs[0] && s->rgboffs[1]) || s->auxoffs!=2u*plane ||
        p->clipbottom>(int32_t)(plane/(s->rowpixels*2u)) ||
        (p->dest!=(uint16_t*)(s->fbram+s->rgboffs[0]) &&
         p->dest!=(uint16_t*)(s->fbram+s->rgboffs[1])) ||
        p->depth!=(uint16_t*)(s->fbram+s->auxoffs)) return false;
    for (unsigned unit=0;unit<2;++unit) {
        if (!p->tex[unit] || (!unit && p->send_config)) continue;
        if (!raster_texture_safe(p,p->tex[unit],p->texmode[unit],coordinates)) return false;
    }
    return true;
}

static bool raster_cache_prepare(RasterJob *job)
{
    job->spans_valid=false;
    const voodoo_state_t *s=&job->state;const poly_t *p=&job->polygon;
    const int16_t *coordinates=job->coordinates;
    if(!BIT(p->fbzmode,0,1) || p->cliptop<0 || p->clipbottom>WAR_RASTER_ROWS || p->clipbottom<p->cliptop)return false;
    RasterSpan ordered[WAR_RASTER_ROWS];unsigned count=0;
    memset(job->span_count,0,sizeof job->span_count);
    memset(job->excluded_pixels,0,sizeof job->excluded_pixels);
    /* scan conversion: vertices are 12.4 */
    float vx[3] = { coordinates[0]/16.0f,coordinates[2]/16.0f,coordinates[4]/16.0f };
    float vy[3] = { coordinates[1]/16.0f,coordinates[3]/16.0f,coordinates[5]/16.0f };
    int i1 = 0, i2 = 1, i3 = 2, tmp;
    if (vy[i2] < vy[i1]) { tmp = i1; i1 = i2; i2 = tmp; }
    if (vy[i3] < vy[i2]) { tmp = i2; i2 = i3; i3 = tmp; if (vy[i2] < vy[i1]) { tmp = i1; i1 = i2; i2 = tmp; } }
    float x1 = vx[i1], y1 = vy[i1], x2 = vx[i2], y2 = vy[i2], x3 = vx[i3], y3 = vy[i3];
    int32_t v1y = round_coord(y1), v3y = round_coord(y3);
    if (v1y < -4096) v1y = -4096;
    if (v3y > 4096) v3y = 4096;
    float d12 = (y2 == y1) ? 0.0f : (x2 - x1) / (y2 - y1);
    float d13 = (y3 == y1) ? 0.0f : (x3 - x1) / (y3 - y1);
    float d23 = (y3 == y2) ? 0.0f : (x3 - x2) / (y3 - y2);
    for (int32_t y = v1y; y < v3y; ++y) {
        float fy = (float)y + 0.5f;
        float sx = x1 + (fy - y1) * d13;
        float ex = (fy < y2) ? x1 + (fy - y1) * d12 : x2 + (fy - y2) * d23;
        int32_t is = round_coord(sx), ie = round_coord(ex);
        if (is > ie) { tmp = is; is = ie; ie = tmp; }
        if (is < -4096) is = -4096;
        if (ie > 4096) ie = 4096;
        if(is>=ie)continue;
        const uint32_t physical=BIT(p->fbzmode,17,1)?(uint32_t)s->yorigin-(uint32_t)y:(uint32_t)y;
        const unsigned owner=(physical>>4)&(WAR_RASTER_STRIPES-1u);
        const int32_t scry=sext(physical,32);
        if(scry<p->cliptop || scry>=p->clipbottom || is>=p->clipright) {
            job->excluded_pixels[owner]+=(uint32_t)(ie-is);continue;
        }
        if(count>=WAR_RASTER_ROWS)return false;
        ordered[count++]=(RasterSpan){y,is,ie};++job->span_count[owner];
    }

    unsigned offset=0,cursor[WAR_RASTER_STRIPES];
    for(unsigned n=0;n<WAR_RASTER_STRIPES;++n) {
        job->span_start[n]=cursor[n]=offset;offset+=job->span_count[n];
    }
    if(offset!=count)return false;
    for(unsigned n=0;n<count;++n) {
        const RasterSpan span=ordered[n];
        const uint32_t physical=BIT(p->fbzmode,17,1)?(uint32_t)s->yorigin-(uint32_t)span.y:(uint32_t)span.y;
        const unsigned owner=(physical>>4)&(WAR_RASTER_STRIPES-1u);
        if(cursor[owner]>=count)return false;
        job->spans[cursor[owner]++]=span;
    }
    job->spans_valid=true;return true;
}

static bool raster_worker_run(RasterWorker *worker)
{
    WarRasterPool *pool=worker->pool;
    const unsigned count=atomic_load_explicit(&pool->submitted,memory_order_acquire);
    worker->result=(RasterResult){0};
    if (count>WAR_RASTER_CAPACITY) return false;
    WarRendererEnvironment saved;
    if (!war_renderer_owned_begin(&saved)) return false;
    bool accepted=true;
    unsigned stripe;
    /* A worker owns each claimed physical-row residue for the complete
       ordered batch. Cached spans never cross into another worker's words. */
    while(accepted && (stripe=atomic_fetch_add_explicit(&pool->next_stripe,1,memory_order_relaxed))<WAR_RASTER_STRIPES) {
        for(unsigned i=0;i<count;++i) {
            if(atomic_load_explicit(&pool->failed,memory_order_acquire)) { accepted=false;break; }
            const RasterJob *job=&pool->job[i];
            if(!job->spans_valid) {
                if(!raster_polygon_owned(&job->state,&job->polygon,job->coordinates,stripe,WAR_RASTER_STRIPES,4,&worker->result))accepted=false;
            } else {
                worker->result.count[ST_IN]+=job->excluded_pixels[stripe];
                const unsigned first=job->span_start[stripe],rows=job->span_count[stripe];
                if(first>WAR_RASTER_ROWS || rows>WAR_RASTER_ROWS-first) { accepted=false;break; }
                for(unsigned row=0;row<rows;++row) {
                    const RasterSpan *span=&job->spans[first+row];
                    if(!raster_scanline_counted(&job->state,&job->polygon,span->y,span->left,span->right,&worker->result)) { accepted=false;break; }
                }
            }
            if(!accepted)break;
        }
    }
    const bool restored=war_renderer_owned_end(&saved);
    return accepted && restored;
}

static DWORD WINAPI raster_worker_main(void *opaque)
{
    RasterWorker *worker=opaque;
    WarRasterPool *pool=worker->pool;
    for (;;) {
        if (WaitForSingleObject(worker->start,INFINITE)!=WAIT_OBJECT_0) {
            atomic_store_explicit(&pool->failed,true,memory_order_release);
            (void)SetEvent(worker->done); return 1;
        }
        if (atomic_load_explicit(&pool->stopping,memory_order_acquire)) return 0;
        if (!raster_worker_run(worker)) atomic_store_explicit(&pool->failed,true,memory_order_release);
        if (!SetEvent(worker->done)) {
            atomic_store_explicit(&pool->failed,true,memory_order_release); return 1;
        }
    }
}

/* Never free a queue whose workers could still access it. An unsuccessful
 * shutdown retains its bounded owned memory and reports failure. */
static bool raster_pool_stop(WarRasterPool *pool)
{
    if (!pool->joined) {
        atomic_store_explicit(&pool->stopping,true,memory_order_release);
        for (unsigned n=1;n<pool->workers;++n)
            if (pool->worker[n].thread && !SetEvent(pool->worker[n].start)) return false;
        for (unsigned n=1;n<pool->workers;++n)
            if (pool->worker[n].thread && WaitForSingleObject(pool->worker[n].thread,INFINITE)!=WAIT_OBJECT_0)
                return false;
        pool->joined=true;
    }
    for (unsigned n=1;n<pool->workers;++n) {
        HANDLE *handles[]={&pool->worker[n].thread,&pool->worker[n].start,&pool->worker[n].done};
        for (unsigned h=0;h<3;++h) if (*handles[h]) {
            if (!CloseHandle(*handles[h])) return false;
            *handles[h]=NULL;
        }
    }
    return true;
}

static bool renderer_flush_owners(voodoo_state_t *s)
{
    if(s && s->gpu_pool && !gpu_pool_flush(s))return false;
    if (!s || !s->raster_pool) return true;
    WarRasterPool *pool=s->raster_pool;
    if (atomic_load_explicit(&pool->failed,memory_order_acquire)) return false;
    if (!pool->count) return true;
    atomic_store_explicit(&pool->next_stripe,0,memory_order_relaxed);
    atomic_store_explicit(&pool->submitted,pool->count,memory_order_release);
    HANDLE done[WAR_RASTER_MAX_WORKERS-1];
    for (unsigned n=1;n<pool->workers;++n) {
        done[n-1]=pool->worker[n].done;
        if (!SetEvent(pool->worker[n].start)) {
            atomic_store_explicit(&pool->failed,true,memory_order_release);
            (void)raster_pool_stop(pool); return false;
        }
    }
    if (!raster_worker_run(&pool->worker[0]))
        atomic_store_explicit(&pool->failed,true,memory_order_release);
    if (WaitForMultipleObjects(pool->workers-1,done,TRUE,INFINITE)!=WAIT_OBJECT_0) {
        atomic_store_explicit(&pool->failed,true,memory_order_release);
        (void)raster_pool_stop(pool); return false;
    }
    for (unsigned n=0;n<pool->workers;++n) collect_raster_result(s,&pool->worker[n].result);
    if (atomic_load_explicit(&pool->failed,memory_order_acquire)) return false;
    pool->count=0;
    ++s->raster_batches;
    return true;
}

bool war_voodoo_set_threads(voodoo_state_t *s,unsigned workers)
{
    if (!s || (workers!=1 && workers!=2 && workers!=4 && workers!=8)) return false;
    if(s->gpu_pool && !war_voodoo_set_gpu(s,false))return false;
    if (s->raster_pool && s->raster_pool->workers==workers) return war_voodoo_flush(s);
    if (s->raster_pool) {
        if (!war_voodoo_flush(s) || !raster_pool_stop(s->raster_pool)) return false;
        free(s->raster_pool); s->raster_pool=NULL;
    }
    if (workers==1) return true;
    WarRasterPool *pool=calloc(1,sizeof *pool);
    if (!pool) return false;
    pool->workers=workers;
    atomic_init(&pool->next_stripe,0);
    atomic_init(&pool->submitted,0); atomic_init(&pool->stopping,false); atomic_init(&pool->failed,false);
    pool->worker[0].pool=pool;
    for (unsigned n=1;n<workers;++n) {
        RasterWorker *worker=&pool->worker[n];
        worker->pool=pool; worker->index=n;
        worker->start=CreateEventA(NULL,FALSE,FALSE,NULL);
        worker->done=CreateEventA(NULL,FALSE,FALSE,NULL);
        if (worker->start && worker->done)
            worker->thread=CreateThread(NULL,0,raster_worker_main,worker,0,NULL);
        if (!worker->thread) {
            atomic_store_explicit(&pool->failed,true,memory_order_release);
            if (raster_pool_stop(pool)) free(pool);
            else s->raster_pool=pool;
            return false;
        }
    }
    s->raster_pool=pool;
    return true;
}

static bool raster_enqueue(voodoo_state_t *s,const poly_t *p,const int16_t coordinates[6])
{
    WarRasterPool *pool=s->raster_pool;
    if (atomic_load_explicit(&pool->failed,memory_order_acquire)) return false;
    if (pool->count==WAR_RASTER_CAPACITY && !war_voodoo_barrier(s,WAR_BARRIER_CAPACITY)) return false;
    RasterJob *job=&pool->job[pool->count];
    /* Raster workers consume these immutable layout/fog fields only.
       Full register files, counters and unused TMUs need no per-job copy. */
    job->state.fbram=s->fbram;job->state.fbmask=s->fbmask;
    job->state.rowpixels=s->rowpixels;job->state.yorigin=s->yorigin;
    job->state.tmu_config=s->tmu_config;
    memcpy(job->state.fogblend,s->fogblend,sizeof s->fogblend);
    memcpy(job->state.fogdelta,s->fogdelta,sizeof s->fogdelta);
    job->polygon=*p;
    memcpy(job->coordinates,coordinates,sizeof job->coordinates);
    for (unsigned n=0;n<2;++n) {
        if (!p->tex[n]) continue;
        const tmu_t *source=p->tex[n]; tmu_t *copy=&job->state.tmu[n];
        copy->r=source->r;copy->ram=source->ram;copy->mask=source->mask;
        copy->wmask=source->wmask;copy->hmask=source->hmask;
        copy->detailscale=source->detailscale;copy->lodmask=source->lodmask;
        copy->lodmin=source->lodmin;copy->lodmax=source->lodmax;
        copy->lodbias=source->lodbias;copy->detailmax=source->detailmax;
        copy->detailbias=source->detailbias;
        memcpy(copy->lodoffset,source->lodoffset,sizeof copy->lodoffset);
        copy->lookup=source->lookup;
        /* Only the selected mutable palette/NCC table is read by fetches.
           Snapshot it; static format lookup tables remain shared. Texture
           RAM is shared behind the existing flush-before-upload barrier. */
        if (source->lookup==source->palette[0] || source->lookup==source->palette[1] ||
            source->lookup==source->ncc[0] || source->lookup==source->ncc[1]) {
            memcpy(copy->palette[0],source->lookup,sizeof copy->palette[0]);
            copy->lookup=copy->palette[0];
        }
        job->polygon.tex[n]=copy;
    }
    (void)raster_cache_prepare(job); /* Out-of-domain cache shapes retain original scan conversion. */
    ++pool->count; ++s->raster_queued;
    return true;
}

WarRasterStats war_voodoo_raster_stats(const voodoo_state_t *s)
{
    if (!s) return (WarRasterStats){0};
    const WarRasterPool *pool=s->raster_pool;
    return (WarRasterStats){pool?pool->workers:1,pool?pool->count:0,
        s->raster_queued,s->raster_fallbacks,s->raster_batches,
        pool && atomic_load_explicit(&pool->failed,memory_order_acquire)};
}

#else
struct WarRasterPool { unsigned unused; };
static bool raster_parallel_safe(const voodoo_state_t *s,const poly_t *p,const int16_t c[6])
{ (void)s;(void)p;(void)c; return false; }
static bool raster_enqueue(voodoo_state_t *s,const poly_t *p,const int16_t c[6])
{ (void)s;(void)p;(void)c; return false; }
static bool renderer_flush_owners(voodoo_state_t *s) { (void)s; return true; }
bool war_voodoo_set_threads(voodoo_state_t *s,unsigned workers) { return s && workers==1; }
WarRasterStats war_voodoo_raster_stats(const voodoo_state_t *s)
{ return (WarRasterStats){s?1u:0u,0,0,0,0,false}; }
#endif
#endif
