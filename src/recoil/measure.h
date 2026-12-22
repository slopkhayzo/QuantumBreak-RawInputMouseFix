/* QBCamera 0.8.3. Capture structures and log output. */
#pragma once
#include "bridge.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
typedef uintptr_t U;
typedef unsigned char Byte;
typedef int64_t Tick;
typedef struct {float x,y,z;} Vec;
typedef struct {Vec up,forward,position;} Pose;
typedef struct {float a,b;} Timer;
enum { MAXC=8, MAXW=32, LIMIT=24576, CHUNK=1048576 };
#define CAM_A 0xb1d420u
#define CAM_B 0xb1d430u
#define GUN_A 0xb4af20u
#define GUN_B 0xb4af58u
typedef struct {
    U base,cam[MAXC],gun[MAXW];
    int nc,nw;
} Refs;
#include "pose.h"
typedef struct {
    Tick t,cost;
    uint32_t thread,priorP,camMask,gunMask;
    int left,right,mouseOK,fix,reader;
    uint64_t latch,mx,my;
    Pose c[MAXC];
    Timer w[MAXW];
    Sample view;
    int state,stage,applied,pan,calibrated,completed,startSteps,startGun,refire,handoff,recentTap;
    double phase,sentPitch,sentY,downAgeMs;
    double startAim,kick,aimError,heightError,sentX,sentZ;
} World;
typedef struct {Tick t; uint32_t thread;} Present;
static U word(const Byte*p){U v;memcpy(&v,p,sizeof v);return v;}
static float number(const Byte*p){float v;memcpy(&v,p,4);return v;}
static int edge(int *last,int down,int focus){
    int hit=down && !*last && focus; *last=down;return hit;
}
static int paired(const Byte*p,int gun,U base){
    return gun?(word(p)==base+GUN_A && word(p+8)==base+GUN_B)
              :(word(p)==base+CAM_A && word(p+0x50)==base+CAM_B);
}
/* The read can overlap the next chunk, the range of starts never does. */
static void scanBlock(Refs*r,U start,const Byte*p,size_t len){
    for(size_t i=0;i+16<=len && i<CHUNK;i+=8){
        U x=word(p+i)-r->base;
        if(x==CAM_A && i+0x58<=len && r->nc<MAXC && paired(p+i,0,r->base))
            r->cam[r->nc++]=start+i;
        if(x==GUN_A && r->nw<MAXW && paired(p+i,1,r->base))
            r->gun[r->nw++]=start+i;
    }
}
static double norm2(Vec a){return (double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z;}
static double dot(Vec a,Vec b){return (double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z;}
static int unit(Vec a){double s=norm2(a);return s>0.975 && s<1.025;}
static int position(Vec a){return norm2(a)<1.e12;}
static int poseOK(Pose p){
    return unit(p.forward) && unit(p.up) && fabs(dot(p.up,p.forward))<.025 && position(p.position);
}
typedef int (*Reader)(U,void*,size_t);
static void references(World*e,const Refs*r,Reader read){
    Byte buf[0x58];
    for(int i=0;i<r->nc;i++){
        if(!read(r->cam[i],buf,sizeof buf)||!paired(buf,0,r->base)) continue;
        Pose p;memcpy(&p,buf+0x2c,sizeof p);
        if(poseOK(p)){ e->c[i]=p;e->camMask|=1u<<i; }
    }
    for(int i=0;i<r->nw;i++){
        if(!read(r->gun[i],buf,0x38)||!paired(buf,1,r->base)) continue;
        Timer t={number(buf+0x24),number(buf+0x34)};
        if(fabs(t.a)<1.e4 && fabs(t.b)<1.e4){
            e->w[i]=t; e->gunMask|=1u<<i;
        }
    }
    if(e->left>=0){
        RecoilInput input;
        ReadRecoilInput(&input);
        e->fix=input.enabled;
        e->reader=input.rawActive;
        e->latch=input.latches;
        e->mx=input.rawX;
        e->my=input.rawY;
        e->mouseOK=1;
    }
}
#include "compare.h"
static void printVec(FILE*f,Vec v){fprintf(f,",%.9g,%.9g,%.9g",v.x,v.y,v.z);}
static void printD(FILE*f,const double*v){fprintf(f,",%.15g,%.15g,%.15g",v[0],v[1],v[2]);}
static void dump(FILE*f,const Refs*r,const World*w,int nw,const Present*p,int np,Tick start,Tick freq){
    fputs("# V0 camera=0 offset=0xa0 strideBytes=8 sign=+1 typed=double viewToWorldForward\n"
          "# X0 camera=0 offset=0xb8 strideBytes=8 sign=+1 typed=double viewToWorldPosition\n",f);
    fputs("# R,index,ms,thread,priorPresentCount,probeUs,viewBytes,left,right,fix,reader,latches,absX,absY,camMaskHex,weaponMaskHex\n"
          "# C,index,id,ux,uy,uz,fx,fy,fz,x,y,z\n# W,index,id,t24,t34 (first and changes)\n"
          "# V,index,rank,fx,fy,fz\n# X,index,rank,x,y,z\n# D,index,valid,inverseOK,orthoError,viewError,projectionError,clipError,px,py,zoom,rx,ry,rz,ux,uy,uz\n"
          "# B,index,panPassed,profileMatched,status,step,phase,applied,sentPitchDegrees,sentY,sentX,sentZ\n"
          "# P,index,ms,thread (wrapper entry)\n",f);
    int verified=0,valid=0,applied=0,pan=0,cal=0,previews=0,refires=0,handoffs=0,taps=0;
    unsigned wc=0,cc=0,vc=0,mc=0,changes=0;
    for(int i=0;i<nw;i++){
        const World*e=w+i;
        cc+=!!e->camMask;wc+=!!e->gunMask;vc+=e->view.read;mc+=!!e->mouseOK;
        fprintf(f,"R,%d,%.5f,%u,%u,%.2f,%d,%d,%d,",i,1.e3*(e->t-start)/freq,e->thread,e->priorP,
                1.e6*e->cost/freq,e->view.read*VIEW_BYTES,e->left,e->right);
        if(e->mouseOK)fprintf(f,"%d,%d,%llu,%llu,%llu",e->fix,e->reader,(unsigned long long)e->latch,
                             (unsigned long long)e->mx,(unsigned long long)e->my);
        else fputs("-1,-1,-1,-1,-1",f);
        fprintf(f,",%x,%x\n",e->camMask,e->gunMask);
        for(int j=0;j<r->nc;j++)if(e->camMask&(1u<<j)){
            fprintf(f,"C,%d,%d",i,j);printVec(f,e->c[j].up);printVec(f,e->c[j].forward);printVec(f,e->c[j].position);fputc('\n',f);
        }
        for(int j=0;j<r->nw;j++)if(e->gunMask&(1u<<j)){
            if(i && (w[i-1].gunMask&(1u<<j))){
                if(!memcmp(&e->w[j],&w[i-1].w[j],sizeof(Timer)))continue;
                changes++;
            }
            fprintf(f,"W,%d,%d,%.9g,%.9g\n",i,j,e->w[j].a,e->w[j].b);
        }
        const Sample*s=&e->view;
        if(s->valid){
            fprintf(f,"V,%d,0",i);printD(f,s->pose.a[2]);fputc('\n',f);
            fprintf(f,"X,%d,0",i);printD(f,s->pose.a[3]);fputc('\n',f);
        }
        fprintf(f,"D,%d,%d,%d,%.5g,%.5g,%.5g,%.5g,%.10g,%.10g,%.9g",
                i,s->valid,s->consistent,s->orthoErr,s->viewErr,s->projectionErr,s->clipErr,s->px,s->py,s->zoom);
        printD(f,s->pose.a[0]);printD(f,s->pose.a[1]);fputc('\n',f);
        fprintf(f,"B,%d,%d,%d,%d,%d,%.6f,%d,%.10f,%.12g,%.12g,%.12g\n",i,e->pan,e->calibrated,
                e->state,e->stage,e->phase,e->applied,e->sentPitch,e->sentY,
                e->applied?e->sentX:s->pose.a[3][0],e->applied?e->sentZ:s->pose.a[3][2]);
        if(e->startSteps){
            fprintf(f,"# recoveryStart=%d ms=%.3f weaponSlot=%d cameraTicks=%d secondaryTicks=%d status=%d refire=%d handoff=%d recentTap=%d downAgeMs=%.3f aimDeg=%.4f kickDeg=%.4f aimErrorDeg=%.4f heightError=%.6f\n",
                i,1.e3*(e->t-start)/freq,e->startGun,e->startSteps,SECONDARY_STEPS,e->state,e->refire,e->handoff,e->recentTap,e->downAgeMs,
                e->startAim,e->kick,e->aimError,e->heightError);
            refires+=e->refire;handoffs+=e->handoff;taps+=e->recentTap;
        }
        if(e->completed){
            fprintf(f,"# recoveryEnd=%d ms=%.3f outcome=%s\n",i,1.e3*(e->t-start)/freq,
                e->completed==2?"preview":"baseline");
            previews+=e->completed==2;
        }
        verified+=s->consistent;valid+=s->valid;applied+=e->applied;pan|=e->pan;cal|=e->calibrated;
    }
    fprintf(f,"# viewValid=%d matricesOK=%d pan=%d profileMatched=%d previewCalls=%d completedPreviews=%d refires=%d handoffs=%d recentTaps=%d\n",valid,verified,pan,cal,applied,previews,refires,handoffs,taps);
    for(int i=0;i<np;i++)fprintf(f,"P,%d,%.5f,%u\n",i,1.e3*(p[i].t-start)/freq,p[i].thread);
    fprintf(f,"# complete world=%d present=%d viewReads=%u cameraReads=%u weaponReads=%u timerChanges=%u mouseReads=%u directions=%d positions=%d\n",
            nw,np,vc,cc,wc,changes,mc,!!valid,!!valid);
}
