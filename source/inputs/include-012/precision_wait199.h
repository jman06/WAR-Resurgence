/* Per-process deadline waiting; no global timer-resolution or power change. */
#ifndef WAR_PRECISION_WAIT199_H
#define WAR_PRECISION_WAIT199_H
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct { HANDLE timer;bool tried,available,failed;uint64_t timeouts;DWORD last_wait,last_error; } WarPrecisionWait;
static bool war_precision_deadline(uint64_t epoch,uint64_t instructions,
    uint64_t frequency,uint64_t *deadline)
{
    if(!deadline || !frequency || frequency>UINT64_C(1000000000000))return false;
    const uint64_t seconds=instructions/UINT64_C(250000000);
    const uint64_t remainder=instructions%UINT64_C(250000000);
    if(seconds>UINT64_MAX/frequency || remainder>UINT64_MAX/frequency)return false;
    const uint64_t whole=seconds*frequency,part=remainder*frequency/UINT64_C(250000000);
    if(part>UINT64_MAX-whole || epoch>UINT64_MAX-whole-part)return false;
    *deadline=epoch+whole+part;return true;
}


static bool war_precision_delay(uint64_t ticks,uint64_t frequency,int64_t *due)
{
    if(!due || !ticks || !frequency || frequency>UINT64_C(1000000000000))return false;
    uint64_t units;
    /* Clamp a single wait to 2 ms so the owner can pump input/close messages.
       With frequency <= 10^12, the smaller-branch product and rounding term cannot overflow. */
    if(ticks>frequency/500u)units=20000u;
    else units=(ticks*UINT64_C(10000000)+frequency-1u)/frequency;
    if(!units)units=1;
    if(units>20000u)return false;
    *due=-(int64_t)units;return true;
}
static bool war_precision_open(WarPrecisionWait *wait)
{
    if(!wait || wait->failed)return false;
    if(wait->tried)return true;
    wait->tried=true;
    /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is supported by current Windows.
       An unavailable feature retains the caller's existing Sleep(1) path. */
    wait->timer=CreateWaitableTimerExW(NULL,NULL,0x00000002u,TIMER_MODIFY_STATE|SYNCHRONIZE);
    wait->available=wait->timer!=NULL;
    if(!wait->available)wait->last_error=GetLastError();
    return true;
}
static bool war_precision_step(WarPrecisionWait *wait,uint64_t ticks,uint64_t frequency)
{
    int64_t relative;
    if(!war_precision_delay(ticks,frequency,&relative) || !war_precision_open(wait))return false;
    if(!wait->available){Sleep(1);return true;}
    LARGE_INTEGER due;due.QuadPart=relative;
    if(!SetWaitableTimer(wait->timer,&due,0,NULL,NULL,FALSE)) {
        wait->last_error=GetLastError();wait->failed=true;return false;
    }
    wait->last_wait=WaitForSingleObject(wait->timer,16);
    if(wait->last_wait==WAIT_OBJECT_0)return true;
    if(wait->last_wait==WAIT_TIMEOUT) {
        /* A bounded wait slice is not a completion fence. The caller checks
           the real QPC deadline again; cancel our own timer before retrying. */
        if(wait->timeouts==UINT64_MAX || !CancelWaitableTimer(wait->timer)) {
            wait->last_error=GetLastError();wait->failed=true;return false;
        }
        ++wait->timeouts;return true;
    }
    wait->last_error=wait->last_wait==WAIT_FAILED?GetLastError():ERROR_INVALID_FUNCTION;
    wait->failed=true;return false;
}
static bool war_precision_close(WarPrecisionWait *wait)
{
    if(!wait)return false;
    if(wait->timer) {
        if(!CancelWaitableTimer(wait->timer) || !CloseHandle(wait->timer)) { wait->failed=true;return false; }
    }
    *wait=(WarPrecisionWait){0};return true;
}
#endif
