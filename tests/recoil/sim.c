#define TEST
#include "mock.h"
#include "fixture.h"
#include "under_test.h"
#ifdef SIM_SHOTGUN
#define TICKS 11
#define GAIN .40f
#define EXPECTED_COPIES 45
#else
#define TICKS 14
#define GAIN .32f
#define EXPECTED_COPIES 58
#endif
static View synthetic;
static int substitutes;
static Vec argument={450,50,640};
static int ax,bx;
static void draw(void*r,const void*v,void*a,void*b,const void*z){
    assert(r==heap && a==&ax && b==&bx && z==&argument);draws++;
    if(v!=&synthetic){
        assert(playMode || opened==2);
        assert(((U)v&15)==0);
        verifyLocal(v,&synthetic);substitutes++;
    }
}
static void flip(void*r,HWND h,const RECT*s,const RECT*d){
    assert(r==heap && h==game && s==&ax && d==&bx);flips++;
}
static void* GetProcAddress(HMODULE m,const char*name){
    assert(m==game);
    if(!strcmp(name,WORLD_SYM))return draw;
    assert(!strcmp(name,PRESENT_SYM));return flip;
}
static void put(Byte*p,U x){memcpy(p,&x,8);}
static void num(Byte*p,float x){memcpy(p,&x,4);}
static Byte*cam=heap+CHUNK-8;
static Byte*weapon=heap+16;
static void setup(void){
    put(game+WORLD_RVA,(U)draw);put(game+PRESENT_RVA,(U)flip);
    put(game+CAM_A,(U)game+0x3abc20);put(game+CAM_B,(U)game+0x3ae660);
    put(game+GUN_A,(U)game+0x541690);put(game+GUN_B,(U)game+0x543620);
    put(cam,(U)game+CAM_A);put(cam+80,(U)game+CAM_B);
    put(weapon,(U)game+GUN_A);put(weapon+8,(U)game+GUN_B);
    put(heap+320,(U)game+CAM_A);    /* deliberate near misses */
    put(heap+560,(U)game+GUN_A);
    mockInput.enabled=mockInput.rawActive=1;
}
static Pose makePose(float pitch,float yaw){
    float c=cosf(pitch),s=sinf(pitch),x=sinf(yaw),z=cosf(yaw);
    return (Pose){{-s*x,c,-s*z},{c*x,s,c*z},{450+x,50-1.5f*s,640+z}};
}
static void Sleep(int n){
    clockMs+=n;
    if(clockMs>(scenario?21000:344000))longjmp(stop,1);
    foreground=clockMs>=750;
    if(clockMs>=2000)mockInput.worldUpdates=(U)clockMs/8;
    if(clockMs<2000)assert(!active && !loads);
    if(scenario==1){
        if(between(5700,9000))put(cam,0);
        if(clockMs>=9000){
            cam=heap+1024;put(cam,(U)game+CAM_A);put(cam+80,(U)game+CAM_B);
        }
        if(between(8600,8800))assert(!active);
        if(between(15000,16000))assert(active && refs.cam[0]==(U)cam);
    }
    if(scenario==3){assert(!active && !loads);return;}
    if(!scenario && (between(8600,9800)||between(119500,120900)))assert(!active);
    if(!scenario && between(2900,7500))assert(active && playMode && !quietTones && !starts);
    if(!active)return;
    assert(prioritySet && protection==PAGE_READONLY);
    assert(playMode?(worlds==pair && !presents):(worlds!=pair && presents));
    heldRMB=1;
    int i=nworld;double ms=i*8.;
    if(playMode && i>=25000)ms-=25000*8.;
    int moving=ms>40 && ms<800;
    float yaw=.6f+(moving?.3f*sinf((ms-40)*.00413367454):0);
    double age=ms-(ms>=3200?3200:1200);
    double base=0;
#ifdef SIM_BURST
    if(opened==2 || playMode){
        if(ms<1200)age=ms-960;
        else if(ms<2600)base=atan(GAIN*(TICKS-6)/30.);
    }
#endif
    /* In the release tests, the first kick is at 1200 ms. The second
       has the same timers but no aim and must never be smoothed. */
    int lowering=scenario==4 && ms>=1408;
    if(scenario==4){
        heldRMB=ms<1304;                 /* Release during recovery. */
        if(lowering)base=.16*RAD;
    }
    if(scenario==5)heldRMB=ms<1176;     /* Release before the kick. */
    if(scenario==6)heldRMB=ms<1136;     /* Expired press. */
    if(scenario==7){
        heldRMB=ms<1216;
        if(ms==1200)clockMs+=14;        /* 22 ms gap on the kick only. */
        if(ms>=1200)age+=16;            /* First drop arrives early. */
    }
    float remainingSecond=age>=0?fmax(0,14-floor(age*.03))/30.:0;
    float remain=age>=0?fmax(0,TICKS-floor(age*.03))/30.:0;
    float smooth=age>=0?fmax(0,TICKS-age*.03)/30.:0;
    mockLeft=age>=-40 && age<100;
    if(scenario==5 && ms<2000)mockLeft=ms>=1136 && ms<1192;
    if(scenario==6 && ms<2000)mockLeft=ms>=1104 && ms<1176;
#ifdef SIM_BURST
    /* Last observed down 80 ms before each kick, including the refire. */
    if(opened==2 || playMode)
        mockLeft=(ms>=820 && ms<=880) || (ms>=1060 && ms<=1120) || (ms>=3060 && ms<=3120);
#endif
    if(playMode)yaw=.55f+.0002f*i;
    Pose c=makePose(atan2(sin(base)+GAIN*remain,cos(base)),yaw);
    memcpy(cam+0x2c,&c,sizeof c);num(weapon+0x24,remain);num(weapon+0x34,remainingSecond);
    Pose v=makePose(atan2(sin(base)+GAIN*(!playMode && (opened==3 || opened==4)?smooth:remain),cos(base)),yaw);
    if(!playMode && opened==1)v=makePose(0,.6f);
    synthetic=buildPose(v);
    /* The camera starts moving one frame before the projection changes.
       With no mouse input, only the zoom field signals this transition. */
    if(lowering)synthetic.zoom=.7f;
    View before=synthetic;
    mockInput.latches=(U)i%125;
    mockInput.rawX=playMode?(U)i*3:(moving?(U)i%125:0);
    if(scenario==4)mockInput.rawX=0;
    ((Draw)word(game+WORLD_RVA))(heap,&synthetic,&ax,&bx,&argument);
    assert(!memcmp(&before,&synthetic,sizeof before));
    ((Flip)word(game+PRESENT_RVA))(heap,game,&ax,&bx);
}
int main(int argc,char**argv){
    scenario=argc>1?atoi(argv[1]):0;
    setup();
    standalone=1;assert(worker(NULL)==0 && !loads && !active);standalone=0;
    Startup gate={0};
    mockInput.enabled=0;assert(!gameplay(&gate));
    mockInput.enabled=1;mockInput.rawActive=0;assert(!gameplay(&gate));
    mockInput.rawActive=1;
    assert(!edge(&hold,1,0)&&!edge(&hold,1,1)&&!edge(&hold,0,1)&&edge(&hold,1,1)&&!edge(&hold,1,1));
    FILE*f=tmpfile();assert(f);
    configured=0;assert(!validate(f));configured=1;
    assert(validate(f));
    assert(discover(f,1000,0,NULL) && refs.nc==1 && refs.nw==1);
    assert(refs.cam[0]==(U)cam && refs.gun[0]==(U)weapon);
    allowRead=0;World bad={0};references(&bad,&refs,localRead);assert(!localRead((U)&synthetic,&synthetic,VIEW_BYTES));
    assert(!bad.view.valid&&bad.mouseOK && bad.fix && bad.reader&&!bad.camMask&&!bad.gunMask);allowRead=1;
    put(game+PRESENT_RVA,(U)&ax);assert(!validate(f));
    assert(!change(f,1)&&word(game+WORLD_RVA)==(U)draw&&word(game+PRESENT_RVA)==(U)&ax&&protection==PAGE_READONLY);
    setup();failRestore=1;
    assert(!change(f,1)&&inPlace());assert(change(f,0)&&!inPlace()&&protection==PAGE_READONLY);
    assert(change(f,1));
    put(game+PRESENT_RVA,(U)&bx);assert(!change(f,0)&&word(game+PRESENT_RVA)==(U)&bx);
    setup();
    assert(change(f,1));nworld=npresent=LIMIT;active=1;
    onWorld(heap,&synthetic,&ax,&bx,&argument);onPresent(heap,game,&ax,&bx);
    drain();assert(nworld==LIMIT+1&&npresent==LIMIT+1&&change(f,0));
    assert(!inPlace());fclose(f);
    loads=0;
    if(scenario==3)configured=0;
    if(!setjmp(stop))worker(NULL);
    if(session){fclose(session);session=NULL;}
    assert(!active&&!writers&&!inPlace()&&worlds==pair&&!presents);
    assert(sessions==1 && prioritySet && protection==PAGE_READONLY && draws==flips);
    if(scenario==1){
        assert(loads>=2 && loads<=4 && substitutes>2*EXPECTED_COPIES && !errors);
        printf("Recovered automatically after old player camera vanished and a replacement appeared.\n");
        return 0;
    }
    if(scenario==2){
        assert(loads==1 && substitutes==2*EXPECTED_COPIES && !opened && !errors);
        printf("Automatic play without write access passed.\n");return 0;
    }
    if(scenario==3){
        assert(!loads&&!substitutes&&!opened&&!errors);
        printf("Unsupported module stayed inactive.\n");return 0;
    }
    if(scenario>=4 && scenario<=7){
        int expected=scenario==6?0:1;
        assert(loads==1 && !opened && !errors && !trial.active);
        assert(playShots==(uint64_t)expected);
        assert(substitutes==expected*(EXPECTED_COPIES-(scenario==7?2:0)));
        printf("Aim release scenario %d passed.\n",scenario);
        return 0;
    }
    assert(opened==5&&starts==5&&tones==2&&quietTones==0&&ends==6&&!errors);
    assert(draws>39000 && loads==4);
    printf("%d/14 timers, silent auto-start after gameplay, suspended and resumed mode, quiet play past 24576 calls, F6 restart and silent F7 verified.\n",TICKS);
#ifdef SIM_BURST
    assert(substitutes==15*EXPECTED_COPIES+8*29);
    printf("Eight overlapping recoveries across play and capture. No extra tones.\n");
#else
    assert(substitutes==15*EXPECTED_COPIES);
#endif
    printf("Verified %d temporary views and unmodified caller storage over %d call pairs.\n",substitutes,draws);
}
