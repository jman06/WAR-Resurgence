/* Private bounded hardware raster experiment. Included after scalar/row code. */
#ifndef WAR_VOODOO_GPU_RUNTIME_H
#define WAR_VOODOO_GPU_RUNTIME_H
#if defined(_WIN32)
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include "voodoo_gpu_shader.inc"
#include "texture_history.h"
#include "texture_integer_grid216.h"

enum { GPU_CASES=131072,GPU_JOBS=4096,GPU_JOB_WORDS=160,GPU_CASE_WORDS=5,GPU_LOOKUP_WORDS=262144,
       GPU_FRAME_WORDS=1048576,GPU_SCREEN=512*256,GPU_FRAME_ACTIVE=3*GPU_SCREEN,
       GPU_REASON_CAP=8*GPU_CASES,GPU_COUNTER_CAP=((GPU_REASON_CAP+63)/64+256)*5,
       GPU_GATHER_BASE=GPU_FRAME_ACTIVE+GPU_COUNTER_CAP,
       GPU_TILES=GPU_SCREEN/64,GPU_SPANS=2048*256,GPU_REFERENCES=GPU_SPANS*8,GPU_TILE_FRAME_WORDS=96 };
/* Recovery consumes layout, polygon/TMU snapshots and coordinates only.
 * CPU scanline caches are not part of GPU recovery. Keep a separately owned
 * compact record; no borrowed mutable state or unsafe type conversion. */
typedef struct {
    voodoo_state_t state;
    poly_t polygon;
    int16_t coordinates[6];
    size_t texture_epoch;
} GpuRecoveryJob;
#include "dx12_queue_transport.h"
typedef struct WarGpuPool {
    WarDx12Compute dx;
    WarTextureHistory *texture_history;
    bool dx12_backend;
    ID3D11Device *device;ID3D11DeviceContext *context;ID3D11ComputeShader *shader;
    ID3D11Buffer *input[8],*output[1],*staging[1],*constants;
    ID3D11Query *completion;
    ID3D11ShaderResourceView *view[8];ID3D11UnorderedAccessView *uav[1];
    uint32_t records[GPU_SPANS][GPU_CASE_WORDS],jobs[GPU_JOBS][GPU_JOB_WORDS],lookup[GPU_LOOKUP_WORDS];
    uint32_t pairs[GPU_TILES][4],ids[GPU_REFERENCES],frame[GPU_TILES*GPU_TILE_FRAME_WORDS],counts[GPU_TILES],starts[GPU_TILES];
    GpuRecoveryJob fallback[GPU_JOBS];
    unsigned record_count,covered_count,reference_count,job_count,lookup_count,active_job,unique_count;
    unsigned submitted_records,submitted_jobs,touched_count,pending_batches,submitted_counter_words,completed_batches;
    uint32_t submitted_pixels_in,touched[GPU_TILES];
    bool resident[GPU_TILES],gather_ready,pixel_domain,validate_only,pixel_capacity_exhausted;
    uint32_t grouped[GPU_TILES];
    uint64_t submission_spans,submission_references,command_transfer_bytes,device_syncs,device_sync_failures,device_sync_elisions;
    uint64_t framebuffer_readbacks,framebuffer_readback_bytes;
    uint32_t pixels_in,counter_committed[5];
    unsigned counter_committed_jobs,counter_committed_words;
    uint64_t counter_readbacks,counter_readback_bytes;
    bool disabled,texture_ready[2],texture_dirty[2][1024];
    uint64_t texture_transfer_bytes,frame_transfer_bytes;
    uint64_t texture_generation,texture_version[2][1024];
    uint64_t hardware_batches,hardware_pixels,software_batches,unsupported;
    struct { unsigned offset,count;const uint32_t *immutable; } tables[64];unsigned table_count;
} WarGpuPool;

_Static_assert(GPU_JOBS==4096 && GPU_SPANS==524288,"Reviewed bounded job/span budgets");
_Static_assert(GPU_COUNTER_CAP==83200 && GPU_GATHER_BASE==476416,"Keep validated shader storage");
_Static_assert(sizeof(WarGpuPool)<96u*1024u*1024u,"Recovery owner exceeds reviewed memory budget");

