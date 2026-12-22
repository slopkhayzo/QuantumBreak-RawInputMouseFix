#pragma once
#include <assert.h>
static View buildPose(Pose a){
    View t={0};t.zoom=.35f;
    t.projection=(Matrix){{{1.125,0,0,0},{0,2,0,0},{0,0,1.0001,1},{0,0,-.1,0}}};
    t.invProjection=(Matrix){{{1./1.125,0,0,0},{0,.5,0,0},{0,0,0,-10},{0,0,1,10.001}}};
    Vec f=a.forward,u=a.up,p=a.position;
    Affine c={{{u.y*f.z-u.z*f.y,u.z*f.x-u.x*f.z,u.x*f.y-u.y*f.x},
               {u.x,u.y,u.z},{f.x,f.y,f.z},{p.x,p.y,p.z}}};
    t.viewToWorld=c;
    for(int i=0;i<3;i++){
        for(int j=0;j<3;j++)t.worldToView.a[i][j]=c.a[j][i];
        t.worldToView.a[3][i]=-dp(c.a[i],c.a[3]);
    }
    Matrix w=full(&t.worldToView),b=full(&c);
    t.worldToClip=product(&w,&t.projection);t.clipToWorld=product(&t.invProjection,&b);
    return t;
}
static void verifyLocal(const View*sent,const View*original){
    Sample s={0};inspectView(sent,&s);assert(s.consistent);
    Matrix m=product(&sent->worldToClip,&sent->clipToWorld);
    assert(matrixError(&m,NULL)<1.e-6);
    assert(!memcmp(&sent->projection,&original->projection,2*sizeof(Matrix)));
    assert(!memcmp(&sent->opaque,&original->opaque,16));
    assert(sent->zoom==original->zoom);
}
