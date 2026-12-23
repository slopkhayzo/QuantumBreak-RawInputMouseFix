/* QBCamera 1.0.0. Game-specific Windows x64 ASI. */
/* Integrated with QBMouseFix. See THIRD-PARTY-NOTICES.txt for attribution. */
#include <windows.h>
#include <bcrypt.h>
#include <wchar.h>
#include "measure.h"
#include <stdlib.h>
#include <stdarg.h>
_Static_assert(sizeof(U)==8 && sizeof(Pose)==36 && sizeof(Vec)==12,"x64 required");
#define WORLD_RVA 0xa82f78u
#define PRESENT_RVA 0xa82fc0u
#define WORLD_SYM "?renderWorld@RendererInterfaceWrapper@rend@@QEAAXAEBVView@m@@AEAVSpaceInterfaceWrapper@2@1AEBV?$Vector3Template@M@4@@Z"
#define PRESENT_SYM "?present@RendererInterfaceWrapper@rend@@QEAAXPEAUHWND__@@PEBUtagRECT@@1@Z"
static const char exeHash[]="2e3baf80750f8462469fee270b6054496bda73de541bb19e72ad1ea26de4715b";
static const char renderHash[]="ecae3aa053ffe9ec37195198f0cc789c60fd8408a889c2593ea78fa0f74dd902";
static const char rlHash[]="59d6bee5a7b721763c2fbcda7e8d1a56001c312042e94018791bfabb685aae25";
static Trial trial;
static volatile LONG ownerThread,mixed,previewTone;
static int requestPreview,playMode;
enum { NONE, RECORD, TOGGLE };
/* Only the worker accesses files. A missing or read-only log directory
   must not disable normal play. Keep the session log small. */
static FILE* session;
static void note(FILE*f,const char*fmt,...){
    if(!f || (f==session && ftell(f)>=64000))return;
    va_list args;va_start(args,fmt);vfprintf(f,fmt,args);va_end(args);
    if(f==session)fflush(f);
}
static uint64_t playChanges,playShots,playHandoffs,playTaps;
static volatile LONG lostReferences,trackedGun;
static HMODULE self;
static int toggleKey=VK_F7,captureKey=VK_F6,logEnabled=1;
static DWORD pid;
static Byte scratch[CHUNK+0x58];
static Refs refs;
/* Normal play never allocates the 30-second diagnostic buffers. */
static World pair[2],*worlds=pair;
static Present *presents;
static int allocateCapture(void){
    World*w=calloc(LIMIT,sizeof *w);
    Present*p=calloc(LIMIT,sizeof *p);
    if(!w || !p){free(w);free(p);return 0;}
    worlds=w;presents=p;return 1;
}
static void releaseCapture(void){
    if(worlds!=pair){
        SecureZeroMemory(worlds,LIMIT*sizeof *worlds);
        SecureZeroMemory(presents,LIMIT*sizeof *presents);
        free(worlds);free(presents);worlds=pair;presents=NULL;
    }
}
static volatile LONG active,writers,nworld,npresent;
typedef void (*Draw)(void*,const void*,void*,void*,const void*);
typedef void (*Flip)(void*,HWND,const RECT*,const RECT*);
static Draw originalDraw;
static Flip originalFlip;
static Tick now(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart;}
static int focused(void){
    DWORD id=0;GetWindowThreadProcessId(GetForegroundWindow(),&id);return id==pid;
}
static int key(int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;}
/* 1 requests a capture. 2 toggles quiet play. Always consume edges
   when unfocused, so switching back cannot activate a held key. */