static bool gpu_resources_close(WarGpuPool *g)
{
    if(g->dx12_backend)return dx12_close(&g->dx);
    if(g->context)ID3D11DeviceContext_ClearState(g->context);
    for(unsigned n=0;n<8;++n) { if(g->view[n])ID3D11ShaderResourceView_Release(g->view[n]);
        if(g->input[n])ID3D11Buffer_Release(g->input[n]);
        g->view[n]=NULL;g->input[n]=NULL; }
    for(unsigned n=0;n<1;++n) { if(g->uav[n])ID3D11UnorderedAccessView_Release(g->uav[n]);
        if(g->staging[n])ID3D11Buffer_Release(g->staging[n]);
        if(g->output[n])ID3D11Buffer_Release(g->output[n]);
        g->uav[n]=NULL;g->staging[n]=g->output[n]=NULL; }
    if(g->completion)ID3D11Query_Release(g->completion);
    g->completion=NULL;
    if(g->constants)ID3D11Buffer_Release(g->constants);
    if(g->shader)ID3D11ComputeShader_Release(g->shader);
    if(g->context)ID3D11DeviceContext_Release(g->context);
    if(g->device)ID3D11Device_Release(g->device);
    g->constants=NULL;g->shader=NULL;g->context=NULL;g->device=NULL;
    return true;
}
static bool gpu_create_input(WarGpuPool *g,unsigned slot,unsigned bytes,bool raw)
{
    D3D11_BUFFER_DESC desc={0};desc.ByteWidth=bytes;desc.Usage=D3D11_USAGE_DEFAULT;
    desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.MiscFlags=raw?D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS:D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.StructureByteStride=raw?0:4;
    if(FAILED(ID3D11Device_CreateBuffer(g->device,&desc,NULL,&g->input[slot])))return false;
    D3D11_SHADER_RESOURCE_VIEW_DESC view={0};
    if(raw) { view.Format=DXGI_FORMAT_R32_TYPELESS;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
        view.BufferEx.NumElements=bytes/4u;view.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW; }
    else { view.Format=DXGI_FORMAT_UNKNOWN;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;view.Buffer.NumElements=bytes/4u; }
    return SUCCEEDED(ID3D11Device_CreateShaderResourceView(g->device,(ID3D11Resource*)g->input[slot],&view,&g->view[slot]));
}
static bool gpu_create_output(WarGpuPool *g,unsigned slot,unsigned bytes)
{
    D3D11_BUFFER_DESC desc={0};desc.ByteWidth=bytes;desc.Usage=D3D11_USAGE_DEFAULT;
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=4;
    if(FAILED(ID3D11Device_CreateBuffer(g->device,&desc,NULL,&g->output[slot])))return false;
    D3D11_UNORDERED_ACCESS_VIEW_DESC view={0};view.Format=DXGI_FORMAT_UNKNOWN;
    view.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;view.Buffer.NumElements=bytes/4u;
    if(FAILED(ID3D11Device_CreateUnorderedAccessView(g->device,(ID3D11Resource*)g->output[slot],&view,&g->uav[slot])))return false;
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.MiscFlags=0;desc.StructureByteStride=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    return SUCCEEDED(ID3D11Device_CreateBuffer(g->device,&desc,NULL,&g->staging[slot]));
}
static bool gpu_resources_open(WarGpuPool *g)
{
#ifdef WAR_GPU_TEST_OPEN_FAILURE
    (void)g;(void)feraiseexcept(FE_INVALID);return false;
#endif
    if(g->dx12_backend)return dx12_open(&g->dx);
    IDXGIFactory1 *factory=NULL;IDXGIAdapter1 *adapter=NULL;ID3DBlob *code=NULL,*errors=NULL;
    bool ok=false;
    if(FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1,(void**)&factory)))goto done;
    for(unsigned n=0;n<32;++n) {
        if(FAILED(IDXGIFactory1_EnumAdapters1(factory,n,&adapter)))break;
        DXGI_ADAPTER_DESC1 desc={0};D3D_FEATURE_LEVEL level;
        if(SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter,&desc)) && !(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)) {
            const D3D_FEATURE_LEVEL required=D3D_FEATURE_LEVEL_11_0;
            if(SUCCEEDED(D3D11CreateDevice((IDXGIAdapter*)adapter,D3D_DRIVER_TYPE_UNKNOWN,NULL,0,&required,1,
                                          D3D11_SDK_VERSION,&g->device,&level,&g->context))) {
                char name[384]={0};if(!WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,sizeof name,NULL,NULL))goto done;
                printf("GPU hardware adapter=%s vendor=%04x device=%04x feature=%04x partial-raster=1\n",name,desc.VendorId,desc.DeviceId,(unsigned)level);
                break;
            }
        }
        IDXGIAdapter1_Release(adapter);adapter=NULL;
    }
    if(!g->device||!g->context)goto done;
    if(FAILED(D3DCompile(war_gpu_shader,sizeof war_gpu_shader-1,"war-trusted-raster",NULL,NULL,"main","cs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_IEEE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors)))goto done;
    if(FAILED(ID3D11Device_CreateComputeShader(g->device,ID3D10Blob_GetBufferPointer(code),ID3D10Blob_GetBufferSize(code),NULL,&g->shader)))goto done;
    const unsigned bytes[8]={GPU_SPANS*GPU_CASE_WORDS*4u,GPU_JOBS*GPU_JOB_WORDS*4u,GPU_LOOKUP_WORDS*4u,
        4194304u,4194304u,GPU_TILES*4u*4u,GPU_REFERENCES*4u,GPU_TILES*GPU_TILE_FRAME_WORDS*4u};
    for(unsigned n=0;n<8;++n)if(!gpu_create_input(g,n,bytes[n],n==3||n==4))goto done;
    if(!gpu_create_output(g,0,(GPU_GATHER_BASE+GPU_FRAME_ACTIVE)*4u))goto done;
    D3D11_BUFFER_DESC desc={0};desc.ByteWidth=16;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(ID3D11Device_CreateBuffer(g->device,&desc,NULL,&g->constants)))goto done;
    const D3D11_QUERY_DESC query={D3D11_QUERY_EVENT,0};
    if(FAILED(ID3D11Device_CreateQuery(g->device,&query,&g->completion)))goto done;
    /* This immediate context belongs solely to this compute renderer.
       Shader and constant-buffer identity remain fixed until close. */
    ID3D11DeviceContext_CSSetShader(g->context,g->shader,NULL,0);
    ID3D11DeviceContext_CSSetConstantBuffers(g->context,0,1,&g->constants);
    ok=true;
done:
    if(errors) {
        fwrite(ID3D10Blob_GetBufferPointer(errors),1,ID3D10Blob_GetBufferSize(errors),stderr);
        ID3D10Blob_Release(errors);
    }
    if(code)ID3D10Blob_Release(code);
    if(adapter)IDXGIAdapter1_Release(adapter);
    if(factory)IDXGIFactory1_Release(factory);
    if(!ok)gpu_resources_close(g);
    return ok;
}
static void gpu_upload(WarGpuPool *g,unsigned slot,const void *data,unsigned bytes)
{
    if(g->dx12_backend) {
        if(!dx12_upload_range(&g->dx,slot,0,data,bytes))g->dx.failed=true;
        return;
    }
    const D3D11_BOX region={0,0,0,bytes,1,1};
    ID3D11DeviceContext_UpdateSubresource(g->context,(ID3D11Resource*)g->input[slot],0,&region,data,0,0);
}

/* Page versions describe exact CPU bytes, never an approximate texture hash. */
static void gpu_texture_versions_init(WarGpuPool *g)
{
    if(g->texture_generation)return;
    g->texture_generation=1;
    for(unsigned unit=0;unit<2;++unit)for(unsigned page=0;page<1024;++page)
        g->texture_version[unit][page]=1;
}
static void gpu_texture_version_advance(WarGpuPool *g,unsigned unit,unsigned address)
{
    gpu_texture_versions_init(g);
    if(g->texture_generation==UINT64_MAX) {
        /* Host metadata only: old in-flight GPU buffers are not touched. All
           owners recopy after their actual completion before subsequent use. */
        for(unsigned u=0;u<2;++u)for(unsigned p=0;p<1024;++p)g->texture_version[u][p]=1;
        for(unsigned n=0;n<WAR_DX12_SLOTS;++n)
            memset(g->dx.slots[n].texture_seen,0,sizeof g->dx.slots[n].texture_seen);
        g->texture_generation=1;
    }
    ++g->texture_generation;
    for(unsigned n=0;n<4;++n)
        g->texture_version[unit][((address+n)&4194303u)>>12]=g->texture_generation;
}
static bool gpu_owned_texture_upload(voodoo_state_t *s,WarGpuPool *g,unsigned unit)
{
    if(!s || !g || unit>=2 || !dx12_acquire(&g->dx))return false;
    gpu_texture_versions_init(g);
    WarDx12Slot *owner=&g->dx.slots[g->dx.current_slot];
    if(!owner->texture_ready[unit]) {
        if(!dx12_upload_range(&g->dx,3u+unit,0,s->tmu[unit].ram,4194304u))return false;
        memcpy(owner->texture_seen[unit],g->texture_version[unit],sizeof owner->texture_seen[unit]);
        owner->texture_ready[unit]=true;g->texture_transfer_bytes+=4194304u;return true;
    }
    unsigned page=0;
    while(page<1024) {
        if(owner->texture_seen[unit][page]==g->texture_version[unit][page]) {++page;continue;}
        const unsigned first=page;
        do {++page;}while(page<1024 && owner->texture_seen[unit][page]!=g->texture_version[unit][page]);
        if(!dx12_upload_range(&g->dx,3u+unit,first*4096u,
            s->tmu[unit].ram+first*4096u,(page-first)*4096u))return false;
        for(unsigned p=first;p<page;++p)owner->texture_seen[unit][p]=g->texture_version[unit][p];
        g->texture_transfer_bytes+=(page-first)*4096u;
    }
    return true;
}
static void gpu_texture_mark(voodoo_state_t *s,unsigned unit,unsigned address)
{
    WarGpuPool *g=s->gpu_pool;
    if(!g || g->disabled || unit>=2)return;
    if(g->dx12_backend) {gpu_texture_version_advance(g,unit,address);return;}
    for(unsigned n=0;n<4;++n)g->texture_dirty[unit][((address+n)&4194303u)>>12]=true;
}
static void gpu_upload_texture(voodoo_state_t *s,WarGpuPool *g,unsigned unit)
{
    if(g->dx12_backend) {
        if(!gpu_owned_texture_upload(s,g,unit))g->dx.failed=true;
        return;
    }
    if(!g->texture_ready[unit]) {
        gpu_upload(g,3u+unit,s->tmu[unit].ram,4194304);
        g->texture_transfer_bytes+=4194304;
        g->texture_ready[unit]=true;
        memset(g->texture_dirty[unit],0,sizeof g->texture_dirty[unit]);
        return;
    }
    unsigned page=0;
    while(page<1024) {
        if(!g->texture_dirty[unit][page]) { ++page;continue; }
        const unsigned first=page;
        do { g->texture_dirty[unit][page++]=false; }while(page<1024 && g->texture_dirty[unit][page]);
        if(g->dx12_backend) {
            if(!dx12_upload_range(&g->dx,3u+unit,first*4096u,
                s->tmu[unit].ram+first*4096u,(page-first)*4096u))g->dx.failed=true;
        } else {
        const D3D11_BOX box={first*4096u,0,0,page*4096u,1,1};
        ID3D11DeviceContext_UpdateSubresource(g->context,(ID3D11Resource*)g->input[3u+unit],0,&box,
            s->tmu[unit].ram+first*4096u,0,0);
        }
        g->texture_transfer_bytes+=(page-first)*4096u;
    }
}
/* Original clipped spans: job, first X, physical Y, exclusive last X, stipple.
 * One group owns one nonoverlapping 64-pixel tile. Lists retain job order. */
static bool gpu_bin_spans(WarGpuPool *g)
{
    if(!g || !g->record_count || g->record_count>GPU_SPANS ||
       !g->job_count || g->job_count>GPU_JOBS || !g->covered_count ||
       g->covered_count>GPU_REASON_CAP || g->unique_count>GPU_TILES)return false;
    for(unsigned n=0;n<g->unique_count;++n)if(g->grouped[n]>=GPU_TILES)return false;
    uint32_t seen[GPU_JOBS][8]={{0}};
    uint64_t covered=0;unsigned previous=0;
    for(unsigned n=0;n<g->record_count;++n) {
        const uint32_t *r=g->records[n];
        if(r[0]>=g->job_count || (n && r[0]<previous) || r[1]>=r[3] ||
           r[3]>512u || r[2]>=256u)return false;
        const uint32_t mask=1u<<(r[2]&31u);
        if(seen[r[0]][r[2]>>5]&mask)return false;
        seen[r[0]][r[2]>>5]|=mask;previous=r[0];
        covered+=r[3]-r[1];
        if(covered>GPU_REASON_CAP)return false;
    }
    if(covered!=g->covered_count)return false;
    for(unsigned n=0;n<g->unique_count;++n)g->counts[g->grouped[n]]=0;
    g->unique_count=g->reference_count=0;
    for(unsigned n=0;n<g->record_count;++n) {
        const uint32_t *r=g->records[n];
        const unsigned first=r[2]*8u+r[1]/64u,last=r[2]*8u+(r[3]-1u)/64u;
        for(unsigned tile=first;tile<=last;++tile) {
            if(!g->counts[tile]) {
                if(g->unique_count>=GPU_TILES)return false;
                g->grouped[g->unique_count]=tile;g->pairs[g->unique_count++][0]=tile;
            }
            if(g->counts[tile]>=GPU_JOBS || g->reference_count>=GPU_REFERENCES)return false;
            ++g->counts[tile];++g->reference_count;
        }
    }
    unsigned offset=0;
    for(unsigned n=0;n<g->unique_count;++n) {
        const unsigned tile=g->pairs[n][0],count=g->counts[tile];
        if(count>GPU_REFERENCES-offset)return false;
        g->pairs[n][1]=offset;g->pairs[n][2]=count;
        g->pairs[n][3]=UINT32_MAX;g->starts[tile]=offset;offset+=count;g->counts[tile]=0;
    }
    if(offset!=g->reference_count)return false;
    for(unsigned n=0;n<g->record_count;++n) {
        const uint32_t *r=g->records[n];
        const unsigned first=r[2]*8u+r[1]/64u,last=r[2]*8u+(r[3]-1u)/64u;
        for(unsigned tile=first;tile<=last;++tile)g->ids[g->starts[tile]+g->counts[tile]++]=n;
    }
    return true;
}
static bool gpu_submit(voodoo_state_t *s,WarGpuPool *g,bool final)
{
    if(g->submitted_records>GPU_REASON_CAP ||
       g->covered_count>GPU_REASON_CAP-g->submitted_records ||
       g->submitted_jobs>GPU_JOBS || g->job_count>GPU_JOBS-g->submitted_jobs ||
       !gpu_bin_spans(g))return false;
    const unsigned counter_words=g->unique_count*5u;
    if(g->submitted_counter_words>GPU_COUNTER_CAP ||
       counter_words>GPU_COUNTER_CAP-g->submitted_counter_words)return false;
    unsigned initial_count=0;
    for(unsigned n=0;n<g->unique_count;++n) {
        const unsigned tile=g->pairs[n][0],pixel=tile*64u;
        if(!g->resident[tile]) {
            if(g->touched_count>=GPU_TILES)return false;
            g->resident[tile]=true;g->touched[g->touched_count++]=tile;
            g->pairs[n][3]=initial_count;
            uint32_t *frame=g->frame+initial_count*GPU_TILE_FRAME_WORDS;
            /* Windows x64 and original RGB565/depth storage are little endian.
               Preserve exact 16-bit words with bounded contiguous copies. */
            memcpy(frame,s->fbram+s->rgboffs[0]+pixel*2u,128u);
            memcpy(frame+32u,s->fbram+s->rgboffs[1]+pixel*2u,128u);
            memcpy(frame+64u,s->fbram+s->auxoffs+pixel*2u,128u);
            ++initial_count;
        }
    }
    gpu_upload(g,0,g->records,g->record_count*GPU_CASE_WORDS*4u);
    gpu_upload(g,1,g->jobs,g->job_count*GPU_JOB_WORDS*4u);
    if(g->lookup_count)gpu_upload(g,2,g->lookup,g->lookup_count*4u);
    uint32_t needed=0;for(unsigned n=0;n<g->job_count;++n)needed|=g->jobs[n][11];
    for(unsigned unit=0;unit<2;++unit)if(needed&(1u<<unit))gpu_upload_texture(s,g,unit);
    gpu_upload(g,5,g->pairs,g->unique_count*4u*4u);
    gpu_upload(g,6,g->ids,g->reference_count*4u);
    if(initial_count)gpu_upload(g,7,g->frame,initial_count*GPU_TILE_FRAME_WORDS*4u);
    g->frame_transfer_bytes+=initial_count*GPU_TILE_FRAME_WORDS*4u;
    const bool gather=final && !g->submitted_records;
    const uint32_t constants[4]={g->unique_count,g->submitted_counter_words,0,gather?1u:0u};
    if(g->dx12_backend) {
        if(!dx12_execute(&g->dx,constants,0,0))return false;
    } else {
    ID3D11DeviceContext_UpdateSubresource(g->context,(ID3D11Resource*)g->constants,0,NULL,constants,0,0);
    ID3D11DeviceContext_CSSetShaderResources(g->context,0,8,g->view);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g->context,0,1,g->uav,NULL);
    ID3D11DeviceContext_Dispatch(g->context,g->unique_count,1,1);
    ID3D11ShaderResourceView *empty_inputs[8]={0};
    ID3D11UnorderedAccessView *empty_outputs[1]={0};
    ID3D11DeviceContext_CSSetShaderResources(g->context,0,8,empty_inputs);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g->context,0,1,empty_outputs,NULL);
    }
    g->submission_spans+=g->record_count;g->submission_references+=g->reference_count;
    g->command_transfer_bytes+=(uint64_t)g->record_count*GPU_CASE_WORDS*4u+
        (uint64_t)g->unique_count*16u+(uint64_t)g->reference_count*4u;
    g->submitted_records+=g->covered_count;g->submitted_jobs+=g->job_count;
    g->submitted_counter_words+=counter_words;
    g->submitted_pixels_in+=g->pixels_in;++g->pending_batches;g->gather_ready=gather;
    g->record_count=g->covered_count=g->reference_count=g->job_count=g->lookup_count=g->table_count=g->pixels_in=0;
    return true;
}

