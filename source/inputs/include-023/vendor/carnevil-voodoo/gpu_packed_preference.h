/* Controlled experiment, default off; no process/system setting changes. */
#ifndef WAR_GPU_PACKED_PREFERENCE_H
#define WAR_GPU_PACKED_PREFERENCE_H
#include <stdbool.h>
#include <windows.h>
static bool war_gpu_packed_preference(bool *enabled) {
    if(!enabled)return false;
    char value[2]={0};
    const DWORD count=GetEnvironmentVariableA("WAR_DX12_PACKED_TEXELS",value,sizeof value);
    if(!count){*enabled=false;return true;}
    if(count!=1 || (value[0]!='0' && value[0]!='1'))return false;
    *enabled=value[0]=='1';return true;
}
#endif
