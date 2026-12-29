#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "war_nvram.h"
#include "war_local_file.h"
#include <string.h>
static bool safe_path(const char *path,char out[MAX_PATH])
{
    if(!path || !*path)return false;
    DWORD count=GetFullPathNameA(path,MAX_PATH,out,NULL);
    if(!count || count>=MAX_PATH || out[1]!=':' || out[2]!='\\')return false;
    char root[4]={out[0],':','\\',0};UINT drive=GetDriveTypeA(root);
    if(drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE)return false;
    /* No UNC, alternate streams or reparse directories. The selected local
       settings directory must remain under the owner's control. */
    for(unsigned i=2;i<count;++i) {
        if(out[i]==':')return false;
        if(out[i]=='\\' && i>2) {
            out[i]=0;DWORD a=GetFileAttributesA(out);out[i]='\\';
            if(a==INVALID_FILE_ATTRIBUTES || !(a&FILE_ATTRIBUTE_DIRECTORY) || (a&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        }
    }
    DWORD a=GetFileAttributesA(out);
    return a==INVALID_FILE_ATTRIBUTES?GetLastError()==ERROR_FILE_NOT_FOUND:
        !(a&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY));
}
bool war_local_read(const char *path,void *out,size_t capacity,size_t *bytes)
{
    char full[MAX_PATH];if(!out || !bytes || !capacity || capacity>WAR_NVRAM_BYTES || !safe_path(path,full))return false;
    HANDLE f=CreateFileA(full,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(f==INVALID_HANDLE_VALUE) {
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return false;
        *bytes=0;return true;
    }
    BY_HANDLE_FILE_INFORMATION info;LARGE_INTEGER size;DWORD read=0;uint8_t data[WAR_NVRAM_BYTES];
    bool ok=GetFileInformationByHandle(f,&info) && !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) &&
        GetFileSizeEx(f,&size) && size.QuadPart>0 && size.QuadPart<=(LONGLONG)capacity &&
        ReadFile(f,data,(DWORD)size.QuadPart,&read,NULL) && read==(DWORD)size.QuadPart;
    CloseHandle(f);if(ok) { memcpy(out,data,read);*bytes=read; }return ok;
}
bool war_local_write(const char *path,const void *data,size_t bytes)
{
    char full[MAX_PATH],temporary[MAX_PATH];if(!data || !bytes || bytes>WAR_NVRAM_BYTES || !safe_path(path,full))return false;
    size_t n=strlen(full);if(n+5>=sizeof temporary)return false;
    memcpy(temporary,full,n);memcpy(temporary+n,".tmp",5);
    HANDLE f=CreateFileA(temporary,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(f==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;
    bool ok=WriteFile(f,data,(DWORD)bytes,&written,NULL) && written==bytes && FlushFileBuffers(f);
    CloseHandle(f);
    char checked[MAX_PATH];
    if(ok && safe_path(full,checked))ok=MoveFileExA(temporary,checked,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    else ok=false;
    if(!ok)DeleteFileA(temporary);
    return ok;
}
bool war_nvram_load(const char *path,uint8_t timekeeper[0x8000])
{
    if(!timekeeper)return false;
    uint8_t data[WAR_NVRAM_BYTES];size_t bytes=0;
    if(!war_local_read(path,data,sizeof data,&bytes) || (bytes && bytes!=sizeof data))return false;
    if(bytes)memcpy(timekeeper,data,bytes);
    return true;
}
bool war_nvram_save(const char *path,const uint8_t timekeeper[0x8000])
{ return war_local_write(path,timekeeper,WAR_NVRAM_BYTES); }