static void gpu_queue_clear(WarGpuPool *g)
{
    for(unsigned n=0;n<g->touched_count;++n)g->resident[g->touched[n]]=false;
    g->record_count=g->covered_count=g->reference_count=g->job_count=g->lookup_count=g->table_count=g->pixels_in=0;
    g->submitted_records=g->submitted_jobs=g->submitted_pixels_in=g->submitted_counter_words=0;
    for(unsigned n=0;n<g->unique_count;++n)g->counts[g->grouped[n]]=0;
    g->touched_count=g->pending_batches=g->unique_count=g->completed_batches=0;g->gather_ready=false;
    memset(g->counter_committed,0,sizeof g->counter_committed);
    g->counter_committed_jobs=g->counter_committed_words=0;
}

/* Guest counters can be observed/reset while pixels remain GPU-owned. Keep
 * totals for this retained recovery window, independent of current guest
 * register values. Original uint32 counter wrap occurs only in collection. */
static bool gpu_counter_delta(const WarGpuPool *g,const RasterResult *total,RasterResult *delta)
{
    if(!g || !total || !delta)return false;
    for(unsigned n=0;n<5;++n) {
        if(total->count[n]<g->counter_committed[n])return false;
    }
    *delta=*total;
    for(unsigned n=0;n<5;++n)delta->count[n]-=g->counter_committed[n];
    return true;
}
static bool gpu_collect_uncommitted(voodoo_state_t *s,WarGpuPool *g,const RasterResult *total)
{
    RasterResult delta;
    if(!s || !gpu_counter_delta(g,total,&delta))return false;
    collect_raster_result(s,&delta);
    memcpy(g->counter_committed,total->count,sizeof g->counter_committed);
    g->counter_committed_jobs=g->submitted_jobs;
    g->counter_committed_words=g->submitted_counter_words;
    return true;
}

/* Validate every bounded device counter before modifying caller state. */
static bool gpu_classification_counts(const uint32_t *words,unsigned count,unsigned records,RasterResult *result)
{
    if(!words || !result || !count || count>GPU_COUNTER_CAP || count%5u ||
       !records || records>GPU_REASON_CAP)return false;
    static const unsigned index[4]={ST_ZFUNC,ST_CHROMA,ST_AFUNC,ST_OUT};
    uint32_t totals[5]={0};uint64_t classified=0;
    for(unsigned n=0;n<count;n+=5u) {
        if(words[n+4u])return false;
        for(unsigned k=0;k<4u;++k) {
            if(words[n+k]>records)return false;
            classified+=words[n+k];
            if(classified>records)return false;
            totals[index[k]]+=words[n+k];
        }
    }
    for(unsigned k=0;k<4u;++k)result->count[index[k]]+=totals[index[k]];
    return true;
}
static bool gpu_materialize(voodoo_state_t *s,WarGpuPool *g,RasterResult *result)
{
    if(!g->submitted_records)return true;
    if(!g->touched_count || g->touched_count>GPU_TILES ||
       g->submitted_records>GPU_REASON_CAP)return false;
    for(unsigned n=0;n<g->touched_count;++n)if(g->touched[n]>=GPU_TILES)return false;
    if(!g->gather_ready) {
    for(unsigned n=0;n<g->touched_count;++n)g->pairs[n][0]=g->touched[n];
    gpu_upload(g,5,g->pairs,g->touched_count*4u*4u);
    const uint32_t constants[4]={g->touched_count,0,1,0};
    if(g->dx12_backend) {
        if(!dx12_execute(&g->dx,constants,0,0))return false;
    } else {
    ID3D11DeviceContext_UpdateSubresource(g->context,(ID3D11Resource*)g->constants,0,NULL,constants,0,0);
    ID3D11DeviceContext_CSSetShaderResources(g->context,0,8,g->view);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g->context,0,1,g->uav,NULL);
    ID3D11DeviceContext_Dispatch(g->context,g->touched_count,1,1);
    ID3D11ShaderResourceView *empty_inputs[8]={0};
    ID3D11UnorderedAccessView *empty_outputs[1]={0};
    ID3D11DeviceContext_CSSetShaderResources(g->context,0,8,empty_inputs);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g->context,0,1,empty_outputs,NULL);
    }
    }
    /* Gather only the touched color/aux words. Reasons are disjoint and bounded.
       Both copies share one staging map, with validation before CPU commit. */
    const unsigned frame_words=g->touched_count*GPU_TILE_FRAME_WORDS;
    D3D11_MAPPED_SUBRESOURCE mapped={0};bool mapped0=false,ok=false;
    if(g->dx12_backend) {
        if(!dx12_execute(&g->dx,NULL,g->touched_count,g->submitted_counter_words))goto done;
        const D3D12_RANGE range={0,(SIZE_T)(frame_words+g->submitted_counter_words)*4u};
        if(FAILED(ID3D12Resource_Map(g->dx.readback,0,&range,&mapped.pData)))goto done;
        mapped0=true;if(!mapped.pData)goto done;
    } else {
    const D3D11_BOX frame_box={GPU_GATHER_BASE*4u,0,0,(GPU_GATHER_BASE+frame_words)*4u,1,1};
    const D3D11_BOX reason_box={GPU_FRAME_ACTIVE*4u,0,0,(GPU_FRAME_ACTIVE+g->submitted_counter_words)*4u,1,1};
    ID3D11DeviceContext_CopySubresourceRegion(g->context,(ID3D11Resource*)g->staging[0],0,0,0,0,
        (ID3D11Resource*)g->output[0],0,&frame_box);
    ID3D11DeviceContext_CopySubresourceRegion(g->context,(ID3D11Resource*)g->staging[0],0,frame_words*4u,0,0,
        (ID3D11Resource*)g->output[0],0,&reason_box);
    if(FAILED(ID3D11DeviceContext_Map(g->context,(ID3D11Resource*)g->staging[0],0,D3D11_MAP_READ,0,&mapped)))goto done;
    mapped0=true;
    if(!mapped.pData)goto done;
    }
    const uint32_t *frame=mapped.pData,*reason=frame+frame_words;
    if(!gpu_classification_counts(reason,g->submitted_counter_words,g->submitted_records,result))goto done;
    RasterResult delta; if(!gpu_counter_delta(g,result,&delta))goto done;