static int pressed(void){
    static int last6,last7;int focus=focused();
    int six=edge(&last6,captureKey && key(captureKey),focus);
    int seven=edge(&last7,toggleKey && key(toggleKey),focus);
    if(six){requestPreview=key(VK_SHIFT);return RECORD;}
    if(seven)return TOGGLE;
    return 0;
}
static int localRead(U a,void*out,size_t n){
    SIZE_T got=0;return a && ReadProcessMemory(GetCurrentProcess(),(void*)a,out,n,&got) && got==n;
}
static LONG atomicRead(volatile LONG*p){return InterlockedCompareExchange(p,0,0);}
static void onWorld(void*renderer,const void*view,void*a,void*b,const void*last){
    _Alignas(16) View copy={0};
    DWORD err=GetLastError();
    InterlockedIncrement(&writers);
    if(atomicRead(&active)){
        LONG id=(LONG)GetCurrentThreadId();
        LONG who=InterlockedCompareExchange(&ownerThread,id,0);
        if(who && who!=id)InterlockedExchange(&mixed,1);
        LONG i=InterlockedIncrement(&nworld)-1;
        if((playMode && !atomicRead(&mixed)) || (!playMode && (unsigned)i<LIMIT)){
            /* The owner uses two alternating records for quiet play.
               A take retains the full series. Never retain a view pointer. */
            unsigned slot=playMode?((unsigned)i&1u):(unsigned)i;
            World*e=worlds+slot;
            const World*prev=i?(playMode?worlds+(slot^1u):e-1):NULL;
            if(playMode)memset(e,0,sizeof *e);
            e->t=now();e->thread=GetCurrentThreadId();e->priorP=(uint32_t)atomicRead(&npresent);
            e->left=e->right=-1;
            if(focused()){e->left=key(VK_LBUTTON);e->right=key(VK_RBUTTON);}
            int fullRead=0;
            /* Aimed clicks may reach the game after the player lowers the sights. */
            if(!playMode || canTrack(&trial,e)){
                fullRead=localRead((U)view,&copy,VIEW_BYTES);
                if(fullRead)inspectView(&copy,&e->view);
                references(e,&refs,localRead);
                if(playMode){
                    if(!e->camMask || !e->gunMask ||
                       (e->mouseOK && e->fix && e->reader && e->view.consistent && !matched(e)))
                        InterlockedIncrement(&lostReferences);
                    else InterlockedExchange(&lostReferences,0);
                }
            }else if(atomicRead(&lostReferences))InterlockedExchange(&lostReferences,0);
            if(!atomicRead(&mixed)){
                int replace=compareView(&trial,prev,e,refs.nw,&copy);
                if(replace && fullRead && atomicRead(&active) && !atomicRead(&mixed)){
                    view=&copy;
                    if(playMode)playChanges++;
                }else {
                    e->applied=0;
                    if(e->view.valid){e->sentPitch=degPitch(&e->view.pose);e->sentY=e->view.pose.a[3][1];}
                }
                if(playMode && e->startSteps && e->calibrated)
                    InterlockedExchange(&trackedGun,e->startGun+1);
                if(playMode && e->handoff)playHandoffs++;
                if(playMode && e->recentTap)playTaps++;
                if(e->completed==2){
                    if(playMode)playShots++;
                    else InterlockedExchange(&previewTone,1);
                }
            }else e->state=-10;
            e->cost=now()-e->t;
        }
    }
    InterlockedDecrement(&writers);
    SetLastError(err);
    originalDraw(renderer,view,a,b,last);
}
static void onPresent(void*renderer,HWND win,const RECT*src,const RECT*dst){
    DWORD err=GetLastError();
    InterlockedIncrement(&writers);
    if(atomicRead(&active)){
        LONG i=InterlockedIncrement(&npresent)-1;
        if(!playMode && (unsigned)i<LIMIT){presents[i].t=now();presents[i].thread=GetCurrentThreadId();}
    }
    InterlockedDecrement(&writers);
    SetLastError(err);
    originalFlip(renderer,win,src,dst);
}
static int fingerprint(HMODULE m,DWORD timestamp,DWORD image,const char*expected){
    WCHAR path[2048];DWORD n=GetModuleFileNameW(m,path,2048);
    if(!n || n>=2048)return 0;
    Byte*base=(Byte*)m;
    IMAGE_NT_HEADERS*nt=(void*)(base+((IMAGE_DOS_HEADER*)base)->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp!=timestamp ||
       nt->OptionalHeader.SizeOfImage!=image)return 0;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(h==INVALID_HANDLE_VALUE)return 0;
    BCRYPT_ALG_HANDLE alg=NULL;BCRYPT_HASH_HANDLE hash=NULL;
    Byte digest[32];char hex[65];int ok=0;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0) ||
       BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0))goto done;
    for(;;){
        if(!ReadFile(h,scratch,CHUNK,&n,NULL))goto done;
        if(!n)break;
        if(BCryptHashData(hash,scratch,n,0))goto done;
    }
    if(BCryptFinishHash(hash,digest,sizeof digest,0))goto done;
    for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",digest[i]);
    ok=!strcmp(hex,expected);
