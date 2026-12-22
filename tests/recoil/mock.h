/* Minimal platform shim to exercise the worker on Linux. No Windows execution. */
#include <assert.h>
#include <stdlib.h>
#include <setjmp.h>
#include <wchar.h>
#include "measure.h"
typedef int LONG;
typedef unsigned long DWORD;
typedef void *HMODULE,*HWND;
typedef int RECT;
typedef struct {long long QuadPart;} LARGE_INTEGER;
typedef wchar_t WCHAR;
typedef size_t SIZE_T;
typedef struct {void *BaseAddress,*AllocationBase;size_t RegionSize;int Type,State;DWORD Protect;} MEMORY_BASIC_INFORMATION;
typedef struct {unsigned wYear,wMonth,wDay,wHour,wMinute,wSecond,wMilliseconds;} SYSTEMTIME;
static Byte game[0xb50000] __attribute__((aligned(16)));
static Byte heap[CHUNK+256] __attribute__((aligned(16)));
static RecoilInput mockInput;
static int standalone;
void ReadRecoilInput(RecoilInput* input){*input=mockInput;}
static Tick clockMs;
static int starts,ends,quietTones,tones,opened,draws,flips,errors,hold,failRestore;
static int configured=1,allowRead=1,foreground=1;
static int sessions,loads,scenario,heldRMB,prioritySet;
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define GetCurrentThread() 1
#define SetThreadPriority(a,b) ((void)(prioritySet=((a)==1 && (b)==-1)))
static DWORD protection=1;
static jmp_buf stop;
#define InterlockedCompareExchange(p,a,b) __sync_val_compare_and_swap(p,b,a)
#define InterlockedCompareExchangePointer InterlockedCompareExchange
#define InterlockedExchange(p,a) __sync_lock_test_and_set(p,a)
#define InterlockedIncrement(p) __sync_add_and_fetch(p,1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p,1)
#define QueryPerformanceFrequency(f) ((f)->QuadPart=1000,1)
#define QueryPerformanceCounter(t) ((t)->QuadPart=clockMs)
#define GetCurrentThreadId() 2396
#define GetWindowThreadProcessId(h,p) (*(p)=foreground?35:0)
#define GetCurrentProcessId() 35ul
#define GetModuleFileNameW(a,b,c) (wcscpy(b,L"X:\\QuantumBreak.exe"),20)
#define GetModuleHandleExW(a,b,c) (*(c)=game,1)
static void* GetModuleHandleW(const wchar_t*name){return name && name[0]=='Q' && !standalone?NULL:game;}
static void* GetProcAddress(HMODULE mod,const char*name);
#define GetLocalTime(st) memset(st,0,sizeof *(st))
#define _wcsicmp wcscmp
#define GetLastError() 88ul
#define SetLastError(x) ((void)(x))
#define MEM_PRIVATE 1
#define MEM_COMMIT 2
#define MEM_IMAGE 3
#define PAGE_READONLY 1
#define PAGE_READWRITE 2
#define PAGE_WRITECOPY 4
#define WINAPI
#define VK_F6 117
#define VK_F7 118
#define VK_SHIFT 16
static int mockLeft;
#define VK_LBUTTON 1
#define VK_RBUTTON 2
#define SecureZeroMemory(p,n) memset(p,0,n)
static int between(int first,int last){return clockMs>=first && clockMs<last;}
static int GetAsyncKeyState(int key){
    if(key==VK_RBUTTON)return heldRMB?0x8000:0;
    if(key==VK_LBUTTON)return mockLeft?0x8000:0;
    if(scenario)return key==VK_F7 && between(19000,19500)?0x8000:0;
    if(key==VK_F7)return (between(500,950)||between(8000,8500)||between(10000,10500)||
        between(87000,87500)||between(121000,121500)||between(337000,337500)||
        between(343000,343500))?0x8000:0;
    if(key==VK_SHIFT)return clockMs<30000?0x8000:0;
    if(key==VK_F6)return (between(15000,15500)||between(19000,19500)||between(51000,51500)||
        between(89000,89500)||between(335000,335500))?0x8000:0;
    return 0;
}
static void Beep(int hz,int ms){
    if(hz==650||hz==1050)quietTones++;else if(hz==300)errors++;else if(hz==950)starts++;else if(hz==1450)tones++;else ends++;
    clockMs+=ms;
}
static int VirtualQuery(const void*a,MEMORY_BASIC_INFORMATION*m,size_t size){
    assert(size==sizeof(*m));
    if(!a){loads++;*m=(MEMORY_BASIC_INFORMATION){heap,heap,sizeof(heap),MEM_PRIVATE,MEM_COMMIT,PAGE_READWRITE};return 1;}
    if(a==(heap+sizeof heap))return 0;
    *m=(MEMORY_BASIC_INFORMATION){game,game,sizeof game,MEM_IMAGE,MEM_COMMIT,protection};return 1;
}
static int VirtualProtect(void*a,SIZE_T n,DWORD value,DWORD*prior){
    assert(a==game+0xa82f78 && n==80);
    if(value==PAGE_READONLY&&failRestore){failRestore--;return 0;}
    *prior=protection;protection=value;return 1;
}
static int copyFake(const void*a,void*b,size_t n,size_t*got){
    if(!allowRead)return 0;
    memcpy(b,a,n);*got=n;return 1;
}
#define ReadProcessMemory(h,a,b,n,got) copyFake(a,b,n,got)
static FILE*_wfopen(WCHAR*path,WCHAR*mode){
    char file[180];(void)mode;wcstombs(file,wcsrchr(path,L'\\')+1,sizeof file);
    if(!wcscmp(mode,L"wb")){
        assert(++sessions==1 && !strcmp(file,"QBCamera.log"));
        if(scenario==2)return NULL;
        return fopen(file,"wb");
    }
    assert(!wcscmp(mode,L"wbx") && ++opened<=5);return fopen(file,"wbx");
}
static void Sleep(int n);