#ifdef WAR_GPU_TEST_FAILURE
    goto done;
#endif
    for(unsigned n=0;n<g->touched_count;++n) {
        const unsigned pixel=g->touched[n]*64u;
        const uint32_t *packed=frame+n*GPU_TILE_FRAME_WORDS;
        memcpy(s->fbram+s->rgboffs[0]+pixel*2u,packed,128u);
        memcpy(s->fbram+s->rgboffs[1]+pixel*2u,packed+32u,128u);
        memcpy(s->fbram+s->auxoffs+pixel*2u,packed+64u,128u);
    }
    ++g->framebuffer_readbacks;
    g->framebuffer_readback_bytes+=(uint64_t)(frame_words+g->submitted_counter_words)*4u;
    ok=true;
done:
    if(mapped0) {
        if(g->dx12_backend) { const D3D12_RANGE none={0,0};ID3D12Resource_Unmap(g->dx.readback,0,&none); }
        else ID3D11DeviceContext_Unmap(g->context,(ID3D11Resource*)g->staging[0],0);
    }
    return ok;
}
static WarTextureView gpu_history_view(const voodoo_state_t *s)
{
    WarTextureView view = {{s->tmu[0].ram, s->tmu[1].ram},
        {(size_t)s->tmu[0].mask + 1u, (size_t)s->tmu[1].mask + 1u}};
    return view;
}
static bool gpu_pool_flush_impl(voodoo_state_t *s)
{
    WarGpuPool *g=s->gpu_pool;if(!g || (!g->job_count && !g->submitted_jobs))return true;
    bool accepted=!g->disabled;
    if(accepted && g->job_count) {
        if(g->record_count)accepted=gpu_submit(s,g,true);
        else {
            g->submitted_jobs+=g->job_count;g->submitted_pixels_in+=g->pixels_in;
            g->job_count=g->covered_count=g->reference_count=g->pixels_in=g->lookup_count=g->table_count=0;
        }
    }
    RasterResult result={0};result.count[ST_IN]=g->submitted_pixels_in;
    if(accepted && gpu_materialize(s,g,&result)) {
        if(g->texture_history && !war_txh_discard(g->texture_history))return false;
        if(!gpu_collect_uncommitted(s,g,&result))return false;
        g->hardware_batches+=g->pending_batches;
        g->hardware_pixels+=g->submitted_records;gpu_queue_clear(g);return true;
    }
    /* CPU framebuffer and original counters remain authoritative until a
       validated commit. Texture mutation still drains this complete journal. */
    const unsigned jobs=g->submitted_jobs+g->job_count;
    if(jobs>GPU_JOBS)return false;
    g->disabled=true;if(!gpu_resources_close(g))return false;result=(RasterResult){0};
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return false;
    const WarTextureView history_view = gpu_history_view(s);
    const bool history_replay = war_txh_count(g->texture_history) != 0;
    if(history_replay && !war_txh_rewind(g->texture_history,&history_view)) {
        (void)war_renderer_owned_end(&saved);return false;
    }
    accepted=true;
    for(unsigned n=0;n<jobs;++n) {
        const GpuRecoveryJob *job=&g->fallback[n];
        if(history_replay && !war_txh_advance(g->texture_history,&history_view,job->texture_epoch)) { accepted=false;break; }
        if(!raster_polygon(&job->state,&job->polygon,job->coordinates,0,1,&result)) { accepted=false;break; }
    }
    const bool texture_restored=!history_replay || war_txh_restore(g->texture_history,&history_view);
    const bool restored=war_renderer_owned_end(&saved);
    if(!texture_restored)return false;
    if(!gpu_collect_uncommitted(s,g,&result))return false;
    ++g->software_batches;gpu_queue_clear(g);
    return accepted && restored;
}

static bool gpu_pool_flush(voodoo_state_t *s)
{
    if(!s || !s->gpu_pool || (!s->gpu_pool->job_count && !s->gpu_pool->submitted_jobs))return true;
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return false;
    const bool accepted=gpu_pool_flush_impl(s);
    const bool restored=war_renderer_owned_end(&saved);
    return accepted && restored;
}
/* nopCMD(0) waits for original prior rendering. A completed event preserves
 * that synchronization without granting CPU framebuffer ownership. The bounded
 * journal, resident tiles and result counters remain until a CPU/state barrier. */
static bool gpu_sync_device(voodoo_state_t *s)
{
    WarGpuPool *g=s?s->gpu_pool:NULL;
    if(!g || g->disabled || (s->raster_pool && s->raster_pool->count))return war_voodoo_flush(s);
    if(!g->job_count && !g->submitted_jobs)return true;
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return false;
    bool accepted=true;
    /* A NOP can create another counter group set. Reserve its worst-case tile
       footprint before submission; capacity still grants CPU ownership safely. */
    if(g->submitted_counter_words>GPU_COUNTER_CAP-GPU_TILES*5u)
        accepted=war_voodoo_barrier(s,WAR_BARRIER_CAPACITY);
    if(accepted && !g->disabled && g->job_count) {
        if(g->record_count)accepted=gpu_submit(s,g,false);
        else {
            g->submitted_jobs+=g->job_count;g->submitted_pixels_in+=g->pixels_in;
            g->job_count=g->covered_count=g->reference_count=g->pixels_in=g->lookup_count=g->table_count=0;
        }
    }
    if(accepted && !g->disabled && g->submitted_records && g->completed_batches==g->pending_batches) {
        /* Every retained batch already completed at a prior real event. */
        ++g->device_sync_elisions;
    } else if(accepted && !g->disabled && g->submitted_records) {
        ++g->device_syncs;
        if(g->dx12_backend) {
            accepted=dx12_wait(&g->dx);
            if(accepted)g->completed_batches=g->pending_batches;
#ifdef WAR_GPU_TEST_SYNC_FAILURE
            accepted=false;
#endif
        } else {
        ID3D11DeviceContext_End(g->context,(ID3D11Asynchronous*)g->completion);
        ID3D11DeviceContext_Flush(g->context);
        const ULONGLONG start=GetTickCount64();
        for(;;) {
            BOOL completed=FALSE;
            const HRESULT status=ID3D11DeviceContext_GetData(g->context,
                (ID3D11Asynchronous*)g->completion,&completed,sizeof completed,0);
#ifdef WAR_GPU_TEST_SYNC_FAILURE
            accepted=false;break;
#endif
            if(FAILED(status)) { accepted=false;break; }
            if(status==S_OK && completed) { g->completed_batches=g->pending_batches;break; }
            if(GetTickCount64()-start>=2000u) { accepted=false;break; }
            Sleep(0);
        }
        }
    }
    if(!accepted) { ++g->device_sync_failures;g->disabled=true;accepted=gpu_pool_flush_impl(s); }
    const bool restored=war_renderer_owned_end(&saved);
    return accepted && restored;
}

/* Read only the validated five-way classification groups. A register read
 * does not consume color/aux words. The recovery journal and resident tiles
 * remain owned until an original CPU/layout/swap/capacity barrier. */