done:
    if(hash)BCryptDestroyHash(hash);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    CloseHandle(h);SecureZeroMemory(scratch,sizeof scratch);return ok;
}
static int table(U base,U slot,U target){
    U got;return localRead(base+slot,&got,8)&&got==base+target;
}
static int validate(FILE*f){
    HMODULE main=GetModuleHandleW(NULL),renderer=GetModuleHandleW(L"renderer_x64_f.dll");
    U base=(U)main;
    if(!main || !fingerprint(main,0x5808b16e,0x1316000,exeHash)){
        note(f,"# unsupported executable or file unavailable\n");return 0;
    }
    if(!table(base,CAM_A,0x3abc20)||!table(base,CAM_B,0x3ae660)||
       !table(base,GUN_A,0x541690)||!table(base,GUN_B,0x543620)){
        note(f,"# reference class tables did not match\n");return 0;
    }
    if(!renderer){note(f,"# renderer module missing\n");return 0;}
    HMODULE rl=GetModuleHandleW(L"rl_x64_f.dll");
    if(!rl || !fingerprint(rl,0x5808afc3,0x3b1000,rlHash) ||
       !fingerprint(renderer,0x5808affa,0x768000,renderHash)){
        note(f,"# Unsupported renderer or rl file, stopped before attachment.\n");return 0;
    }
    Draw d=(Draw)(void*)GetProcAddress(renderer,WORLD_SYM);
    Flip p=(Flip)(void*)GetProcAddress(renderer,PRESENT_SYM);
#ifndef TEST
    if((U)d!=(U)renderer+0xdf290 || (U)p!=(U)renderer+0xdf130){
        note(f,"# Renderer entry changed, stopped.\n");return 0;
    }
#endif
    if(!d || !p || (originalDraw && originalDraw!=d) || (originalFlip && originalFlip!=p) ||
       !table(base,WORLD_RVA,(U)d-base)||!table(base,PRESENT_RVA,(U)p-base)){
        note(f,"# renderer export or import mismatch. No chaining.\n");return 0;
    }
    if(!originalDraw){originalDraw=d;originalFlip=p;}
    refs.base=base;
    note(f,"# executable=matched tables=matched exports=matched mouseCounters=internal\n");
    return 1;
}
static int cached(void){
    World e={0};e.left=-1;
    if(!refs.nc || !refs.nw)return 0;
    references(&e,&refs,localRead);
    for(int k=0;k<refs.nc;k++)if(!(e.camMask&(1u<<k)))return 0;
    for(int k=0;k<refs.nw;k++)if(!(e.gunMask&(1u<<k)))return 0;
    return 1;
}
/* After a supported shot, avoid a full scan just because an unrelated
   weapon object disappeared. Continue checking every candidate at draw. */
