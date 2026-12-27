#include "Precipitation.h"
#include <cassert>
#include <iostream>
using namespace physics_pro;

static bool near(double a,double b,double tolerance=1e-6) {return std::abs(a-b)<tolerance;}
static Vector normal(WeatherRotation q) {
    return {2.*(q.x*q.z+q.w*q.y),2.*(q.y*q.z-q.w*q.x),1.-2.*(q.x*q.x+q.y*q.y)};
}
static Vector axis(WeatherRotation q) {
    return {1.-2.*(q.y*q.y+q.z*q.z),2.*(q.x*q.y+q.w*q.z),2.*(q.x*q.z-q.w*q.y)};
}

int main() {
    int observed=-1;
    auto warm=[&](int y){observed=y;return y<70;};
    assert(precipitationAt(false,false,75,64,warm)==Precipitation::None);
    assert(precipitationAt(true,false,63,64,warm)==Precipitation::None);
    assert(precipitationAt(true,false,64,64,warm)==Precipitation::Dust && observed==-1);
    assert(precipitationAt(false,true,80,64,warm)==Precipitation::Rain && observed==66);
    assert(precipitationAt(false,true,84,64,warm)==Precipitation::Snow && observed==70);
    assert(precipitationAt(false,true,72,71,warm)==Precipitation::Snow && observed==71);
    assert(precipitationAt(false,true,INT_MIN,INT_MIN,warm)==Precipitation::Rain && observed==INT_MIN);

    FppPrecipitationV1 d{0.1,2.4,0,0,3,0,0.23f,0xAFFFFFFFu,FPP_RAIN,0};
    Vector v{0.1,-0.6,0};
    for(int i=1;i<=20;++i) {
        advancePrecipitation(d,v);
        assert(v.x==0.1 && v.y==-0.6 && v.z==0);
        assert(near(d.y,3.-0.6*(i+1)) && near(d.x,0.1*(i+1)));
        assert(near(d.previous_y,d.y+0.6) && near(d.previous_x,d.x-0.1));
    }
    for(auto const kind:{FPP_SNOW,FPP_DUST}) {
        d={0.1,2.95,-0.1,0,3,0,0.14f,0x9BFFFFFFu,uint32_t(kind),0};
        v={0.1,-0.05,-0.1};
        advancePrecipitation(d,v);
        assert(near(d.y,2.898) && near(v.y,-0.05096) && near(v.x,0.0999));
        advancePrecipitation(d,v);
        assert(near(d.y,2.84504) && near(d.x,0.2999) && near(d.z,-0.2999));
        WeatherRotation const camera{0,1,0,0};
        auto const pose=precipitationPose(d,{0,0,0},0.5f,camera,0.5f);
        assert(pose && near(pose->y,2.87152) && pose->argb==d.argb && pose->quadSize==0.14f);
        assert(pose->rotation.y==1 && pose->rotation.w==0);
        assert(!precipitationPose(d,{},0.f,{0,0,0,0},0.f));
    }

    d={0,0,0,0,1,0,0.23f,0xAFFFFFFFu,FPP_RAIN,0};
    auto const front=precipitationPose(d,{0,0,2},0.f,{},0.f);
    auto const back=precipitationPose(d,{0,0,-2},1.f,{},0.f);
    assert(front && back && front->y==1.f && back->y==0.f);
    assert(near(normal(front->rotation).z,1) && near(normal(back->rotation).z,-1));
    assert(near(axis(front->rotation).y,1) && near(axis(back->rotation).y,-1));
    d.previous_y=0;
    auto const zero=precipitationPose(d,{0,0,1},0.f,{},0.f);
    assert(zero && near(axis(zero->rotation).y,1));
    d.x=1;
    auto const reverse=precipitationPose(d,{0,0,-1},0.f,{},0.f);
    assert(reverse && near(axis(reverse->rotation).x,-1));
    d.x=30000000.375; d.previous_x=30000000.125;
    auto const large=precipitationPose(d,{30000000.,0,0},0.5f,{},0.f);
    assert(large && large->x==0.25f);
    assert(!precipitationPose(d,{},NAN,{},0.f) && !precipitationPose(d,{},0.f,{},1.f));
    d.kind=0;
    assert(!precipitationPose(d,{},0.f,{},0.f));
    d.kind=FPP_RAIN;
    d.previous_x=0;
    d.previous_z=0;
    d.y=-0.6;
    for(int i=0;i<4096;++i) {
        d.x=std::sin(double(i));
        d.z=std::cos(0.123*i);
        auto const p=precipitationPose(d,{3,2,-1},0.25f,{},float(i)/4096.f);
        assert(p);
        auto const n=normal(p->rotation),a=axis(p->rotation);
        assert(n.x*p->x+n.y*p->y+n.z*p->z<=1e-5);
        auto const size=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
        assert(near(std::abs(a.x*d.x+a.y*d.y+a.z*d.z)/size,1.,2e-6));
        assert(near(n.x*n.x+n.y*n.y+n.z*n.z,1.,3e-6));
    }
    std::cout<<"Climate, launch, drift, camera facing and 4096 rain rotations passed\n";
}