static bool gpu_pool_counter_sync_impl(voodoo_state_t *s)
{
    WarGpuPool *g=s?s->gpu_pool:NULL;
    if(!g || g->disabled || (s->raster_pool && s->raster_pool->count))
        return renderer_flush_owners(s);
    /* The existing device-completion path reserves bounded classification
       capacity, submits clipped jobs, and drains safely on an actual fault. */
    if(!gpu_sync_device(s))return false;
    if(g->disabled)return renderer_flush_owners(s);
    if(!g->job_count && g->counter_committed_jobs==g->submitted_jobs &&
       g->counter_committed_words==g->submitted_counter_words)return true;
    bool accepted=true,mapped0=false;
    D3D11_MAPPED_SUBRESOURCE mapped={0};
    if(accepted && (!g->submitted_records || !g->submitted_counter_words))
        return gpu_pool_flush_impl(s);
    if(accepted && (g->submitted_records>GPU_REASON_CAP ||
       g->submitted_counter_words>GPU_COUNTER_CAP || g->submitted_counter_words%5u ||
       g->submitted_jobs>GPU_JOBS))accepted=false;
    if(accepted && g->dx12_backend) {
        accepted=dx12_execute(&g->dx,NULL,0,g->submitted_counter_words);
        if(accepted) {
            const D3D12_RANGE range={0,(SIZE_T)g->submitted_counter_words*4u};
            accepted=SUCCEEDED(ID3D12Resource_Map(g->dx.readback,0,&range,&mapped.pData));
            mapped0=accepted;
        }
    } else if(accepted) {
        const D3D11_BOX box={GPU_FRAME_ACTIVE*4u,0,0,
            (GPU_FRAME_ACTIVE+g->submitted_counter_words)*4u,1,1};
        ID3D11DeviceContext_CopySubresourceRegion(g->context,
            (ID3D11Resource*)g->staging[0],0,0,0,0,(ID3D11Resource*)g->output[0],0,&box);
        accepted=SUCCEEDED(ID3D11DeviceContext_Map(g->context,
            (ID3D11Resource*)g->staging[0],0,D3D11_MAP_READ,0,&mapped));
        mapped0=accepted;
    }
    RasterResult result={0};result.count[ST_IN]=g->submitted_pixels_in;
    if(accepted)accepted=mapped.pData && gpu_classification_counts(mapped.pData,
        g->submitted_counter_words,g->submitted_records,&result);
#ifdef WAR_GPU_TEST_COUNTER_FAILURE
    if(WAR_GPU_TEST_COUNTER_FAILURE())accepted=false;
#endif
    if(mapped0) {
        if(g->dx12_backend) {
            const D3D12_RANGE none={0,0};ID3D12Resource_Unmap(g->dx.readback,0,&none);
        } else ID3D11DeviceContext_Unmap(g->context,(ID3D11Resource*)g->staging[0],0);
    }
    if(accepted)accepted=gpu_collect_uncommitted(s,g,&result);
    if(accepted) {
        ++g->counter_readbacks;
        g->counter_readback_bytes+=(uint64_t)g->submitted_counter_words*4u;
        g->completed_batches=g->pending_batches;
        return true;
    }
    /* No invalid GPU result was committed. Close actual pending resources
       before replaying all retained original jobs and subtracting totals that
       an earlier successful counter observation already exposed to the guest. */
    g->disabled=true;
    return gpu_pool_flush_impl(s);
}
static bool gpu_pool_counter_sync(voodoo_state_t *s)
{
    if(!s)return true;
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return false;
    const bool accepted=gpu_pool_counter_sync_impl(s);
    const bool restored=war_renderer_owned_end(&saved);
    return accepted && restored;
}

/* Submit original sampling against immutable owner bytes before changed
 * live RAM; retain texture epochs for recovery. Uncertainty drains safely. */
/* Submit old immutable texture bytes before journaling the next epoch.
 * Texture writes do not imply a NOP wait. Original observers still complete
 * the queue, while bounded owner reuse completes only that owner's fence. */
static bool gpu_history_submit_owned(voodoo_state_t *s)
{
    WarGpuPool *g=s?s->gpu_pool:NULL;
    if(!g || g->disabled || !g->dx12_backend)return false;
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return false;
    bool accepted=true;
    if(g->submitted_counter_words>GPU_COUNTER_CAP-GPU_TILES*5u)
        accepted=war_voodoo_barrier(s,WAR_BARRIER_CAPACITY);
    if(accepted && !g->disabled && g->job_count) {
        if(g->record_count)accepted=gpu_submit(s,g,false);
        else {
            g->submitted_jobs+=g->job_count;g->submitted_pixels_in+=g->pixels_in;
            g->job_count=g->covered_count=g->reference_count=g->pixels_in=g->lookup_count=g->table_count=0;
        }
    }
    /* Exercise an actual failure at the new submission boundary. Drain owned
       GPU work and recover original pixels before allowing texture mutation. */
#ifdef WAR_GPU_TEST_SYNC_FAILURE
    if(accepted && !g->disabled && g->submitted_records)accepted=false;
#endif
    if(!accepted) {
        ++g->device_sync_failures;g->disabled=true;
        accepted=gpu_pool_flush_impl(s);
    }
    const bool restored=war_renderer_owned_end(&saved);
    return accepted && !g->disabled && restored;
}
static bool gpu_history_upload(voodoo_state_t *s,unsigned unit,unsigned address,uint32_t data)
{
    WarGpuPool *g=s?s->gpu_pool:NULL;
    if(!g || g->disabled || (!g->job_count && !g->submitted_jobs) ||
       (s->raster_pool && s->raster_pool->count))return false;
    const bool accepted=g->dx12_backend?gpu_history_submit_owned(s):gpu_sync_device(s);
    if(!accepted || g->disabled || (!g->job_count && !g->submitted_jobs))return false;
    if(!g->texture_history)g->texture_history=war_txh_create();
    if(!g->texture_history)return false;
    const WarTextureView view=gpu_history_view(s);
    return war_txh_write(g->texture_history,&view,unit,address,data);
}
static bool gpu_lookup_add(WarGpuPool *g,const uint32_t *data,unsigned count,unsigned *offset)
{
    if(!data || (count!=256 && count!=65536))return false;
    /* These three 65536-entry decode tables are initialized exactly once
       by war_voodoo_create and are never writable by a guest. Mutable palette
       and NCC lookups still require complete content comparisons/snapshots. */
    const bool immutable=count==65536u &&
        (data==t_texel[10] || data==t_texel[11] || data==t_texel[12]);
    for(unsigned n=0;n<g->table_count;++n)if(g->tables[n].count==count &&
        ((immutable && g->tables[n].immutable==data) ||
         !memcmp(g->lookup+g->tables[n].offset,data,count*4u))) {
        *offset=g->tables[n].offset;return true;
    }
    if(g->table_count>=64 || count>GPU_LOOKUP_WORDS-g->lookup_count)return false;
    *offset=g->lookup_count;memcpy(g->lookup+*offset,data,count*4u);g->lookup_count+=count;
    g->tables[g->table_count].offset=*offset;g->tables[g->table_count].count=count;
    g->tables[g->table_count].immutable=immutable?data:NULL;++g->table_count;return true;
}
static void gpu_snapshot(GpuRecoveryJob *job,const voodoo_state_t *s,const poly_t *p,const int16_t *coordinates)
{
    job->state.fbram=s->fbram;job->state.fbmask=s->fbmask;job->state.rowpixels=s->rowpixels;job->state.yorigin=s->yorigin;
    job->state.tmu_config=s->tmu_config;memcpy(job->state.fogblend,s->fogblend,64);memcpy(job->state.fogdelta,s->fogdelta,64);
    job->texture_epoch=war_txh_count(s->gpu_pool?s->gpu_pool->texture_history:NULL);
    job->polygon=*p;memcpy(job->coordinates,coordinates,sizeof job->coordinates);
    for(unsigned n=0;n<2;++n) {
        if(!p->tex[n])continue;
        const tmu_t *t=p->tex[n];tmu_t *copy=&job->state.tmu[n];
        copy->r=t->r;copy->ram=t->ram;copy->mask=t->mask;copy->wmask=t->wmask;copy->hmask=t->hmask;
        copy->detailscale=t->detailscale;copy->lodmask=t->lodmask;copy->lodmin=t->lodmin;copy->lodmax=t->lodmax;
        copy->lodbias=t->lodbias;copy->detailmax=t->detailmax;copy->detailbias=t->detailbias;
        memcpy(copy->lodoffset,t->lodoffset,sizeof copy->lodoffset);copy->lookup=t->lookup;
        if(t->lookup==t->palette[0]||t->lookup==t->palette[1]||t->lookup==t->ncc[0]||t->lookup==t->ncc[1]) {
            memcpy(copy->palette[0],t->lookup,sizeof copy->palette[0]);copy->lookup=copy->palette[0];
        }
        job->polygon.tex[n]=copy;
    }
}
static bool gpu_immutable_lookup(unsigned fmt,const uint32_t *data)
{
    return data && fmt>=10u && fmt<=12u && t_texel[fmt] && data==t_texel[fmt];
}