static int playReferencesValid(void){
    LONG index=atomicRead(&trackedGun);
    if(index<1 || index>refs.nw)return cached();
    World e={0};e.left=-1;
    references(&e,&refs,localRead);
    return e.camMask==1 && (e.gunMask&(1u<<(index-1)));
}
static int discover(FILE*f,Tick freq,int restart,int*action){
    if(restart && cached()){
        note(f,"# reused camera=%d weapon=%d\n",refs.nc,refs.nw);return 1;
    }
    refs.nc=refs.nw=0;
    MEMORY_BASIC_INFORMATION m;U total=0;Tick t=now(),poll=t;int failed=0,limited=0;
    for(U a=0;VirtualQuery((void*)a,&m,sizeof m);){
        U end=(U)m.BaseAddress+m.RegionSize;if(end<=a)break;
        if(m.Type==MEM_PRIVATE && m.State==MEM_COMMIT && m.Protect==PAGE_READWRITE){
            for(U v=(U)m.BaseAddress;v<end;v+=CHUNK){
                Tick current=now();
                if(current-t>15*freq){limited=1;goto finish;}
                if(current-poll>=freq/50){
                    poll=current;
                    if(action && (*action=pressed())!=NONE){limited=1;goto finish;}
                }
                size_t n=end-v<sizeof scratch?end-v:sizeof scratch;
                if(!localRead(v,scratch,n)){failed++;continue;}
                total+=n;scanBlock(&refs,v,scratch,n);
            }
        }
        a=end;
    }
finish:
    SecureZeroMemory(scratch,sizeof scratch);
    note(f,"# discoveryMiB=%.1f ms=%.1f failedChunks=%d limited=%d camera=%d weapon=%d\n",
            total/1048576.,1.e3*(now()-t)/freq,failed,limited,refs.nc,refs.nw);
    if(limited || refs.nc!=1 || !refs.nw){
        refs.nc=refs.nw=0;return 0;
    }
    return 1;
}
/* Two aligned data imports on one non-executable image page.
   Never replace a third-party target, including during rollback. */
