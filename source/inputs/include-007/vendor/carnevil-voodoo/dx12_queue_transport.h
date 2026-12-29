/* Isolated offscreen API experiment. The trusted original shader is unchanged.
 * Two fixed submission owners share one queue; no application/game window is created.
 * Failed completion retains resources that the GPU might still reference. */
#ifndef WAR_DX12_COMPUTE_EXPERIMENT_H
#define WAR_DX12_COMPUTE_EXPERIMENT_H
#include <d3d12.h>
#include "voodoo_gpu_shader_native64.inc"
#include "voodoo_gpu_shader_native64_packed.inc"
#include "gpu_packed_preference.h"
#ifndef WAR_DX12_CLOSE_EVENT
#define WAR_DX12_CLOSE_EVENT CloseHandle
#endif
typedef struct {
    ID3D12CommandAllocator *allocator;
    ID3D12GraphicsCommandList *list;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *input[8];
    UINT64 retired;
    uint64_t texture_seen[2][1024];
    bool texture_ready[2];
} WarDx12Slot;
enum { WAR_DX12_SLOTS=2 };
typedef struct {
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *allocator;
    ID3D12GraphicsCommandList *list;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipeline;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *input[8],*output,*readback;
    ID3D12Fence *fence;
    HANDLE event;
    UINT64 submitted;
    unsigned input_bytes[8],uploaded_bytes[8],output_bytes;
    bool pending,failed,inputs_ready,prepared;
    unsigned current_slot,next_slot;
    WarDx12Slot slots[WAR_DX12_SLOTS];
} WarDx12Compute;