static bool gpu_prepare_job(WarGpuPool *g,const voodoo_state_t *s,const poly_t *p,const int16_t *coordinates)
{
    if(g->submitted_jobs>=GPU_JOBS || g->job_count>=GPU_JOBS-g->submitted_jobs)return false;
    uint32_t *j=g->jobs[g->job_count];memset(j,0,GPU_JOB_WORDS*4u);
    j[0]=p->fbzmode;j[1]=p->fbzcp;j[2]=p->alphamode;j[3]=p->fogmode;
    j[4]=p->color0;j[5]=p->color1;j[6]=p->chromakey;j[7]=p->fogcolor;j[8]=p->zacolor;
    j[9]=p->alpharef;j[10]=s->tmu_config;j[12]=(uint32_t)p->send_config;
    for(unsigned n=0;n<64;++n) { j[16+n/4]|=(uint32_t)s->fogblend[n]<<(8u*(n%4));j[32+n/4]|=(uint32_t)s->fogdelta[n]<<(8u*(n%4)); }
    for(unsigned unit=0;unit<2;++unit) {
        const tmu_t *t=p->tex[unit];if(!t)continue;
        j[11]|=1u<<unit;uint32_t *v=j+48u+24u*unit;
        unsigned offset;const unsigned fmt=BIT(p->texmode[unit],8,4),count=fmt>=10 && fmt<=12?65536u:256u;
        const bool immutable=gpu_immutable_lookup(fmt,t->lookup);offset=0;
        if(!immutable && !gpu_lookup_add(g,t->lookup,count,&offset))return false;
        v[0]=p->texmode[unit];v[1]=t->mask;v[2]=t->wmask;v[3]=t->hmask;
        v[4]=(uint32_t)t->lodmin;v[5]=(uint32_t)t->lodmax;v[6]=(uint32_t)t->lodbias;v[7]=t->lodmask;
        v[8]=(uint32_t)t->detailmax;v[9]=(uint32_t)t->detailbias;v[10]=t->detailscale;v[11]=(uint32_t)p->lodbase[unit];
        v[12]=offset;v[13]=count;memcpy(v+14,t->lodoffset,9u*4u);v[23]=immutable?1u:0u;
    }
    const uint32_t color_start[4]={(uint32_t)p->starta,(uint32_t)p->startr,(uint32_t)p->startg,(uint32_t)p->startb};
    const uint32_t color_dx[4]={(uint32_t)p->dadx,(uint32_t)p->drdx,(uint32_t)p->dgdx,(uint32_t)p->dbdx};
    const uint32_t color_dy[4]={(uint32_t)p->dady,(uint32_t)p->drdy,(uint32_t)p->dgdy,(uint32_t)p->dbdy};
    memcpy(j+96,color_start,sizeof color_start);memcpy(j+100,color_dx,sizeof color_dx);memcpy(j+104,color_dy,sizeof color_dy);
    j[108]=(uint32_t)p->startz;j[109]=(uint32_t)p->dzdx;j[110]=(uint32_t)p->dzdy;
    const uint64_t wide[3]={(uint64_t)p->startw,(uint64_t)p->dwdx,(uint64_t)p->dwdy};
    for(unsigned k=0;k<3;++k) { j[111+2*k]=(uint32_t)wide[k];j[112+2*k]=(uint32_t)(wide[k]>>32); }
    j[117]=(uint32_t)(p->ax>>4);j[118]=(uint32_t)(p->ay>>4);j[119]=(uint32_t)s->yorigin;
    /* Exact integer starts/gradients, accepted only in the existing
       no-wrap and 53-bit texture domain. CPU scan conversion stays intact. */
    for(unsigned unit=0;unit<2;++unit) {
        if(!p->tex[unit] || (unit==0 && p->send_config))continue;
        const vregs_t *v=&p->tex[unit]->r;
        const uint64_t raw[9]={(uint64_t)v->starts,(uint64_t)v->startt,(uint64_t)v->startw,
            (uint64_t)v->dsdx,(uint64_t)v->dtdx,(uint64_t)v->dwdx,
            (uint64_t)v->dsdy,(uint64_t)v->dtdy,(uint64_t)v->dwdy};
        for(unsigned k=0;k<9;++k) { j[120+unit*18+k*2]=(uint32_t)raw[k];
            j[121+unit*18+k*2]=(uint32_t)(raw[k]>>32); }
    }
    gpu_snapshot(&g->fallback[g->submitted_jobs+g->job_count],s,p,coordinates);g->active_job=g->job_count++;return true;
}
/* Same bounded texture/lookup layout; whole-triangle and clipped-pixel proofs
 * share these requirements. No unknown pointer/table is admitted. */
static bool gpu_texture_parameters_safe(const tmu_t *t)
{
    return t->mask==4194303 && t->wmask<=255 && t->hmask<=255 && t->lodmin>=0 &&
        t->lodmax<=2048 && t->lodmin<=t->lodmax && t->lodmask && t->lodmask<=511 &&
        t->detailscale<=7 && raster_lookup_known(t);
}
static bool gpu_texture_domain(const poly_t *p,const tmu_t *t,uint32_t mode,const int16_t *coordinates)
{
    if(!gpu_texture_parameters_safe(t) || !raster_texture_safe(p,t,mode,coordinates))return false;
    const vregs_t *r=&t->r;
    const double start[3]={(double)r->starts,(double)r->startt,(double)r->startw};
    const double dx[3]={(double)r->dsdx,(double)r->dtdx,(double)r->dwdx},dy[3]={(double)r->dsdy,(double)r->dtdy,(double)r->dwdy};
    for(unsigned k=0;k<3;++k) {
        const double margin=2.0*(fabs(dx[k])+fabs(dy[k]))+(fabs(start[k])+4098.0*(fabs(dx[k])+fabs(dy[k])))*DBL_EPSILON*65536.0;
        for(unsigned n=0;n<3;++n) {
            const double x=(double)coordinates[n*2]/16.0-0.5-(p->ax>>4),y=(double)coordinates[n*2+1]/16.0-0.5-(p->ay>>4);
            const double value=start[k]+y*dy[k]+x*dx[k];
            if(!isfinite(value) || !isfinite(margin) || value-margin < -0x1p53 || value+margin > 0x1p53)return false;
        }
    }
    return true;
}
static bool gpu_layout_domain(const voodoo_state_t *s,const poly_t *p,const int16_t *c,unsigned *bound)
{
    s->gpu_pool->pixel_domain=false;
    if(!s->fbram || s->fbmask!=GPU_FRAME_WORDS*2u-1u || s->rowpixels!=512 ||
       !p->dest || !p->depth || !BIT(p->fbzmode,0,1) || s->auxoffs!=262144u*2u ||
       !((s->rgboffs[0]==0 && s->rgboffs[1]==131072u*2u)||(s->rgboffs[1]==0 && s->rgboffs[0]==131072u*2u)) ||
       p->clipleft<0 || p->clipright>512 || p->clipleft>p->clipright || p->cliptop<0 || p->clipbottom>256 || p->cliptop>p->clipbottom ||
       (p->dest!=(uint16_t*)(s->fbram+s->rgboffs[0]) && p->dest!=(uint16_t*)(s->fbram+s->rgboffs[1])) ||
       p->depth!=(uint16_t*)(s->fbram+s->auxoffs))return false;
    for(unsigned unit=0;unit<2;++unit)if(p->tex[unit] && !(unit==0 && p->send_config) &&
        !gpu_texture_domain(p,p->tex[unit],p->texmode[unit],c)) {
        if(!gpu_texture_parameters_safe(p->tex[unit]))return false;
        /* A conservative vertex hull may include offscreen or unsampled values.
           Validate every actual clipped span before accepting this owned job. */
        s->gpu_pool->pixel_domain=true;
    }
    int32_t lo_x=INT32_MAX,hi_x=INT32_MIN,lo_y=INT32_MAX,hi_y=INT32_MIN;
    for(unsigned n=0;n<3;++n) { const int32_t x=c[n*2]>>4,y=BIT(p->fbzmode,17,1)?s->yorigin-(c[n*2+1]>>4):(c[n*2+1]>>4);
        if(x<lo_x)lo_x=x;
        if(x>hi_x)hi_x=x;
        if(y<lo_y)lo_y=y;
        if(y>hi_y)hi_y=y; }
    lo_x=clampi(lo_x-2,p->clipleft,p->clipright);hi_x=clampi(hi_x+3,p->clipleft,p->clipright);
    lo_y=clampi(lo_y-2,p->cliptop,p->clipbottom);hi_y=clampi(hi_y+3,p->cliptop,p->clipbottom);
    *bound=(unsigned)(hi_x-lo_x)*(unsigned)(hi_y-lo_y);return *bound<=GPU_CASES;
}
/* Exact admission over an original clipped scanline. Raw row initialization
 * matches the scalar's modulo-2^64 arithmetic. A bounded signed endpoint proof
 * ensures all subsequent pixel iterators are exact integers in the shader's
 * existing 53-bit domain, with no wrap or zero perspective denominator. */
