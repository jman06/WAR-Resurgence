#include "owner_self_profile.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static bool local_directory(void)
{
    char path[MAX_PATH];DWORD n=GetCurrentDirectoryA(sizeof path,path);
    if(!n || n>=sizeof path || !isalpha((unsigned char)path[0]) || path[1]!=':' ||
       (path[2]!='\\' && path[2]!='/'))return false;
    char root[4]={path[0],':','\\',0};const UINT type=GetDriveTypeA(root);
    if(type!=DRIVE_FIXED && type!=DRIVE_REMOVABLE)return false;
    for(DWORD i=3;i<=n;++i) {
        if(path[i]==':')return false;
        if(path[i] && path[i]!='\\' && path[i]!='/')continue;
        const char saved=path[i];path[i]=0;
        const DWORD flags=GetFileAttributesA(path);path[i]=saved;
        if(flags==INVALID_FILE_ATTRIBUTES || !(flags&FILE_ATTRIBUTE_DIRECTORY) ||
           (flags&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    }
    return true;
}

static bool own_image(WarOwnerSelfProfile *p)
{
    const uint8_t *base=(const uint8_t*)GetModuleHandleW(NULL);
    if(!base)return false;
    /* This is the immutable,OS-loaded image of this process,not an imported PE. */
    const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)base;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<64 || dos->e_lfanew>1048576)return false;
    const IMAGE_NT_HEADERS64 *nt=(const IMAGE_NT_HEADERS64*)(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
       !nt->OptionalHeader.SizeOfImage || nt->OptionalHeader.SizeOfImage>128u*1024u*1024u)return false;
    p->image_base=(uint64_t)(uintptr_t)base;p->image_bytes=nt->OptionalHeader.SizeOfImage;
    return true;
}

static bool in_window(uint64_t value)
{
    return (value>=UINT64_C(24700000000) && value<UINT64_C(27625069767)) ||
           (value>=UINT64_C(78162170554) && value<UINT64_C(80395001805));
}

static DWORD WINAPI sample_owner(void *opaque)
{
    WarOwnerSelfProfile *p=opaque;
    while(!atomic_load_explicit(&p->stop,memory_order_acquire)) {
        Sleep(10); /* Requested interval only; actual QPC times are recorded. */
        if(atomic_load_explicit(&p->stop,memory_order_acquire))break;
        const uint64_t shadow=atomic_load_explicit(&p->shadow,memory_order_acquire);
        if(!in_window(shadow))continue;
        if(p->count==WAR_OWNER_SELF_SAMPLE_CAPACITY){p->overflow=true;break;}
        LARGE_INTEGER start,end;
        if(!QueryPerformanceCounter(&start) || start.QuadPart<0){p->failure=1;break;}
        const DWORD prior=SuspendThread(p->owner);
        if(prior==UINT32_MAX){p->failure=2;break;}
        /* Restore exactly our suspension. Never undo an external debugger's. */
        if(prior!=0) {
            (void)ResumeThread(p->owner);p->failure=3;break;
        }
        _Alignas(16) CONTEXT context;
        memset(&context,0,sizeof context);context.ContextFlags=CONTEXT_CONTROL;
        const BOOL valid=GetThreadContext(p->owner,&context);
        const DWORD resumed=ResumeThread(p->owner);
        if(resumed==UINT32_MAX){p->failure=4;break;}
        if(resumed!=1 || !valid){p->failure=5;break;}
        if(!QueryPerformanceCounter(&end) || end.QuadPart<start.QuadPart){p->failure=6;break;}
        const uint64_t elapsed=(uint64_t)(end.QuadPart-start.QuadPart);
        if(p->pause_ticks>UINT64_MAX-elapsed){p->failure=7;break;}
        p->pause_ticks+=elapsed;
        p->samples[p->count++]=(WarOwnerSelfSample){shadow,(uint64_t)end.QuadPart,
            (uint64_t)context.Rip,elapsed};
    }
    atomic_store_explicit(&p->done,true,memory_order_release);
    return 0;
}