#include "dx12_fence_wait.h"
static bool dx12_wait(WarDx12Compute *g)
{
    if(!g || !g->fence || !g->event)return false;
    if(!g->pending)return true;
    if(!war_dx12_wait_for_fence(g->fence,g->event,g->submitted))return false;
    g->pending=false;return true;
}
/* Aliases identify the current owner. Only slots release COM resources. */
static void dx12_store_owner(WarDx12Compute *g)
{
    WarDx12Slot *slot=&g->slots[g->current_slot];
    slot->allocator=g->allocator;slot->list=g->list;slot->heap=g->heap;
    memcpy(slot->input,g->input,sizeof slot->input);
}
static void dx12_select_owner(WarDx12Compute *g,unsigned index)
{
    WarDx12Slot *slot=&g->slots[index];g->current_slot=index;
    g->allocator=slot->allocator;g->list=slot->list;g->heap=slot->heap;
    memcpy(g->input,slot->input,sizeof g->input);
}
static bool dx12_acquire(WarDx12Compute *g)
{
    if(!g || !g->device || !g->fence || !g->event || g->failed ||
       g->current_slot>=WAR_DX12_SLOTS || g->next_slot>=WAR_DX12_SLOTS)return false;
    if(g->prepared)return g->current_slot==g->next_slot && g->slots[g->current_slot].retired==0;
    WarDx12Slot *slot=&g->slots[g->next_slot];
    if(slot->retired>g->submitted)return false;
    if(slot->retired) {
        /* Reuse only after this exact owner completed. Other owners may run. */
        if(!war_dx12_wait_for_fence(g->fence,g->event,slot->retired)) {
            g->failed=true;return false;
        }
        slot->retired=0;
    }
    dx12_select_owner(g,g->next_slot);g->prepared=true;return true;
}
static bool dx12_close(WarDx12Compute *g)
{
    if(!g || g->current_slot>=WAR_DX12_SLOTS)return false;
    if(g->pending && !dx12_wait(g))return false;
    /* Close the event before releasing COM objects, so a handle failure
       leaves a coherent owned object that can be retried safely. */
    if(g->event) {
        if(!WAR_DX12_CLOSE_EVENT(g->event))return false;
        g->event=NULL;
    }
    dx12_store_owner(g);
    for(unsigned owner=0;owner<WAR_DX12_SLOTS;++owner) {
        WarDx12Slot *slot=&g->slots[owner];
        if(slot->list)ID3D12GraphicsCommandList_Release(slot->list);
        if(slot->allocator)ID3D12CommandAllocator_Release(slot->allocator);
        if(slot->heap)ID3D12DescriptorHeap_Release(slot->heap);
        for(unsigned n=0;n<8;++n)if(slot->input[n])ID3D12Resource_Release(slot->input[n]);
    }
    if(g->pipeline)ID3D12PipelineState_Release(g->pipeline);
    if(g->root)ID3D12RootSignature_Release(g->root);
    if(g->output)ID3D12Resource_Release(g->output);
    if(g->readback)ID3D12Resource_Release(g->readback);
    if(g->fence)ID3D12Fence_Release(g->fence);
    if(g->queue)ID3D12CommandQueue_Release(g->queue);
    if(g->device)ID3D12Device_Release(g->device);
    memset(g,0,sizeof *g);return true;
}
static bool dx12_buffer(WarDx12Compute *g,ID3D12Resource **out,unsigned bytes,
                       D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state,bool uav)
{
    if(!g || !g->device || !out || *out || !bytes || bytes>32u*1024u*1024u || bytes%4u)return false;
    D3D12_HEAP_PROPERTIES heap={0};heap.Type=type;heap.CreationNodeMask=heap.VisibleNodeMask=1;
    D3D12_RESOURCE_DESC resource={0};resource.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    resource.Width=bytes;resource.Height=1;resource.DepthOrArraySize=1;resource.MipLevels=1;
    resource.SampleDesc.Count=1;resource.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    resource.Flags=uav?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;
    return SUCCEEDED(ID3D12Device_CreateCommittedResource(g->device,&heap,D3D12_HEAP_FLAG_NONE,
        &resource,state,NULL,&IID_ID3D12Resource,(void**)out));
}
static bool dx12_create_second_owner(WarDx12Compute *g)
{
    dx12_store_owner(g);
    dx12_select_owner(g,1);
    const D3D12_COMMAND_LIST_TYPE type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
    if(FAILED(ID3D12Device_CreateCommandAllocator(g->device,type,
        &IID_ID3D12CommandAllocator,(void**)&g->allocator)) ||
       FAILED(ID3D12Device_CreateCommandList(g->device,0,type,g->allocator,g->pipeline,
        &IID_ID3D12GraphicsCommandList,(void**)&g->list)) ||
       FAILED(ID3D12GraphicsCommandList_Close(g->list)))return false;
    D3D12_DESCRIPTOR_HEAP_DESC heap={0};heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors=9;heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if(FAILED(ID3D12Device_CreateDescriptorHeap(g->device,&heap,
        &IID_ID3D12DescriptorHeap,(void**)&g->heap)))return false;
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor={0};
    if(!g->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g->heap,&descriptor))return false;
    const UINT increment=ID3D12Device_GetDescriptorHandleIncrementSize(g->device,heap.Type);
    if(!increment)return false;
    for(unsigned n=0;n<8;++n) {
        if(!dx12_buffer(g,&g->input[n],g->input_bytes[n],D3D12_HEAP_TYPE_UPLOAD,
            D3D12_RESOURCE_STATE_GENERIC_READ,false))return false;
        D3D12_SHADER_RESOURCE_VIEW_DESC view={0};view.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Buffer.NumElements=g->input_bytes[n]/4u;
        if(n==3 || n==4) {view.Format=DXGI_FORMAT_R32_TYPELESS;view.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;}
        else {view.Format=DXGI_FORMAT_UNKNOWN;view.Buffer.StructureByteStride=4;}
        ID3D12Device_CreateShaderResourceView(g->device,g->input[n],&view,descriptor);
        descriptor.ptr+=increment;
    }
    D3D12_UNORDERED_ACCESS_VIEW_DESC view={0};view.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements=g->output_bytes/4u;view.Buffer.StructureByteStride=4;
    ID3D12Device_CreateUnorderedAccessView(g->device,g->output,NULL,&view,descriptor);
    dx12_store_owner(g);dx12_select_owner(g,0);return true;
}
static bool dx12_open(WarDx12Compute *g)
{
    if(!g || g->device)return false;
    IDXGIFactory1 *factory=NULL;IDXGIAdapter1 *adapter=NULL;
    ID3DBlob *signature=NULL,*code=NULL,*errors=NULL;bool ok=false;
    if(FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1,(void**)&factory)))goto done;
    for(unsigned n=0;n<32;++n) {
        if(FAILED(IDXGIFactory1_EnumAdapters1(factory,n,&adapter)))break;
        DXGI_ADAPTER_DESC1 description={0};
        if(SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter,&description)) &&
           !(description.Flags&DXGI_ADAPTER_FLAG_SOFTWARE) &&
           SUCCEEDED(D3D12CreateDevice((IUnknown*)adapter,D3D_FEATURE_LEVEL_11_0,
               &IID_ID3D12Device,(void**)&g->device))) {
            printf("DX12 offscreen hardware vendor=%04x device=%04x\n",description.VendorId,description.DeviceId);break;
        }
        IDXGIAdapter1_Release(adapter);adapter=NULL;
    }
    if(!g->device)goto done;
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 options={0};
    D3D12_FEATURE_DATA_SHADER_MODEL model={D3D_SHADER_MODEL_6_0};
    if(FAILED(ID3D12Device_CheckFeatureSupport(g->device,D3D12_FEATURE_D3D12_OPTIONS1,&options,sizeof options)) ||
       FAILED(ID3D12Device_CheckFeatureSupport(g->device,D3D12_FEATURE_SHADER_MODEL,&model,sizeof model)) ||
       !options.Int64ShaderOps || model.HighestShaderModel<D3D_SHADER_MODEL_6_0){
        fputs("Native64 SM6 hardware unavailable; no native64 success claimed.\n",stderr);goto done;
    }
    puts("FEATURE full-native64=1 shader-model-at-least=6.0");

    bool packed_enabled=false;
    if(!war_gpu_packed_preference(&packed_enabled))goto done;
    printf("FEATURE packed-texels requested=%u selected=%u\n",packed_enabled,packed_enabled);
    D3D12_COMMAND_QUEUE_DESC queue={0};queue.Type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
    if(FAILED(ID3D12Device_CreateCommandQueue(g->device,&queue,&IID_ID3D12CommandQueue,(void**)&g->queue)) ||
       FAILED(ID3D12Device_CreateCommandAllocator(g->device,queue.Type,&IID_ID3D12CommandAllocator,(void**)&g->allocator)))goto done;
    D3D12_DESCRIPTOR_RANGE ranges[2]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,8,0,0,0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,8}};
    D3D12_ROOT_PARAMETER parameters[2]={0};
    parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues=4;
    parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges=2;parameters[1].DescriptorTable.pDescriptorRanges=ranges;
    D3D12_ROOT_SIGNATURE_DESC root={0};root.NumParameters=2;root.pParameters=parameters;
    if(FAILED(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&signature,&errors)))goto done;
    if(errors) { ID3D10Blob_Release(errors);errors=NULL; }
    if(FAILED(ID3D12Device_CreateRootSignature(g->device,0,ID3D10Blob_GetBufferPointer(signature),
        ID3D10Blob_GetBufferSize(signature),&IID_ID3D12RootSignature,(void**)&g->root)))goto done;
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline={0};pipeline.pRootSignature=g->root;
    pipeline.CS.pShaderBytecode=packed_enabled?war_gpu_dxil_native64_packed:war_gpu_dxil_native64;
    pipeline.CS.BytecodeLength=packed_enabled?sizeof war_gpu_dxil_native64_packed:sizeof war_gpu_dxil_native64;
    if(FAILED(ID3D12Device_CreateComputePipelineState(g->device,&pipeline,&IID_ID3D12PipelineState,(void**)&g->pipeline)) ||
       FAILED(ID3D12Device_CreateCommandList(g->device,0,queue.Type,g->allocator,g->pipeline,
           &IID_ID3D12GraphicsCommandList,(void**)&g->list)) || FAILED(ID3D12GraphicsCommandList_Close(g->list)))goto done;
    D3D12_DESCRIPTOR_HEAP_DESC heap={0};heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors=9;heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if(FAILED(ID3D12Device_CreateDescriptorHeap(g->device,&heap,&IID_ID3D12DescriptorHeap,(void**)&g->heap)))goto done;
    const unsigned sizes[8]={GPU_SPANS*GPU_CASE_WORDS*4u,GPU_JOBS*GPU_JOB_WORDS*4u,GPU_LOOKUP_WORDS*4u,
        4194304u,4194304u,GPU_TILES*16u,GPU_REFERENCES*4u,GPU_TILES*GPU_TILE_FRAME_WORDS*4u};
    /* The bundled C headers expose Windows aggregate-return methods with
       an explicit caller-owned result argument. Use that declared ABI. */
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor={0};
    if(!g->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(g->heap,&descriptor))goto done;
    const UINT increment=ID3D12Device_GetDescriptorHandleIncrementSize(g->device,heap.Type);
    if(!increment)goto done;
    for(unsigned n=0;n<8;++n) {
        g->input_bytes[n]=sizes[n];
        if(!dx12_buffer(g,&g->input[n],sizes[n],D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ,false))goto done;
        D3D12_SHADER_RESOURCE_VIEW_DESC view={0};view.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Buffer.NumElements=sizes[n]/4u;
        if(n==3 || n==4) { view.Format=DXGI_FORMAT_R32_TYPELESS;view.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW; }
        else { view.Format=DXGI_FORMAT_UNKNOWN;view.Buffer.StructureByteStride=4; }
        ID3D12Device_CreateShaderResourceView(g->device,g->input[n],&view,descriptor);descriptor.ptr+=increment;
    }
    g->output_bytes=(GPU_GATHER_BASE+GPU_FRAME_ACTIVE)*4u;
    if(!dx12_buffer(g,&g->output,g->output_bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true) ||
       !dx12_buffer(g,&g->readback,g->output_bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST,false))goto done;
    D3D12_UNORDERED_ACCESS_VIEW_DESC view={0};view.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements=g->output_bytes/4u;view.Buffer.StructureByteStride=4;
    ID3D12Device_CreateUnorderedAccessView(g->device,g->output,NULL,&view,descriptor);
    if(FAILED(ID3D12Device_CreateFence(g->device,0,D3D12_FENCE_FLAG_NONE,&IID_ID3D12Fence,(void**)&g->fence)))goto done;
    g->event=CreateEventA(NULL,FALSE,FALSE,NULL);if(!g->event)goto done;
    if(!dx12_create_second_owner(g))goto done;
    ok=true;
