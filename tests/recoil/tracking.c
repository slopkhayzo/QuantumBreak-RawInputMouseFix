/* Synthetic tracking test. Generate an independent moving aim vector, add
   the stepped kick directly to Y, then check the continuous expected aim. */
#include "measure.h"
#include "fixture.h"
static Pose synthetic(double pitch,double yaw,double amount){
    double x=cos(pitch)*sin(yaw),y=sin(pitch)+amount,z=cos(pitch)*cos(yaw);
    double n=sqrt(x*x+y*y+z*z);
    double h=hypot(x,z)/n,sy=y/n;
    return (Pose){{-sy*sin(yaw),h,-sy*cos(yaw)},{x/n,sy,z/n},
        {481+sin(yaw),57-1.5*sy,644+cos(yaw)}};
}
/* A rough, independently tabulated height curve sampled from the sweep.
   Use linear interpolation rather than the production orbit function. */
static float coarseHeight(double degrees){
    const double y[]={57.912,57.865,57.773,57.642,57.465,57.237,56.961,
                      56.708,56.554,56.456,56.420,56.411,56.418};
    double v=fmax(0.,fmin(12.,(degrees+60.)/10.));
    int i=(int)fmin(v,11.);
    return y[i]+(y[i+1]-y[i])*(v-i);
}
static void run(int ticks,int fps,int direction,int fast,int elevation,double*err){
    Trial t={.opt=1,.freq=10000000};
    double coeff=ticks==11?.4:.32;
    World prev={0};
    int changed=0;
    for(int i=-15;i<=fps;i++){
        double time=(double)i/fps;
        double yaw=-1.52+direction*(fast?i*4.5*RAD:time*.56);
        double aim=.007+direction*(fast?.16*sin(time*10.):.055*sin(time*6.));
        if(elevation<=60){
            /* Hold at the selected angle or sweep through it and the stops. */
            aim=fmax(-60.,fmin(60.,elevation+direction*70.*time))*RAD;
            yaw=-2.49+direction*.42*time;
        }
        int k=i<0?ticks:(int)floor(i*30./fps);
        double a=fmax(0,ticks-k)/30.,b=i<0?0:fmax(0,14-k)/30.;
        World e={.thread=1,.t=1000000+llround((time+1)*t.freq),.priorP=i+15,
            .camMask=1,.gunMask=1,.reader=1,.fix=1,.mouseOK=1,.right=1,.left=(i==0),
            .mx=(fast?160:8)*(i+15),.my=(fast?32:4)*(i+15)};
        e.w[0]=(Timer){a,b};e.c[0]=synthetic(aim,yaw,coeff*a);
        if(elevation<=60){
            e.c[0].position.y=coarseHeight(pitchC(e.c));
            if(!direction)e.mx=e.my=0;
        }
        View in=buildPose(e.c[0]),tmp=in;
        inspectView(&tmp,&e.view);
        int applied=compareView(&t,prev.t?&prev:NULL,&e,1,&tmp);
        if(i>0 && k<ticks){
            assert(applied);changed++;
            verifyLocal(&tmp,&in);
            if(elevation==60 && !direction)
                assert(gap(tmp.viewToWorld.a[3],in.viewToWorld.a[3])<1e-9);
            const Pose expected=synthetic(aim,yaw,coeff*(ticks/30.-time));
            const double delta=fabs(e.sentPitch-pitchC(&expected));
            if(delta>*err)*err=delta;
            assert(delta<.00002);
            assert(fabs(remainder(atan2(tmp.viewToWorld.a[2][0],tmp.viewToWorld.a[2][2])-yaw,360.*RAD))<1.e-6);
        } else assert(!applied);
        if(i>0 && k==ticks){
            assert(e.completed==2 && changed==i-1);return;
        }
        prev=e;
    }
    assert(0);
}
int main(void){
    int rates[]={90,120,144,165,190,200,240};double err=0;
    for(int fast=0;fast<2;fast++)for(int j=0;j<7;j++)for(int direction=-1;direction<=1;direction+=2){
        run(11,rates[j],direction,fast,100,&err);run(14,rates[j],direction,fast,100,&err);
    }
    printf("56 synthetic moving aim trials at 90 to 240 Hz through 4.5 deg/view, largest expected pitch error %.8f deg. Yaw preserved.\n",err);
    err=0.;
    int count=0;
    for(int el=-60;el<=60;el+=5)for(int j=0;j<7;j++)for(int dir=-1;dir<=1;dir++){
        run(11,rates[j],dir,0,el,&err);run(14,rates[j],dir,0,el,&err);
        count+=2;
    }
    printf("%d full-range synthetic trials, both profiles, -60 to +60 in 5 degree increments, 90 to 240 Hz, holding and sweeping. Max pitch error %.8f deg. No invented translation at full up.\n",count,err);
    return 0;
}
