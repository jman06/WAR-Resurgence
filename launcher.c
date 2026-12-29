/* Media-free Windows x64 entry point. No translated game code or media. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { CAP=32768 };
static wchar_t command[CAP];
static size_t used;
static int append(wchar_t c) {
    if(used>=CAP-1)return 0;
    command[used++]=c;command[used]=0;return 1;
}
/* Microsoft argv quoting: every argument is literal, including spaces,
   quotes and trailing backslashes. No cmd.exe or PowerShell is involved. */
static int quote(const wchar_t *text) {
    if(!append(L'"'))return 0;
    while(*text) {
        size_t slashes=0;
        while(*text==L'\\'){slashes++;text++;}
        if(*text==L'"' || !*text) {
            for(size_t i=0;i<slashes*2;i++)if(!append(L'\\'))return 0;
            if(*text==L'"' && !append(L'\\'))return 0;
        } else for(size_t i=0;i<slashes;i++)if(!append(L'\\'))return 0;
        if(*text && !append(*text++))return 0;
    }
    return append(L'"') && append(L' ');
}
static int ordinary(const wchar_t *path) {
    if(!path || wcslen(path)>900 || wcslen(path)<4 || path[1]!=L':' ||
       (path[2]!=L'\\' && path[2]!=L'/'))return 0;
    wchar_t root[]={path[0],L':',L'\\',0};
    UINT type=GetDriveTypeW(root);if(type!=DRIVE_FIXED && type!=DRIVE_REMOVABLE)return 0;
    wchar_t copy[1024];size_t length=wcslen(path);memcpy(copy,path,(length+1)*sizeof(*copy));
    size_t part=3;
    for(size_t i=3;i<=length;i++) {
        if(copy[i]==L':')return 0;
        if(copy[i]!=L'\\' && copy[i]!=L'/' && copy[i]!=0)continue;
        if(i==part || (i-part==1 && copy[part]==L'.') ||
           (i-part==2 && copy[part]==L'.' && copy[part+1]==L'.'))return 0;
        if(i<length) {
            wchar_t delimiter=copy[i];copy[i]=0;DWORD parent=GetFileAttributesW(copy);copy[i]=delimiter;
            if(parent==INVALID_FILE_ATTRIBUTES || !(parent&FILE_ATTRIBUTE_DIRECTORY) ||
               (parent&FILE_ATTRIBUTE_REPARSE_POINT))return 0;
        }
        part=i+1;
    }
    DWORD a=GetFileAttributesW(path);
    return a!=INVALID_FILE_ATTRIBUTES && !(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
static int choose_python(wchar_t *path) {
    /* Prefer the interpreter shipped beside this launcher, even in a venv.
       Never search PATH or the current working directory for an interpreter. */
    DWORD size=GetModuleFileNameW(NULL,path,1024);
    if(!size || size>=1024)return 0;
    wchar_t *tail=wcsrchr(path,L'\\');
    if(!tail || (tail-path)+40>=1024)return 0;
    wcscpy(tail,L"\\runtime");
    if(GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES) {
        wcscat(path,L"\\python\\python.exe");
        if(ordinary(path))return 1;
        MessageBoxW(NULL,L"Extract the entire Windows ZIP to a local folder. The bundled Python runtime is missing or inaccessible.",
                    L"WAR Resurgence",MB_ICONERROR);
        return 0;
    }
    DWORD n=GetEnvironmentVariableW(L"VIRTUAL_ENV",path,1024);
    if(n && n<980) {
        wcscat(path,L"\\Scripts\\python.exe");
        if(ordinary(path))return 1;
    }
    const HKEY stores[]={HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE};
    for(int i=0;i<2;i++) {
        DWORD bytes=1024*sizeof(wchar_t);
        if(RegGetValueW(stores[i],L"Software\\Python\\PythonCore\\3.13\\InstallPath",
              L"ExecutablePath",RRF_RT_REG_SZ,NULL,path,&bytes)==ERROR_SUCCESS && ordinary(path))return 1;
    }
    path[0]=0;
    OPENFILENAMEW ofn={0};
    ofn.lStructSize=sizeof(ofn);ofn.lpstrFile=path;ofn.nMaxFile=1024;
    ofn.lpstrTitle=L"WAR Resurgence | Select the Python 3.13 interpreter for setup";
    ofn.lpstrFilter=L"Python interpreter (python.exe)\0python.exe\0\0";
    ofn.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) && ordinary(path);
}
int wmain(int argc,wchar_t **argv) {
    wchar_t selected[1024]={0};
    const wchar_t *python=NULL;
    if(argc==1) {
        if(!choose_python(selected))return 2;
        python=selected;
    } else if(argc>=3 && !wcscmp(argv[1],L"--python") && ordinary(argv[2])) {
        python=argv[2];
    } else {
        fputs("Use WAR-PC.exe [--python <local python.exe> [gui | check | play] [--data <private folder>]].\n",stderr);
        return 2;
    }
    wchar_t script[1024];DWORD n=GetModuleFileNameW(NULL,script,1024);
    if(!n || n>=1024)return 2;
    wchar_t *end=wcsrchr(script,L'\\');if(!end)return 2;
    size_t prefix=(size_t)(end-script)+1;
    const wchar_t suffix[]=L"war_pc.py";
    if(prefix+sizeof(suffix)/sizeof(*suffix)>1024)return 2;
    memcpy(script+prefix,suffix,sizeof(suffix));
    if(!ordinary(script) || !quote(python) || !quote(L"-I") || !quote(L"-B") || !quote(script))return 2;
    for(int i=3;i<argc;i++)if(!quote(argv[i]))return 2;
    STARTUPINFOW si={0};PROCESS_INFORMATION pi={0};si.cb=sizeof(si);
    if(!CreateProcessW(python,command,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)) {
        if(argc<4)MessageBoxW(NULL,L"Could not run Python. Select a local Python 3.13 installation.",
                             L"WAR Resurgence",MB_ICONERROR);
        fputs("Could not start the selected local Python interpreter.\n",stderr);return 2;
    }
    DWORD code=2;
    if(WaitForSingleObject(pi.hProcess,INFINITE)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    if(code && (argc<4 || !wcscmp(argv[3],L"gui")))
        MessageBoxW(NULL,L"The launcher could not open. Use Python 3.13 with Tk support and keep the full release folder together.",
                    L"WAR Resurgence",MB_ICONERROR);
    if(code)fputs("WAR-PC stopped. Use the Python entry point to see the preparation or session message.\n",stderr);
    return (int)code;
}
