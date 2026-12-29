/* Brief, bounded polling avoids an event round trip for short completed work.
 * Every success requires the actual fence. Slow work uses the existing event.
 * No resource lifetime, submission ordering or timeout is relaxed. */
#ifndef WAR_DX12_FENCE_WAIT_H
#define WAR_DX12_FENCE_WAIT_H
#include <stdbool.h>
#include <stdint.h>
#include <d3d12.h>
#define WAR_DX12_FENCE_POLL_LIMIT 16384u
#ifndef WAR_DX12_WAIT_EVENT
#define WAR_DX12_WAIT_EVENT WaitForSingleObject
#endif
#ifndef WAR_DX12_FENCE_PAUSE
#define WAR_DX12_FENCE_PAUSE() YieldProcessor()
#endif
static inline bool war_dx12_wait_for_fence(ID3D12Fence *fence,HANDLE event,UINT64 target)
{
    if(!fence || !event || target==UINT64_MAX)return false;
    for(unsigned n=0;n<WAR_DX12_FENCE_POLL_LIMIT;++n) {
        const UINT64 completed=ID3D12Fence_GetCompletedValue(fence);
        if(completed==UINT64_MAX)return false;
        if(completed>=target)return true;
        WAR_DX12_FENCE_PAUSE();
    }
    if(FAILED(ID3D12Fence_SetEventOnCompletion(fence,target,event)) ||
       WAR_DX12_WAIT_EVENT(event,2000u)!=WAIT_OBJECT_0)return false;
    const UINT64 completed=ID3D12Fence_GetCompletedValue(fence);
    return completed!=UINT64_MAX && completed>=target;
}
#endif
