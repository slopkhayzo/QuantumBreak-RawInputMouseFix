#pragma once
/* Per-shot model. A new shot never reuses a previous firing direction. */
typedef struct {
    int opt,haveBase,pan,panCount,active,gun,step,samples,repeats,ready;
    int viewSteps,modified,steps,recentMouse,consumed,settling,lateStart;
    Tick freq,start,tapTime,pendingUntil;
    double baseX,baseZ,px,py,zoom,previousAim,orbitScale,firstDrop;
} Trial;
static double degPitch(const Affine*p){
    return atan2(p->a[2][1],hypot(p->a[2][0],p->a[2][2]))*57.29577951308232;
}
static double pitchC(const Pose*p){
    return atan2(p->forward.y,hypot(p->forward.x,p->forward.z))*57.29577951308232;
}
static double dist3(Vec a,Vec b){
    return sqrt(norm2((Vec){a.x-b.x,a.y-b.y,a.z-b.z}));
}
/* The mouse press and the timer reset can land on different frames.
   Outside aim, sample only for a pending aimed press or a confirmed shot.
   Unknown input (e.g. focus loss) always cancels. */
static int canTrack(const Trial*s,const World*e){
    return e->right==1 || (e->right==0 && (s->active || (s->pendingUntil && e->t<=s->pendingUntil)));
}
static int matched(const World*e){
    const Affine*p=&e->view.pose;
    /* Allow small per-render rotations above the simulation pose. Still
       require aligned position and consistent inverse/projection matrices. */
    return e->camMask==1 && e->view.consistent && e->mouseOK && e->fix && e->reader &&
        refGap(p->a[2],e->c[0].forward)<.018 && refGap(p->a[1],e->c[0].up)<.018 &&
        refGap(p->a[3],e->c[0].position)<.008;
}
static int abortShot(Trial*s,World*e,int reason){
    s->active=0;s->ready=0;s->recentMouse=0;e->state=-reason;
    s->tapTime=s->pendingUntil=0;s->consumed=1;
    e->calibrated=0;
    return 0;
}
/* Both observed patterns use a 14-tick secondary clock. The primary
   clock ends with actual camera motion after either 11 or 14 ticks. */
enum { PISTOL_STEPS=14, SHOTGUN_STEPS=11, SECONDARY_STEPS=14 };
static int recoveryLength(Timer w){
    if(fabs(w.b-SECONDARY_STEPS/30.)>=.0001)return 0;
    if(fabs(w.a-PISTOL_STEPS/30.)<.0001)return PISTOL_STEPS;
    if(fabs(w.a-SHOTGUN_STEPS/30.)<.0001)return SHOTGUN_STEPS;
    return 0;
}
/* The new pair must rise together. A refire can come from a matching
   step of the same profile, including the shotgun's secondary tail. */
static int resetLength(Timer old,Timer cur){
    int n=recoveryLength(cur);
    if(!n || cur.a-old.a<.03 || cur.b-old.b<.03)return 0;
    if(fabs(old.a)<.0001 && fabs(old.b)<.0001)return n;
    double left=round(old.b*30.);
    if(left<1 || left>=SECONDARY_STEPS || fabs(old.b-left/30.)>.0001 ||
       fabs(old.a-fmax(0.,left-(SECONDARY_STEPS-n))/30.)>.0001)return 0;
    return n;
}
static const double RAD=.017453292519943295;
static double unkick(double pitch,double coeff,double seconds){
    return pitch-asin(coeff*seconds*cos(pitch));
}
/* The player can aim through +/-60 degrees. Recoil can carry the
   forward direction above that limit. The position does not follow
   the excess rotation, and a refire starts from a capped elevation. */
static double aimLimit(double x){
    const double edge=60.*RAD;
    return fmin(edge,fmax(-edge,x));
}
/* Local right/up/forward displacement per radian, integrated from
   the horizon. Fit negative and positive pitch separately. Differencing
   the two endpoints also handles a step crossing zero or the upper stop.
   Only a displacement is used, never a fixed world position. */
