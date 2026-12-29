/* Optional affinity for this process only. No priority or power-policy change. */
#ifndef WAR_HOST_CPU_PREFERENCE203_H
#define WAR_HOST_CPU_PREFERENCE203_H
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned group,logical,efficiency,flags; } WarCpuRecord;
typedef struct { DWORD_PTR original,selected; bool applied; DWORD error; } WarCpuPreference;
typedef BOOL (WINAPI *WarCpuQuery)(PSYSTEM_CPU_SET_INFORMATION,ULONG,PULONG,HANDLE,ULONG);

static bool war_cpu_preference_mask(const WarCpuRecord *rows,size_t count,
    uint64_t allowed,uint64_t *selected)
{
    if(!rows || !selected || !allowed || !count || count>64)return false;
    uint64_t seen=0,mask=0;unsigned highest=0,lowest=255,available=0;
    for(size_t n=0;n<count;++n) {
        const WarCpuRecord r=rows[n];
        if(r.group || r.logical>=64 || r.efficiency>255 || r.flags>15)return false;
        const uint64_t bit=UINT64_C(1)<<r.logical;
        if(seen&bit)return false;
        seen|=bit;
        if(!(allowed&bit) || (r.flags&10u))continue;
        if(r.efficiency<lowest)lowest=r.efficiency;
        if(r.efficiency>highest){highest=r.efficiency;mask=bit;available=1;}
        else if(r.efficiency==highest){mask|=bit;++available;}
    }
    if(highest==lowest || available<2 || !mask || (mask&~allowed))return false;
    *selected=mask;return true;
}

static bool war_cpu_preference_open(WarCpuPreference *state)
{
    if(!state || state->applied)return false;
    *state=(WarCpuPreference){0};
    HMODULE kernel=GetModuleHandleW(L"kernel32.dll");
    if(!kernel){state->error=GetLastError();return false;}
    WarCpuQuery query=(WarCpuQuery)(void*)GetProcAddress(kernel,"GetSystemCpuSetInformation");
    if(!query){state->error=ERROR_NOT_SUPPORTED;return true;}
    DWORD_PTR allowed=0,system=0;
    if(!GetProcessAffinityMask(GetCurrentProcess(),&allowed,&system)){
        state->error=GetLastError();return false;
    }
    ULONG bytes=0,received=0;
    (void)query(NULL,0,&bytes,GetCurrentProcess(),0);
    if(!bytes || bytes>65536){state->error=ERROR_NOT_SUPPORTED;return true;}
    unsigned char *buffer=calloc(1,bytes);
    if(!buffer){state->error=ERROR_NOT_ENOUGH_MEMORY;return false;}
    WarCpuRecord rows[64];size_t count=0;bool valid=true;
    if(!query((PSYSTEM_CPU_SET_INFORMATION)buffer,bytes,&received,GetCurrentProcess(),0) || received>bytes){
        state->error=GetLastError();valid=false;
    }
    for(ULONG offset=0;valid && offset<received;) {
        SYSTEM_CPU_SET_INFORMATION record;
        if(received-offset<sizeof record){valid=false;break;}
        memcpy(&record,buffer+offset,sizeof record);
        if(record.Size<sizeof record || record.Size>received-offset){valid=false;break;}
        if(record.Type==CpuSetInformation){
            if(count==64){valid=false;break;}
            rows[count++]=(WarCpuRecord){record.CpuSet.Group,record.CpuSet.LogicalProcessorIndex,
                record.CpuSet.EfficiencyClass,record.CpuSet.AllFlags};
        }
        offset+=record.Size;
    }
    free(buffer);
    uint64_t selected=0;
    if(!valid || !war_cpu_preference_mask(rows,count,(uint64_t)allowed,&selected)){
        if(!state->error)state->error=ERROR_NOT_SUPPORTED;
        return true; /* Portable fallback retains the existing allowed set. */
    }
    if(!SetProcessAffinityMask(GetCurrentProcess(),(DWORD_PTR)selected)){
        state->error=GetLastError();return false;
    }
    state->original=allowed;state->selected=(DWORD_PTR)selected;state->applied=true;
    return true;
}
static bool war_cpu_preference_close(WarCpuPreference *state)
{
    if(!state)return false;
    if(state->applied && !SetProcessAffinityMask(GetCurrentProcess(),state->original)){
        state->error=GetLastError();return false;
    }
    *state=(WarCpuPreference){0};return true;
}
#endif
