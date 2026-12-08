#include "rig.h"

const RigKnobs shipped = {3.5f,35,2.7f,.72f,.22f,70};
static const float rad = .01745329252f;
static V3 add(V3 a,V3 b){return (V3){a.x+b.x,a.y+b.y,a.z+b.z};}
static V3 mul(V3 a,float s){return (V3){a.x*s,a.y*s,a.z*s};}
static float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static V3 cross(V3 a,V3 b){return (V3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static V3 unit(V3 a,V3 fallback){float n=dot(a,a);return n>1e-12f?mul(a,1/sqrtf(n)):fallback;}

// Z-up world, right-handed view, -Z forward. Translation is the last column.
void FUN_1411b4b70(float m[16], V3 eye,V3 target,V3 up){
    V3 f=unit(add(target,mul(eye,-1)),(V3){0,1,0});
    V3 r=cross(f,up);
    if(dot(r,r)<1e-12f) r=cross(f,fabsf(f.z)<.9f?(V3){0,0,1}:(V3){0,1,0});
    r=unit(r,(V3){1,0,0});
    V3 axes[]={r,cross(r,f),mul(f,-1)};
    for(int i=0;i<3;i++){
        V3 a=axes[i]; m[4*i]=a.x; m[4*i+1]=a.y; m[4*i+2]=a.z; m[4*i+3]=-dot(a,eye);
    }
    m[12]=m[13]=m[14]=0; m[15]=1;
}

Pose third_person(Frame in,const RigKnobs *k,Boom *s){
    V3 up={0,0,1}; in.facing.z=0;
    V3 f=unit(in.facing,(V3){0,1,0}), chest=add(in.feet,mul(up,in.height*k->chest));
    V3 offset=mul(add(add(mul(f,-k->behind),mul(cross(f,up),k->shoulder)),
                      mul(up,k->behind*tanf(k->elevation_deg*rad))),in.height);
    float full=sqrtf(dot(offset,offset));
    float hit=in.sweep?in.sweep(chest,add(chest,offset),.1f*in.height,in.world):1;
    float limit=full*fmaxf(0,fminf(1,hit));
    // Ease toward a padded stop, but never allow damping to carry the eye past contact.
    float goal=fmaxf(0,limit-(hit<1?.15f*in.height:0));
    if(!s->initialized){s->length=goal;s->initialized=true;}
    else {float rate=goal<s->length?18.f:4.f;
          s->length=fminf(limit,goal+(s->length-goal)*expf(-rate*fmaxf(0,in.dt)));}
    Pose p; p.eye=add(chest,mul(offset,full>0?s->length/full:0));
    p.target=add(chest,mul(f,in.height*k->ahead));
    FUN_1411b4b70(p.view,p.eye,p.target,up);return p;
}

void perspective(float p[16],float vfov,float aspect){
    float y=1/tanf(.5f*vfov*rad), n=.05f, f=1000;
    memset(p,0,64); p[0]=y/aspect;p[5]=y;p[10]=f/(n-f);p[11]=n*p[10];p[14]=-1;
}