static void orbit(double angle,double*p){
    double x=aimLimit(angle),q=x*x*.5,r=x*x*x/3.;
    if(x<0){
        p[0]=-.446*q-.384*r;
        p[1]=-1.719*x-1.654*q-.152*r;
        p[2]=3.160*q+1.447*r;
    }else{
        p[0]=-.663*q+.570*r;
        p[1]=-1.717*x+3.509*q-1.746*r;
        p[2]=1.700*q-.191*r;
    }
}
static void translation(int shotgun,double old,double target,double*out){
    double a[3],b[3];orbit(old,a);orbit(target,b);
    for(int i=0;i<3;i++)out[i]=b[i]-a[i];
    if(shotgun){
        /* The shotgun has its own measured near-level lateral and
           forward response. Taper to the shared orbit at steep angles. */
        double lo=aimLimit(old),hi=aimLimit(target),m=.5*(lo+hi);
        double weight=fmin(1.,fmax(0.,(25.*RAD-fabs(m))/(15.*RAD)));
        double d=sin(m)*(hi-lo);
        out[0]+=weight*(-d-out[0]);
        out[2]+=weight*(.8*d-out[2]);
    }
}
static int compareView(Trial*s,const World*prev,World*e,int nw,View*local){
    e->stage=-1;e->phase=-1;e->pan=s->pan;e->calibrated=0;
    if(e->view.valid){
        e->sentPitch=degPitch(&e->view.pose);e->sentY=e->view.pose.a[3][1];
    }
    if(!canTrack(s,e) || !matched(e))return abortShot(s,e,2);
    const Affine*p=&e->view.pose;
    const Pose*c=e->c;
    if(!s->haveBase){
        s->baseX=p->a[2][0];s->baseZ=p->a[2][2];s->haveBase=1;
    }
    if(!prev || prev->thread!=e->thread || e->priorP!=prev->priorP+1 ||
       e->t<=prev->t || !canTrack(s,prev) || !matched(prev))
        return abortShot(s,e,3);
    const double interval=(double)(e->t-prev->t)/s->freq;
    /* Permit a small hitch only on the first kick from a recent aimed
       press. A frame without a matching reset still fails below. */
    const int late=interval>.021;
    if(late && (interval>.025 || s->active || !s->pendingUntil || e->t>s->pendingUntil))
        return abortShot(s,e,3);
    const Pose*last=prev->c;
    /* The mouse-fix statistics can reset once a second. */
    uint64_t dx=e->mx>=prev->mx?e->mx-prev->mx:e->mx;
    uint64_t dy=e->my>=prev->my?e->my-prev->my:e->my;
    if(dx && dist3(last->forward,c->forward)>.0001)s->panCount++;
    if(s->panCount>=8 && fabs(s->baseZ*p->a[2][0]-s->baseX*p->a[2][2])>.10453)s->pan=1;
    e->pan=s->pan; /* informational after the 0.7.1 pan confirmation */
    if(dx || dy)s->recentMouse=3;
    else if(s->recentMouse)s->recentMouse--;
    /* The camera turns and slides by itself during zoom. When lowering
       the sights, the zoom field can lead the projection by one frame.
       Use the same bounded settling limits in both directions. */
    if(fabs(e->view.py/prev->view.py-1.)>.0005 ||
       (!e->right && fabs(e->view.zoom-prev->view.zoom)>.0005))s->settling=3;
    else if(s->settling)s->settling--;
    const int moving=s->recentMouse || s->settling;
    const double moveLimit=s->settling?.28+40.*interval:moving?.28:.135;
    /* Counts depend on DPI. Use measured angular travel as the main
       guard and keep a coarse limit for counter discontinuities. */
    if(dx>1024 || dy>1024)return abortShot(s,e,9);
    const double pitch=pitchC(c)*RAD;
    double h=hypot(c->forward.x,c->forward.z);
    /* At full up the observed post-kick horizontal length is 0.442.
       Keep a margin for shake, but reject near-vertical axes. */
    if(!(h>.40))return abortShot(s,e,14);
    const double fx=c->forward.x/h,fz=c->forward.z/h;
    double yawStep=atan2(fx*last->forward.z-fz*last->forward.x,
                         fx*last->forward.x+fz*last->forward.z);
    if(fabs(yawStep)>(moving?8.:2.6)*RAD)return abortShot(s,e,9);
    /* Aiming down sights eases the field of view in over about a second,
       and a shot may come before it settles. Each view is rebuilt from its
       own projection, so only a sudden change (a camera cut) ends a recovery. */
    if(s->active && (fabs(e->view.px/s->px-1.)>.25 || fabs(e->view.py/s->py-1.)>.25))
        return abortShot(s,e,6);
    if(s->active){s->px=e->view.px;s->py=e->view.py;s->zoom=e->view.zoom;}
    /* Only a fresh fire edge observed while aiming can arm a late kick.
       Firing before the sights are up delays the kick: 234 and 269 ms
       after the press and up to 83 ms after release were recorded. Limit
       it to 400 ms from the press and 150 ms from the last aimed sample.
       An unaimed click cancels the pending shot. */
    if(!e->right){
        if(e->left && !prev->left && !s->active)return abortShot(s,e,11);
        if(!s->active && prev->right && s->pendingUntil>prev->t+s->freq*3/20)
            s->pendingUntil=prev->t+s->freq*3/20;
    }else{
        if(!prev->right){s->tapTime=s->pendingUntil=0;s->consumed=1;}
        if(e->left && !prev->left){
            s->consumed=0;
            if(!s->active)s->pendingUntil=e->t+s->freq*2/5;
        }
        if(e->left && !s->consumed)s->tapTime=e->t;
    }
    /* A first shot after reload or during the aim-in can be delayed
       (135 ms after the last down sample was recorded).
       Keep the original 100 ms limit on overlapping recoveries. */
    if(s->tapTime && e->t-s->tapTime>s->freq*3/10)s->tapTime=0;
    int refire=0,handoff=0;
    {
        int candidate=-1,length=0;
        for(int k=0;k<nw;k++){
            if(!((prev->gunMask&e->gunMask)&(1u<<k)))continue;
            int n=resetLength(prev->w[k],e->w[k]);
            if(n){
                if(candidate!=-1)return abortShot(s,e,4);
                candidate=k;length=n;
            }
        }
        if(candidate<0 && !s->active){
            if(late)return abortShot(s,e,3);
            if(e->right && s->ready<12)s->ready++;
            return 0;
        }
        if(candidate>=0){
            /* Only a pending initial shot can cross release. Keep the
               stricter aimed samples for overlapping recoveries. */
            if(e->right && !prev->right)return abortShot(s,e,2);
            if(!e->right && (s->active || prev->w[candidate].b>.0001))
                return abortShot(s,e,2);
            e->startSteps=length;e->startGun=candidate;
            Tick down=e->left?e->t:prev->left?prev->t:s->tapTime;
            e->downAgeMs=down?1000.*(e->t-down)/s->freq:-1.;
            refire=prev->w[candidate].b>.0001;
            /* Compare the inverted, angle-dependent kick to the eligible
               pre-shot elevation. A refire can inherit residual recoil,
               but never aim above the player limit. */
            double rest=pitchC(last)*RAD,kick=pitch-rest;
            double estimated=unkick(pitch,length==SHOTGUN_STEPS?.40:.32,length/30.);
            double base=refire?aimLimit(rest):rest;
            e->startAim=estimated/RAD;e->kick=kick/RAD;
            e->aimError=(estimated-base)/RAD;
            if(s->active && (s->gun!=candidate || s->steps!=length || s->viewSteps<2))
                return abortShot(s,e,4);
            if(!down || (refire && e->t-down>s->freq/10))return abortShot(s,e,11);
            handoff=s->active && s->modified;
            if(fabs(estimated)>60.25*RAD || (!refire && fabs(rest)>60.25*RAD))
                return abortShot(s,e,13);
            if((!s->active && s->ready<4) ||
               fabs(estimated-base)>(dy?1.25:moving?.65:.12)*RAD ||
               kick<2.*RAD || kick>(dy?10.0:9.4)*RAD ||
               fabs((degPitch(p)-degPitch(&prev->view.pose))*RAD-kick)>.65*RAD)
                return abortShot(s,e,5);
            /* A compatible vertical displacement is independent evidence of
               an actual recoil event. Retain a margin for movement and aim. */
            double displacement[3];translation(length==SHOTGUN_STEPS,rest,pitch,displacement);
            /* Until the aim camera has moved in, the kick turns it on a longer
               radius. Accept the same direction at 0.6 to 1.8 times the modelled
               height and scale this shot's translation by the measured ratio. */
            double rise=c->position.y-last->position.y,scale=1.;
            e->heightError=rise-displacement[1];
            if(fabs(e->heightError)>.067){
                scale=fabs(displacement[1])>.05?rise/displacement[1]:0.;
                if(!(scale>.6 && scale<1.8))return abortShot(s,e,12);
            }
            if(dist3(c->position,last->position)>.42*fmax(1.,scale))
                return abortShot(s,e,12);
            s->orbitScale=scale;
            s->tapTime=s->pendingUntil=0;s->consumed=1;
            s->gun=candidate;s->steps=length;s->px=e->view.px;s->py=e->view.py;s->zoom=e->view.zoom;
            s->lateStart=late;s->firstDrop=1.;
            s->start=e->t;s->step=-1;s->active=1;s->previousAim=estimated;
            s->samples=s->repeats=s->ready=s->viewSteps=s->modified=0;
        }
    }
    if(!(e->gunMask&(1u<<s->gun)))return abortShot(s,e,4);
    const int length=s->steps,shotgun=(length==SHOTGUN_STEPS);
    Timer tm=e->w[s->gun];double raw=length-30.*tm.a;
    int k=(int)floor(raw+.5);
    double u=(e->t-s->start)*30./s->freq;
    /* A hitch at the kick can leave less than a full tick before the
       first timer drop. Ease in half the observed lead over the next
       tick (at most a quarter tick). Keep all timer checks below. */
    if(s->lateStart && s->step==0 && k==1 && u>=.5 && u<1.)s->firstDrop=u;
    if(s->firstDrop<1.)u+=.5*(1.-s->firstDrop)*fmin(1.,u-s->firstDrop);
    e->stage=k;e->phase=u;
    /* Validate both clocks on every sample, including the 0.1 s still
       remaining on the shotgun's secondary timer when the view settles. */
    if(fabs(tm.b-tm.a-(SECONDARY_STEPS-length)/30.)>.0001 ||
        fabs(raw-k)>.001 || k<0 || k>length ||
        k<s->step || k>s->step+1 || u<k-.50 || u>k+1.45 || (s->step<0 && k!=0))
        return abortShot(s,e,4);
    const double gain=shotgun?.40:.32;
    /* Recover the instantaneous un-kicked elevation, including this
       frame's mouse movement. Never blend a previous camera direction. */
    double aim=unkick(pitch,gain,(length-k)/30.);
    if(fabs(aim)>60.25*RAD)return abortShot(s,e,13);
    if(fabs(aim-s->previousAim)>(dy?2.5:moving?1.15:.12)*RAD ||
       (s->step>=0 && dist3(c->position,last->position)>moveLimit))
        return abortShot(s,e,9);
    s->previousAim=aim;
    if(k!=s->step){
        if(k>0){
            double fall=pitchC(last)-pitchC(c);
            double viewFall=degPitch(&prev->view.pose)-degPitch(p);
            if(s->repeats<2 || fabs(viewFall-fall)>.36)return abortShot(s,e,7);
            s->viewSteps++;
        }
        s->step=k;s->repeats=0;
    }
    s->repeats++;s->samples++;
    e->calibrated=1;
    if(k==length){
        if(s->viewSteps!=length || s->samples<(shotgun?24:30) || fabs(u-length)>.5)
            return abortShot(s,e,6);
        e->completed=s->modified?2:1;
        s->active=0;e->state=3;return 0;
    }
    e->state=s->opt?2:1;
    e->refire=refire;e->handoff=handoff;
    e->recentTap=e->startSteps && !e->left && !prev->left;
    if(!s->opt || u<=0)return 0;
    if(fabs(u-k)>1.25)return abortShot(s,e,8);
    if(u>length)u=length;
    double target=atan2(sin(aim)+gain*(length-u)/30.,cos(aim));
    double offset=(target-pitch)/RAD,delta[3];
    translation(shotgun,pitch,target,delta);
    for(int i=0;i<3;i++)delta[i]*=s->orbitScale;
    if(fabs(offset)>(shotgun?.98:.86) ||
       !adjust(local,offset,fx,fz,delta) ||
       gap(local->viewToWorld.a[3],p->a[3])>(shotgun?.033:.03)*fmax(1.,s->orbitScale) ||
       gap(local->viewToWorld.a[2],p->a[2])>(shotgun?.018:.016))return abortShot(s,e,8);
    e->sentPitch=degPitch(&local->viewToWorld);
    e->sentY=local->viewToWorld.a[3][1];
    e->sentX=local->viewToWorld.a[3][0];e->sentZ=local->viewToWorld.a[3][2];
    e->applied=1;s->modified++;
    return 1;
}