static bool gpu_iterator_span_domain(int64_t start,int64_t dx,int64_t dy,
                                    int32_t column,int32_t row,unsigned count,bool positive)
{
    if(!count || count>512)return false;
    const int64_t limit=INT64_C(9007199254740992);
    const uint64_t raw=(uint64_t)start+(uint64_t)(int64_t)column*(uint64_t)dx+
        (uint64_t)(int64_t)row*(uint64_t)dy;
    const int64_t first=signed64(raw);
    if(first < -limit || first>limit || (positive && first<=0))return false;
    if(count==1)return true;
    const uint64_t magnitude=dx<0?UINT64_C(0)-(uint64_t)dx:(uint64_t)dx;
    /* Both endpoint magnitudes are <=2^53. Any larger slope can only enter
       that range again through a wrap; uncertain spans retain scalar execution.
       This guard also proves the following signed multiply/add cannot overflow. */
    if(magnitude>(uint64_t)limit || magnitude>(UINT64_C(1)<<54)/(count-1u))return false;
    const int64_t last=first+(int64_t)(count-1u)*dx;
    return last>=-limit && last<=limit && (!positive || last>0);
}
/* Both endpoints and every intervening W addition are exact integers in
 * the existing 53-bit domain. A negative value throughout the clipped span
 * makes the original clampNegW rule return S=T=0 before their conversion.
 * The unchanged shader implements this same early rule. Other spans retain
 * all original S/T/W bounds, including zero/sign crossings and uncertain W. */
static bool gpu_negative_w_clamps_span(uint32_t mode,const vregs_t *r,
    int32_t column,int32_t row,unsigned count)
{
    if(!(mode&8u) || !gpu_iterator_span_domain(r->startw,r->dwdx,r->dwdy,column,row,count,false))return false;
    const uint64_t raw=(uint64_t)r->startw+(uint64_t)(int64_t)column*(uint64_t)r->dwdx+
                       (uint64_t)(int64_t)row*(uint64_t)r->dwdy;
    const int64_t first=signed64(raw),last=first+(int64_t)(count-1u)*r->dwdx;
    return first<0 && last<0;
}
/* Wide S/T may still be exact doubles when every value is on the same
 * 1024-integer grid and no signed64 wrap occurs between clipped pixels.
 * Perspective W retains the original positive/exact proof. Its conservative
 * ratio bound also preserves the scalar's supported signed64 conversion. */
/* Each iterator can independently use the original 53-bit domain or
 * the exact signed64 integer-grid proof. A small safe iterator need not share
 * the grid required by its wide partner. No shader or W bound changes here. */
static bool gpu_exact_texture_span(int64_t start,int64_t dx,int64_t dy,
    int32_t column,int32_t row,unsigned count,int64_t *first,int64_t *last)
{
    if(!first || !last)return false;
    if(gpu_iterator_span_domain(start,dx,dy,column,row,count,false)) {
        const uint64_t raw=(uint64_t)start+(uint64_t)(int64_t)column*(uint64_t)dx+
                           (uint64_t)(int64_t)row*(uint64_t)dy;
        *first=signed64(raw);*last=signed64(raw+(uint64_t)(count-1u)*(uint64_t)dx);return true;
    }
    return war_tx_exact_grid_span(start,dx,dy,column,row,count,first,last);
}
static bool gpu_proved_wide_texture(uint32_t mode,const vregs_t *r,
    int32_t column,int32_t row,unsigned count)
{
    int64_t first_s,last_s,first_t,last_t;
    if(!gpu_exact_texture_span(r->starts,r->dsdx,r->dsdy,column,row,count,&first_s,&last_s) ||
       !gpu_exact_texture_span(r->startt,r->dtdx,r->dtdy,column,row,count,&first_t,&last_t))return false;
    if(mode&1u) {
        if(!gpu_iterator_span_domain(r->startw,r->dwdx,r->dwdy,column,row,count,true))return false;
        const uint64_t raw=(uint64_t)r->startw+(uint64_t)(int64_t)column*(uint64_t)r->dwdx+
                           (uint64_t)(int64_t)row*(uint64_t)r->dwdy;
        const int64_t first_w=signed64(raw),last_w=first_w+(int64_t)(count-1u)*r->dwdx;
        return war_tx_perspective_bound(first_s,last_s,first_t,last_t,first_w<last_w?first_w:last_w);
    }
    /* Affine clampNegW still observes W's sign. Without that bit W is unused. */
    return !(mode&8u) || gpu_iterator_span_domain(r->startw,r->dwdx,r->dwdy,column,row,count,false);
}
static bool gpu_visible_texture_domain(voodoo_state_t *s,const poly_t *p,
    int32_t original_y,int32_t first,int32_t last)
{
    if(first<0 || last>512 || first>=last)return false;
    const unsigned count=(unsigned)(last-first);
    const int32_t column=first-(p->ax>>4),row=original_y-(p->ay>>4);
    for(unsigned unit=0;unit<2;++unit) {
        if(!p->tex[unit] || (unit==0 && p->send_config))continue;
        const vregs_t *r=&p->tex[unit]->r;
        if(gpu_negative_w_clamps_span(p->texmode[unit],r,column,row,count))continue;
        const bool s_safe=gpu_iterator_span_domain(r->starts,r->dsdx,r->dsdy,column,row,count,false);
        const bool t_safe=gpu_iterator_span_domain(r->startt,r->dtdx,r->dtdy,column,row,count,false);
        if((!s_safe || !t_safe) && gpu_proved_wide_texture(p->texmode[unit],r,column,row,count)) {
            WarGpuPool *g=s->gpu_pool;
            if(!g->validate_only) {
                if(g->active_job>=g->job_count || g->active_job>=GPU_JOBS)return false;
                g->jobs[g->active_job][13]|=1u<<unit;
            }
            continue;
        }
        if(!s_safe || !t_safe || (BIT(p->texmode[unit],0,1) &&
           !gpu_iterator_span_domain(r->startw,r->dwdx,r->dwdy,column,row,count,true)))return false;
    }
    return true;
}
static bool gpu_collect_row(voodoo_state_t *s,const poly_t *p,int32_t y,int32_t startx,int32_t stopx)
{
    WarGpuPool *g=s->gpu_pool;const uint32_t fm=p->fbzmode;
    const int32_t scry=BIT(fm,17,1)?s->yorigin-y:y;
    g->pixels_in+=(uint32_t)(stopx-startx);
    if(scry<p->cliptop || scry>=p->clipbottom || startx>=p->clipright)return true;
    if(stopx>p->clipright)stopx=p->clipright;
    if(startx<p->clipleft)startx=p->clipleft;
    int64_t cr,dr;
    if(!clip_row(s,p->dest,scry,&startx,&stopx,&cr)||!clip_row(s,p->depth,scry,&startx,&stopx,&dr))return true;
    if(stopx-startx>4096)stopx=startx+4096;
    if(startx>=stopx)return true;
    if(startx<0 || stopx>512 || scry<0 || scry>=256 || g->record_count>=GPU_SPANS)return false;
    /* Reserve only clipped emitted pixels, including earlier GPU owners.
       Short-circuit subtraction keeps malformed counts from underflowing. */
    if(!g->validate_only && (g->submitted_records>GPU_REASON_CAP ||
       g->covered_count>GPU_REASON_CAP-g->submitted_records ||
       (unsigned)(stopx-startx)>GPU_REASON_CAP-g->submitted_records-g->covered_count)) {
        g->pixel_capacity_exhausted=true;return false;
    }
    if(g->validate_only && (g->covered_count>GPU_REASON_CAP ||
       (unsigned)(stopx-startx)>GPU_REASON_CAP-g->covered_count))return false;
    if(g->pixel_domain && !gpu_visible_texture_domain(s,p,y,startx,stopx))return false;
    if(g->validate_only)return true;
    uint32_t *out=g->records[g->record_count++];
    out[0]=g->active_job;out[1]=(uint32_t)startx;out[2]=(uint32_t)scry;
    out[3]=(uint32_t)stopx;out[4]=p->stipple;
    g->covered_count+=(unsigned)(stopx-startx);
    return true;
}

