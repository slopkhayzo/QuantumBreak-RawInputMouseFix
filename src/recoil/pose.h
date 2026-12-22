#pragma once
/* QBCamera 0.8.3, renderWorld view. Row vectors and a homogeneous bottom row.
   Only the fields consumed by the verified renderer copy are read. */
#include <stddef.h>
typedef struct {double a[4][3];} Affine;
typedef struct {double a[4][4];} Matrix;
typedef struct {
    Byte opaque[16];
    Affine worldToView,viewToWorld;
    Matrix projection,invProjection,worldToClip,clipToWorld;
    float zoom;
    Byte tail[12];
} View;
enum {VIEW_BYTES=0x2d4};
_Static_assert(offsetof(View,worldToView)==0x10 && offsetof(View,viewToWorld)==0x70 &&
               offsetof(View,projection)==0xd0 && offsetof(View,invProjection)==0x150 &&
               offsetof(View,worldToClip)==0x1d0 && offsetof(View,clipToWorld)==0x250 &&
               offsetof(View,zoom)==0x2d0 && sizeof(View)==0x2e0,"View structure");
typedef struct {
    Affine pose;
    double viewErr,projectionErr,clipErr,orthoErr,px,py,zoom;
    int read,valid,consistent;
} Sample;
static Matrix full(const Affine *x){
    Matrix m={0};
    for(int i=0;i<4;i++)for(int j=0;j<3;j++)m.a[i][j]=x->a[i][j];
    m.a[3][3]=1;return m;
}
static Matrix product(const Matrix*a,const Matrix*b){
    Matrix m={0};
    for(int i=0;i<4;i++)for(int j=0;j<4;j++)for(int k=0;k<4;k++)
        m.a[i][j]+=a->a[i][k]*b->a[k][j];
    return m;
}
static double matrixError(const Matrix*a,const Matrix*b){
    double e=0;
    for(int i=0;i<4;i++)for(int j=0;j<4;j++){
        double d=fabs(a->a[i][j]-(b?b->a[i][j]:(double)(i==j)));
        if(!isfinite(d))return 1.e30;
        if(d>e)e=d;
    }
    return e;
}
static double dp(const double*a,const double*b){
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
static double gap(const double*a,const double*b){
    double x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return sqrt(x*x+y*y+z*z);
}
static double refGap(const double*a,Vec b){
    const double v[]={b.x,b.y,b.z};return gap(a,v);
}
static double orthogonality(const Affine*m){
    double e=0;
    for(int i=0;i<3;i++)for(int j=i;j<3;j++){
        double d=fabs(dp(m->a[i],m->a[j])-(double)(i==j));
        if(!isfinite(d))return 1.e30;
        if(d>e)e=d;
    }
    return e;
}
static void inspectView(const View*v,Sample*s){
    s->read=1;
    const Affine*c=&v->viewToWorld;
    s->orthoErr=orthogonality(c);
    if(!(s->orthoErr<.01 && dp(c->a[3],c->a[3])<1.e12))return;
    s->pose=*c;s->valid=1;
    s->px=v->projection.a[0][0];s->py=v->projection.a[1][1];s->zoom=v->zoom;
    Matrix w=full(&v->worldToView),x=full(c),a=product(&x,&w);
    s->viewErr=matrixError(&a,NULL);
    a=product(&v->projection,&v->invProjection);s->projectionErr=matrixError(&a,NULL);
    a=product(&w,&v->projection);s->clipErr=matrixError(&a,&v->worldToClip);
    a=product(&v->invProjection,&x);
    double d=matrixError(&a,&v->clipToWorld);if(d>s->clipErr)s->clipErr=d;
    s->consistent=s->orthoErr<2.e-5 && s->viewErr<.002 && s->projectionErr<.0001 &&
        s->clipErr<.025 && s->px>.02 && s->px<100 && s->py>.02 && s->py<100 &&
        fabs(v->projection.a[2][3]-1)<.00001 && fabs(v->projection.a[3][3])<.00001 &&
        s->zoom>0 && s->zoom<100;
}
/* Build a matching renderer argument in local storage. The original is const.
   The homogeneous rotation is re-orthogonalized before inversion. */
static int normalize3(double*v){
    double n=sqrt(dp(v,v));if(!(n>.98 && n<1.02))return 0;
    for(int j=0;j<3;j++)v[j]/=n;
    return 1;
}
/* Add only the missing part of a simulation step to this live view.
   Positive pitch is a rotation around the view's horizontal right axis.
   World-space translation follows the current simulation yaw. */
static int adjust(View*v,double pitchDeg,double fx,double fz,const double*delta){
    Affine*c=&v->viewToWorld;
    double h=hypot(c->a[2][0],c->a[2][2]);
    if(!(h>.38))return 0;
    const double r[3]={c->a[2][2]/h,0,-c->a[2][0]/h};
    double angle=pitchDeg*.017453292519943295,co=cos(angle),si=sin(angle);
    for(int i=0;i<3;i++){
        double *b=c->a[i],k=(1.-co)*dp(b,r);
        double cross[3]={b[1]*r[2],b[2]*r[0]-b[0]*r[2],-b[1]*r[0]};
        for(int j=0;j<3;j++)b[j]=co*b[j]+si*cross[j]+k*r[j];
    }
    c->a[3][0]+=fz*delta[0]+fx*delta[2];
    c->a[3][1]+=delta[1];
    c->a[3][2]+=-fx*delta[0]+fz*delta[2];
    for(int i=2;i>=0;i--){
        for(int k=i+1;k<3;k++){
            double d=dp(c->a[i],c->a[k]);
            for(int j=0;j<3;j++)c->a[i][j]-=d*c->a[k][j];
        }
        if(!normalize3(c->a[i]))return 0;
    }
    Affine*w=&v->worldToView;
    for(int i=0;i<3;i++){
        for(int j=0;j<3;j++)w->a[j][i]=c->a[i][j];
        w->a[3][i]=-dp(c->a[3],c->a[i]);
    }
    Matrix m=full(w),n=full(c);
    v->worldToClip=product(&m,&v->projection);
    v->clipToWorld=product(&v->invProjection,&n);
    Sample s={0};inspectView(v,&s);return s.consistent;
}