static int exchange(void**where,void*from,void*to){
    return InterlockedCompareExchangePointer(where,to,from)==from;
}
static DWORD pendingProtection;
static int change(FILE*f,int install){
    void**d=(void**)(refs.base+WORLD_RVA),**p=(void**)(refs.base+PRESENT_RVA);
    MEMORY_BASIC_INFORMATION m;
    if(!VirtualQuery(d,&m,sizeof m) || m.AllocationBase!=(void*)refs.base ||
       m.State!=MEM_COMMIT || m.Type!=MEM_IMAGE || (U)(p+1)>(U)m.BaseAddress+m.RegionSize ||
       (m.Protect!=PAGE_READONLY && m.Protect!=PAGE_READWRITE && m.Protect!=PAGE_WRITECOPY)){
        note(f,"# incompatible import page\n");return 0;
    }
    DWORD prior=0,tmp=0;SIZE_T span=(U)(p+1)-(U)d;
    if(m.Protect==PAGE_READONLY){
        if(!VirtualProtect(d,span,PAGE_READWRITE,&prior)){
            note(f,"# data import write access failed error=%lu\n",GetLastError());return 0;
        }
        pendingProtection=prior;
    }
    int a,b;
    if(install){
        a=exchange(d,(void*)originalDraw,(void*)onWorld);
        b=a && exchange(p,(void*)originalFlip,(void*)onPresent);
        if(a && !b)exchange(d,(void*)onWorld,(void*)originalDraw);
    }else{
        b=exchange(p,(void*)onPresent,(void*)originalFlip);
        a=exchange(d,(void*)onWorld,(void*)originalDraw);
    }
    if(pendingProtection && VirtualProtect(d,span,pendingProtection,&tmp))pendingProtection=0;
    note(f,"# %s draw=%d present=%d protectionRestored=%d\n",
            install?"attach":"detach",a,b,!pendingProtection);
    return a && b && !pendingProtection;
}
static void drain(void){
    InterlockedExchange(&active,0);
    while(atomicRead(&writers))Sleep(1);
}
static int inPlace(void){
    return table(refs.base,WORLD_RVA,(U)onWorld-refs.base)||
           table(refs.base,PRESENT_RVA,(U)onPresent-refs.base)||pendingProtection;
}
/* A stats flush can reset worldUpdates, so compare for change. */
typedef struct {uint64_t last; int have,advances;} Startup;
static int gameplay(Startup*g){
    RecoilInput input;
    ReadRecoilInput(&input);
    if(!focused() || !input.enabled || !input.rawActive ||
       !GetModuleHandleW(L"renderer_x64_f.dll") || !GetModuleHandleW(L"rl_x64_f.dll")){
        g->have=g->advances=0;return 0;
    }
    uint64_t count=input.worldUpdates;
    if(g->have && count!=g->last){if(g->advances<2)g->advances++;}
    else g->advances=0;
    g->have=1;g->last=count;
    return g->advances>=2 || key(VK_RBUTTON);
}
enum Result { FINISHED, AGAIN, INCOMPATIBLE, UNSAFE };
/* Modes only change while callbacks are inactive and drained. */
static enum Result take(FILE*f,Tick freq,int reuse,int*action){
    *action=NONE;
    if(!validate(f))return INCOMPATIBLE;
    if(!discover(f,freq,reuse,action))return AGAIN;
    playTaps=playHandoffs=playShots=playChanges=0;
    InterlockedExchange(&lostReferences,0);
    InterlockedExchange(&trackedGun,0);
    memset(pair,0,sizeof pair);
    InterlockedExchange(&previewTone,0);
    InterlockedExchange(&ownerThread,0);InterlockedExchange(&mixed,0);
    trial=(Trial){.freq=freq,.opt=(playMode||requestPreview)&&refs.nc==1};
    if(!playMode){
        note(f,"# previewRequested=%d eligible=%d firstRecovery=%s mode=capture\n",
             requestPreview,trial.opt,trial.opt?"eligible":"unchanged");
        if(requestPreview && !trial.opt)return INCOMPATIBLE;
        if(!allocateCapture()){note(f,"# capture allocation failed\n");return AGAIN;}
    }
    InterlockedExchange(&nworld,0);InterlockedExchange(&npresent,0);
    if(!focused()){note(f,"# game lost focus before start\n");return AGAIN;}
    if(!change(f,1)){
        if(inPlace())change(f,0);
        return inPlace()?UNSAFE:INCOMPATIBLE;
    }
    note(f,playMode?"# ACTIVE - automatic recoil smoothing\n":"# recording\n");
    if(f)fflush(f);
    Tick start=now(),health=start;
    InterlockedExchange(&active,1);
    int stopped=0,invalid=0;
    if(!playMode)Beep(950,100);
    while(playMode || now()-start<30*freq){
        *action=pressed();
        if(*action)break;
        if(playMode){
            if(atomicRead(&mixed) || atomicRead(&lostReferences)>360){stopped=1;break;}
            /* Recheck off the render thread after level loads, including
               when the player is not aiming. Ignore a transient bad read. */
            if(now()-health>=freq){
                health=now();
                invalid=playReferencesValid()?0:invalid+1;
                if(invalid>=2){stopped=1;break;}
            }
        }else if(InterlockedExchange(&previewTone,0))Beep(1450,55);
        Sleep(8);
    }
    drain();
    int clean=change(f,0);
    if(!clean && inPlace())change(f,0);
    int n=atomicRead(&nworld),m=atomicRead(&npresent);
    if(playMode){
        note(f,"# status=%s restored=%d calls=%d adjusted=%llu completed=%llu handoffs=%llu recentTaps=%llu\n",
             stopped?"lost_context":"stopped",clean,n,(unsigned long long)playChanges,
             (unsigned long long)playShots,(unsigned long long)playHandoffs,(unsigned long long)playTaps);
        SecureZeroMemory(pair,sizeof pair);
    }else{
        note(f,"# status=%s restored=%d overflowWorld=%d overflowPresent=%d\n",
             *action?"partial_restart":"full",clean,n>LIMIT?n-LIMIT:0,m>LIMIT?m-LIMIT:0);
        dump(f,&refs,worlds,n>LIMIT?LIMIT:n,presents,m>LIMIT?LIMIT:m,start,freq);
    }
    if(!clean)return UNSAFE;
    if(!playMode && !n)return AGAIN;
    if(stopped){refs.nc=refs.nw=0;return AGAIN;}
    return FINISHED;
}
static FILE* captureLog(WCHAR*path,WCHAR*name,unsigned number){
    SYSTEMTIME st;GetLocalTime(&st);
    swprintf(name,90,L"QBCamera100_%04u%02u%02u_%02u%02u%02u_%03u_%lu_T%04u.log",
          st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,pid,number);
    FILE*f=_wfopen(path,L"wbx");
    if(f){
        setvbuf(f,NULL,_IOFBF,65536);
        note(f,"# QBCamera 1.0.0 take=%u\n",number);fflush(f);
    }
    return f;
}
static DWORD WINAPI worker(void*unused){
    (void)unused;
    if(GetModuleHandleW(L"QBCamera.asi"))return 0;
    WCHAR path[1024];DWORD n=GetModuleFileNameW(NULL,path,1024);
    if(!n||n>=1024||!wcsrchr(path,L'\\')||_wcsicmp(wcsrchr(path,L'\\')+1,L"QuantumBreak.exe"))return 0;
    HMODULE held;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)self,&held))return 0;
    n=GetModuleFileNameW(self,path,1024);
    if(!n||n>930||!wcsrchr(path,L'\\'))return 0;
    WCHAR*name=wcsrchr(path,L'\\')+1;pid=GetCurrentProcessId();
    LARGE_INTEGER freq;if(!QueryPerformanceFrequency(&freq))return 0;
    const Tick hz=freq.QuadPart;
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    wcscpy(name,L"QBCamera.log");
    session=logEnabled?_wfopen(path,L"wb"):NULL;
    note(session,"# QBCamera 1.0.0 - enabled, waiting for gameplay\n");
    Startup gate={0};
    int enabled=1,force=0,action=NONE,failures=0;
    unsigned takeNo=0;
    Tick next=0;
    for(;;){
        if(!action)action=pressed();
        if(action==TOGGLE){
            action=NONE;enabled=!enabled;force=enabled;failures=0;
            refs.nc=refs.nw=0;next=0;
            if(!enabled){
                note(session,"# OFF - toggle to enable\n");
                continue;
            }
        }
        if(action==RECORD){
            action=NONE;playMode=0;
            FILE*f=captureLog(path,name,++takeNo);
            if(!f){
                note(session,"# Cannot create diagnostic file\n");Beep(300,650);
                force=enabled;continue;
            }
            enum Result result=take(f,hz,1,&action);
            releaseCapture();
            int ok=!ferror(f);if(fclose(f))ok=0;
            if(result==UNSAFE)break;
            if(!action){
                if(!ok || result!=FINISHED)Beep(300,650);
                else{Beep(700,100);Beep(700,100);}
            }
            /* Toggling from a capture explicitly requests normal play.
               A timeout returns to the user's previous ON/OFF preference. */
            if(action==TOGGLE){action=NONE;enabled=1;}
            force=enabled;next=0;failures=0;continue;
        }
        if(!enabled || (!force && now()<next)){Sleep(15);continue;}
        if(!force){
            int ready=gameplay(&gate);
            if(!ready){next=now()+hz/8;Sleep(15);continue;}
        }
        playMode=1;force=0;
        Tick before=now();
        enum Result result=take(session,hz,1,&action);
        if(result==UNSAFE)break;
        if(action)continue;
        if(result==INCOMPATIBLE){
            enabled=0;
            note(session,"# OFF - check compatibility, toggle to retry\n");
            continue;
        }
        /* Retry stale references only during gameplay. Back off on
           consecutive failures. Never scan repeatedly on healthy views. */
        if(now()-before>30*hz)failures=0;
        int seconds=failures==0?2:failures==1?8:failures==2?30:60;
        if(failures<3)failures++;
        next=now()+hz*seconds;gate.have=0;
        note(session,"# Waiting %d s before checking gameplay again\n",seconds);
    }
    note(session,"# STOP - could not confirm clean detach, exit game\n");
    if(session)fclose(session);
    return 0;
}
int StartRecoil(void* module, int toggle, int capture, int logging){
    self=(HMODULE)module;
    toggleKey=toggle;
    captureKey=capture;
    logEnabled=logging;
    HANDLE th=CreateThread(NULL,0,worker,NULL,0,NULL);
    if(!th)return 0;
    CloseHandle(th);
    return 1;
}