static bool gpu_collect_polygon(voodoo_state_t *s,const poly_t *p,const int16_t coordinates[6])
{
    /* Frozen scalar scan conversion: same single-precision edges/rounding. */
    float vx[3]={coordinates[0]/16.0f,coordinates[2]/16.0f,coordinates[4]/16.0f};
    float vy[3]={coordinates[1]/16.0f,coordinates[3]/16.0f,coordinates[5]/16.0f};
    int i1=0,i2=1,i3=2,tmp;
    if(vy[i2]<vy[i1]) { tmp=i1;i1=i2;i2=tmp; }
    if(vy[i3]<vy[i2]) { tmp=i2;i2=i3;i3=tmp;if(vy[i2]<vy[i1]) { tmp=i1;i1=i2;i2=tmp; } }
    float x1=vx[i1],y1=vy[i1],x2=vx[i2],y2=vy[i2],x3=vx[i3],y3=vy[i3];
    int32_t v1y=round_coord(y1),v3y=round_coord(y3);
    if(v1y < -4096)v1y=-4096;
    if(v3y>4096)v3y=4096;
    float d12=(y2==y1)?0.0f:(x2-x1)/(y2-y1),d13=(y3==y1)?0.0f:(x3-x1)/(y3-y1),d23=(y3==y2)?0.0f:(x3-x2)/(y3-y2);
    for(int32_t y=v1y;y<v3y;++y) {
        float fy=(float)y+0.5f,sx=x1+(fy-y1)*d13,ex=(fy<y2)?x1+(fy-y1)*d12:x2+(fy-y2)*d23;
        int32_t is=round_coord(sx),ie=round_coord(ex);
        if(is>ie) { tmp=is;is=ie;ie=tmp; }if(is < -4096)is=-4096;if(ie>4096)ie=4096;
        if(is<ie && !gpu_collect_row(s,p,y,is,ie))return false;
    }
    return true;
}
/* -1 original/host failure, 0 explicit scalar fallback, 1 accepted queue. */
static int gpu_try_enqueue(voodoo_state_t *s,const poly_t *p,const int16_t *c)
{
    WarGpuPool *g=s->gpu_pool;if(!g || g->disabled)return 0;
    unsigned bound;if(!gpu_layout_domain(s,p,c,&bound)) { ++g->unsupported;return 0; }
    if(s->raster_pool && s->raster_pool->count && g->pixel_domain) {
        /* The original CPU owner must remain queued when this uncertain job
           ultimately belongs to that same owner. Validate without publishing
           a GPU job or changing queue/counter state before its ownership barrier. */
        const uint32_t saved_in=g->pixels_in;
        g->validate_only=true;
        const bool valid=gpu_collect_polygon(s,p,c);
        g->validate_only=false;g->pixels_in=saved_in;
        if(!valid) { ++g->unsupported;return 0; }
    }
    if(s->raster_pool && s->raster_pool->count && !war_voodoo_barrier(s,WAR_BARRIER_GPU_OWNER))return -1;
    if(g->submitted_jobs+g->job_count==GPU_JOBS) {
        if(!war_voodoo_barrier(s,WAR_BARRIER_CAPACITY))return -1;
        if(g->disabled)return 0;
    }
    /* Bounds remain checked; reserve only actual emitted pixels. A partial
       job rolls back all queue/counter/table state before flushing. Retry
       once only for capacity exhaustion with earlier records present. */
    for(unsigned attempt=0;attempt<2;++attempt) {
        const unsigned before_records=g->record_count,before_covered=g->covered_count,before_jobs=g->job_count;
        const unsigned before_lookup=g->lookup_count,before_tables=g->table_count;
        const uint32_t before_in=g->pixels_in;
        g->pixel_capacity_exhausted=false;
        if(gpu_prepare_job(g,s,p,c) && gpu_collect_polygon(s,p,c) &&
            g->covered_count-before_covered<=bound)return 1;
        const bool full=g->record_count==GPU_SPANS && before_records>0;
        const bool pixel_full=g->pixel_capacity_exhausted &&
            (before_records>0 || g->submitted_records>0);
        g->record_count=before_records;g->covered_count=before_covered;g->job_count=before_jobs;g->pixels_in=before_in;
        g->lookup_count=before_lookup;g->table_count=before_tables;
        if(pixel_full && attempt==0 && !g->disabled) {
            /* Rollback above leaves only complete earlier jobs. Their normal
               capacity barrier validates/reclaims pixels before one retry. */
            if(!war_voodoo_barrier(s,WAR_BARRIER_CAPACITY))return -1;
            if(!g->disabled)continue;
        } else if(full && attempt==0 && !g->disabled) {
            if(!gpu_submit(s,g,false)) {
                g->disabled=true;
                if(!war_voodoo_barrier(s,WAR_BARRIER_CAPACITY))return -1;
            }
            if(!g->disabled)continue;
        } else if(!war_voodoo_barrier(s,WAR_BARRIER_CPU_OWNER))return -1;
        ++g->unsupported;return 0;
    }
    return -1;
}
static WarGpuSelection gpu_select_impl(voodoo_state_t *s,bool enabled)
{
    if(!s)return WAR_GPU_FAILED;
    if(!enabled) {
        if(!gpu_pool_flush(s))return WAR_GPU_FAILED;
        if(s->gpu_pool) { if(!gpu_resources_close(s->gpu_pool))return WAR_GPU_FAILED;if(!war_txh_destroy(&s->gpu_pool->texture_history))return WAR_GPU_FAILED;free(s->gpu_pool);s->gpu_pool=NULL; }
        return WAR_GPU_SOFTWARE;
    }
    if(s->gpu_pool)return s->gpu_pool->disabled?WAR_GPU_SOFTWARE:WAR_GPU_ACTIVE;
    if(!war_voodoo_flush(s))return WAR_GPU_FAILED;
    WarGpuPool *g=calloc(1,sizeof *g);if(!g)return WAR_GPU_SOFTWARE;
    g->dx12_backend=s->gpu_backend==WAR_GPU_D3D12;
    if(!gpu_resources_open(g)) {
        /* A failed close must retain every resource under the renderer owner.
           This also covers partial initialization and a retryable event failure. */
        if(!gpu_resources_close(g)) { g->disabled=true;s->gpu_pool=g;return WAR_GPU_FAILED; }
        free(g);return WAR_GPU_SOFTWARE;
    }
    /* Retain bounded CPU workers for independently safe GPU-domain fallbacks.
       Only one owner may have pending framebuffer writes at an original barrier. */
    s->gpu_pool=g;return WAR_GPU_ACTIVE;
}
WarGpuSelection war_voodoo_select_gpu(voodoo_state_t *s,bool enabled)
{
    if(!s)return WAR_GPU_FAILED;
    WarRendererEnvironment saved;if(!war_renderer_owned_begin(&saved))return WAR_GPU_FAILED;
    const WarGpuSelection result=gpu_select_impl(s,enabled);
    if(!war_renderer_owned_end(&saved))return WAR_GPU_FAILED;
    return result;
}
WarGpuSelection war_voodoo_select_backend(voodoo_state_t *s,WarGpuBackend backend)
{
    if(!s || (unsigned)backend>WAR_GPU_D3D12)return WAR_GPU_FAILED;
    if(s->gpu_pool && s->gpu_backend==backend)
        return s->gpu_pool->disabled?WAR_GPU_SOFTWARE:WAR_GPU_ACTIVE;
    if(war_voodoo_select_gpu(s,false)==WAR_GPU_FAILED)return WAR_GPU_FAILED;
    s->gpu_backend=backend;return war_voodoo_select_gpu(s,true);
}
WarGpuBackend war_voodoo_gpu_backend(const voodoo_state_t *s)
{ return s?s->gpu_backend:WAR_GPU_D3D11; }
bool war_voodoo_set_gpu(voodoo_state_t *s,bool enabled)
{
    return war_voodoo_select_gpu(s,enabled)==(enabled?WAR_GPU_ACTIVE:WAR_GPU_SOFTWARE);
}
WarGpuStats war_voodoo_gpu_stats(const voodoo_state_t *s)
{
    const WarGpuPool *g=s?s->gpu_pool:NULL;
    return (WarGpuStats){g && !g->disabled,g?g->covered_count+g->submitted_records:0,g?g->job_count+g->submitted_jobs:0,
        g?g->hardware_batches:0,g?g->hardware_pixels:0,g?g->software_batches:0,g?g->unsupported:0,g?g->texture_transfer_bytes:0,g?g->frame_transfer_bytes:0,
        g?g->framebuffer_readbacks:0,g?g->framebuffer_readback_bytes:0,g?g->pending_batches:0,
        g?g->submission_spans:0,g?g->submission_references:0,g?g->command_transfer_bytes:0,
        g?g->device_syncs:0,g?g->device_sync_failures:0,g?g->device_sync_elisions:0,
        g?g->counter_readbacks:0,g?g->counter_readback_bytes:0};
}
#else
static bool gpu_pool_counter_sync(voodoo_state_t *s) { return renderer_flush_owners(s); }
static bool gpu_sync_device(voodoo_state_t *s) { return war_voodoo_flush(s); }
static void gpu_texture_mark(voodoo_state_t *s,unsigned unit,unsigned address) { (void)s;(void)unit;(void)address; }
static bool gpu_pool_flush(voodoo_state_t *s) { (void)s;return true; }
static int gpu_try_enqueue(voodoo_state_t *s,const poly_t *p,const int16_t *c) { (void)s;(void)p;(void)c;return 0; }
WarGpuSelection war_voodoo_select_backend(voodoo_state_t *s,WarGpuBackend backend)
{ return !s || (unsigned)backend>WAR_GPU_D3D12?WAR_GPU_FAILED:WAR_GPU_SOFTWARE; }
WarGpuBackend war_voodoo_gpu_backend(const voodoo_state_t *s)
{ (void)s;return WAR_GPU_D3D11; }
bool war_voodoo_set_gpu(voodoo_state_t *s,bool enabled) { return s && !enabled; }
WarGpuSelection war_voodoo_select_gpu(voodoo_state_t *s,bool enabled)
{ (void)enabled;return s?WAR_GPU_SOFTWARE:WAR_GPU_FAILED; }
WarGpuStats war_voodoo_gpu_stats(const voodoo_state_t *s) { (void)s;return (WarGpuStats){0}; }
#endif
#endif