bool war_owner_self_begin(WarOwnerSelfProfile *p)
{
    if(!p || p->started || p->thread || !local_directory())return false;
    FILE *output=fopen("owner-self-profile.tsv","wx");
    if(!output)return false; /* Existing evidence is never overwritten. */
    memset(p,0,sizeof *p);p->output=output;
    atomic_init(&p->stop,false);atomic_init(&p->done,false);atomic_init(&p->shadow,0);
    LARGE_INTEGER frequency;
    if(!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0 || !own_image(p))goto failed;
    p->frequency=(uint64_t)frequency.QuadPart;
    p->samples=calloc(WAR_OWNER_SELF_SAMPLE_CAPACITY,sizeof *p->samples);
    if(!p->samples)goto failed;
    const DWORD access=THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION;
    if(!DuplicateHandle(GetCurrentProcess(),GetCurrentThread(),GetCurrentProcess(),
        &p->owner,access,FALSE,0) || GetThreadId(p->owner)!=GetCurrentThreadId() ||
        GetProcessIdOfThread(p->owner)!=GetCurrentProcessId())goto failed;
    p->thread=CreateThread(NULL,0,sample_owner,p,0,NULL);
    if(!p->thread)goto failed;
    p->started=true;return true;
failed:
    if(p->owner){CloseHandle(p->owner);p->owner=NULL;}
    free(p->samples);p->samples=NULL;
    fclose(p->output);p->output=NULL;return false;
}

void war_owner_self_note(WarOwnerSelfProfile *p,uint64_t instructions)
{
    if(!p || !p->started)return;
    if(instructions!=UINT64_MAX && instructions<p->next_note)return;
    p->next_note=instructions>UINT64_MAX-UINT64_C(1000000)?UINT64_MAX:instructions+UINT64_C(1000000);
    atomic_store_explicit(&p->shadow,instructions,memory_order_release);
}

static void module_name(const WarOwnerSelfProfile *p,uint64_t rip,char name[65])
{
    if(rip>=p->image_base && rip-p->image_base<p->image_bytes) {
        strcpy(name,"war_startup.exe");return;
    }
    strcpy(name,"outside-image");MEMORY_BASIC_INFORMATION info;
    if(!VirtualQuery((const void*)(uintptr_t)rip,&info,sizeof info) || !info.AllocationBase)return;
    char path[MAX_PATH];DWORD n=GetModuleFileNameA((HMODULE)info.AllocationBase,path,sizeof path);
    if(!n || n>=sizeof path)return;
    const char *base=path;
    for(DWORD i=0;i<n;++i)if(path[i]=='\\' || path[i]=='/')base=path+i+1;
    size_t length=strlen(base);
    if(!length || length>64)return;
    for(size_t i=0;i<length;++i) {
        const unsigned char c=(unsigned char)base[i];
        name[i]=(char)(isalnum(c) || c=='.' || c=='_' || c=='-'?c:'_');
    }
    name[length]=0;
}

bool war_owner_self_end(WarOwnerSelfProfile *p)
{
    if(!p || !p->started)return false;
    atomic_store_explicit(&p->stop,true,memory_order_release);
    /* A failed join retains every allocation/handle the worker can still use. */
    if(WaitForSingleObject(p->thread,5000)!=WAIT_OBJECT_0 ||
       !atomic_load_explicit(&p->done,memory_order_acquire))return false;
    bool ok=fprintf(p->output,"OWNERSELF version=1 samples=%u failure=%u overflow=%u frequency=%llu image-base=%llx image-bytes=%llu pause-ticks=%llu\n",
        p->count,p->failure,p->overflow,(unsigned long long)p->frequency,
        (unsigned long long)p->image_base,(unsigned long long)p->image_bytes,
        (unsigned long long)p->pause_ticks)>0;
    for(unsigned i=0;i<p->count;++i) {
        const WarOwnerSelfSample *s=p->samples+i;char name[65];module_name(p,s->rip,name);
        const uint64_t rva=s->rip>=p->image_base && s->rip-p->image_base<p->image_bytes?s->rip-p->image_base:UINT64_MAX;
        if(fprintf(p->output,"%llu\t%llu\t%llx\t%llx\t%llu\t%s\n",
            (unsigned long long)s->instructions,(unsigned long long)s->tick,
            (unsigned long long)s->rip,(unsigned long long)rva,
            (unsigned long long)s->pause_ticks,name)<0)ok=false;
    }
    if(fclose(p->output))ok=false;
    p->output=NULL;
    if(!CloseHandle(p->thread))ok=false;
    p->thread=NULL;
    if(!CloseHandle(p->owner))ok=false;
    p->owner=NULL;
    free(p->samples);p->samples=NULL;p->started=false;
    return ok && !p->failure && !p->overflow;
}