done:
    if(errors) { fwrite(ID3D10Blob_GetBufferPointer(errors),1,ID3D10Blob_GetBufferSize(errors),stderr);ID3D10Blob_Release(errors); }
    if(signature)ID3D10Blob_Release(signature);
    if(code)ID3D10Blob_Release(code);
    if(adapter)IDXGIAdapter1_Release(adapter);
    if(factory)IDXGIFactory1_Release(factory);
    if(!ok) { g->failed=true;(void)dx12_close(g); }
    return ok;
}
/* Upload memory belongs to a fixed slot. Its exact retirement fence
 * completes before any upload or allocator reuse. A dispatch with no CPU
 * readback submits asynchronously; original observers still wait. */
static bool dx12_upload_range(WarDx12Compute *g,unsigned slot,unsigned offset,
                              const void *data,unsigned bytes)
{
    if(!g || !g->device || g->failed || slot>=8 || !data || !bytes ||
       offset%4u || bytes%4u || offset>g->input_bytes[slot] || bytes>g->input_bytes[slot]-offset)return false;
    if(!dx12_acquire(g))return false;
    const D3D12_RANGE none={0,0};void *mapped=NULL;
    if(FAILED(ID3D12Resource_Map(g->input[slot],0,&none,&mapped)))return false;
    if(!mapped) { ID3D12Resource_Unmap(g->input[slot],0,&none);return false; }
    memcpy((unsigned char*)mapped+offset,data,bytes);
    const D3D12_RANGE written={offset,(SIZE_T)offset+bytes};
    ID3D12Resource_Unmap(g->input[slot],0,&written);return true;
}
static bool dx12_execute(WarDx12Compute *g,const uint32_t *constants,unsigned copy_tiles,unsigned copy_words)
{
    if(!g || !g->device || g->failed || g->submitted==UINT64_MAX ||
       copy_tiles>GPU_TILES || copy_words>GPU_COUNTER_CAP || copy_words%5u ||
       (!constants && !copy_tiles && !copy_words) || (constants && (!constants[0] || constants[0]>GPU_TILES ||
       constants[1]>GPU_COUNTER_CAP || constants[2]>1 || constants[3]>1 ||
       (!constants[2] && constants[0]*5u>GPU_COUNTER_CAP-constants[1]))))return false;
    const UINT64 frame_bytes=(UINT64)copy_tiles*GPU_TILE_FRAME_WORDS*4u;
    if(frame_bytes+(UINT64)copy_words*4u>g->output_bytes)return false;
    if(!dx12_acquire(g))return false;
    if(FAILED(ID3D12CommandAllocator_Reset(g->allocator)) ||
       FAILED(ID3D12GraphicsCommandList_Reset(g->list,g->allocator,g->pipeline)))return false;
    if(constants) {
        ID3D12GraphicsCommandList_SetComputeRootSignature(g->list,g->root);
        ID3D12GraphicsCommandList_SetDescriptorHeaps(g->list,1,&g->heap);
        ID3D12GraphicsCommandList_SetComputeRoot32BitConstants(g->list,0,4,constants,0);
        D3D12_GPU_DESCRIPTOR_HANDLE descriptor={0};
        if(!g->heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(g->heap,&descriptor))return false;
        ID3D12GraphicsCommandList_SetComputeRootDescriptorTable(g->list,1,descriptor);
        ID3D12GraphicsCommandList_Dispatch(g->list,constants[0],1,1);
    }
    if(copy_tiles || copy_words) {
        D3D12_RESOURCE_BARRIER barrier={0};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource=g->output;barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
        ID3D12GraphicsCommandList_ResourceBarrier(g->list,1,&barrier);
        if(copy_tiles)ID3D12GraphicsCommandList_CopyBufferRegion(g->list,g->readback,0,g->output,
            (UINT64)GPU_GATHER_BASE*4u,frame_bytes);
        if(copy_words)ID3D12GraphicsCommandList_CopyBufferRegion(g->list,g->readback,frame_bytes,g->output,
            (UINT64)GPU_FRAME_ACTIVE*4u,(UINT64)copy_words*4u);
        barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_SOURCE;
        barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        ID3D12GraphicsCommandList_ResourceBarrier(g->list,1,&barrier);
    } else {
        D3D12_RESOURCE_BARRIER barrier={0};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource=g->output;ID3D12GraphicsCommandList_ResourceBarrier(g->list,1,&barrier);
    }
    if(FAILED(ID3D12GraphicsCommandList_Close(g->list)))return false;
    ID3D12CommandList *list=(ID3D12CommandList*)g->list;
    ID3D12CommandQueue_ExecuteCommandLists(g->queue,1,&list);++g->submitted;g->pending=true;
    g->slots[g->current_slot].retired=g->submitted;g->prepared=false;
    g->next_slot=(g->current_slot+1u)%WAR_DX12_SLOTS;
    if(FAILED(ID3D12CommandQueue_Signal(g->queue,g->fence,g->submitted)) ||
       ((copy_tiles || copy_words) && !dx12_wait(g))) {
        g->failed=true;return false;
    }
    return true;
}
#endif
