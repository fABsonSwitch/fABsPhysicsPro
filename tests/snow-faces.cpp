#include "SnowFaces.h"
#include <cassert>
#include <iostream>

namespace st=physics_pro::snow_terrain;

static st::Face plane(unsigned axis,bool positive,double height,bool reverse) {
    st::Face face;
    unsigned const u=(axis+1)%3,v=(axis+2)%3;
    for(unsigned j=0;j<4;++j) {
        auto& p=face.position[reverse ? (4-j)%4 : j];
        p[axis]=positive?1.:0.;
        p[u]=(j==1 || j==2)?1.:0.;
        p[v]=j>=2?1.:0.;
        p[1]*=height;
    }
    return face;
}

int main() {
    int surfaces=0;
    for(bool reversed:{false,true}) for(unsigned layers=1;layers<=8;++layers) {
        double const height=layers/8.;
        st::SnowFaces faces;
        for(unsigned side=0;side<6;++side) {
            auto const f=plane(side/2,side%2==1,height,reversed);
            assert(faces.add(f,side*4));
            assert(!faces.add(f,side*4));
            auto const& projection=faces.sides[side];
            assert(projection.flip==(reversed==(side%2==1)));
            for(unsigned i=0;i<4;++i) {
                auto const weights=projection.weights(f.position[i]);
                for(unsigned k=0;k<4;++k) assert(weights[k]==(k==i?1.f:0.f));
            }
            auto const center=projection.weights({0.5,height*0.5,0.5});
            for(float w:center) assert(w==0.25f);
        }
        if(layers==1) {
            auto const& side=faces.sides[1];
            auto const low=side.weights({1.,0.,.5},2);
            auto const mid=side.weights({1.,.25,.5},2);
            auto const high=side.weights({1.,.5,.5},2);
            assert(low!=mid && mid!=high);
            for(unsigned i=0;i<4;i++) assert(mid[i]==(low[i]+high[i])*.5f);
        }
        for(int quality:{0,1}) for(bool rounded:{true,false}) {
            st::Style style{};
            style.quality=quality;
            style.rounded=rounded;
            int count=0;
            unsigned used=0;
            auto read=[&](st::Cell p){return st::Input{p==st::Cell{}?int(layers):0};};
            bool const ok=st::buildBlock({},style,read,[&](st::Quad const& q){
                auto const* projection=faces.select(q);
                assert(projection);
                used|=1u<<(projection->source/4);
                for(auto const& vertex:q) {
                    float sum=0;
                    for(float w:projection->weights(vertex.position)) {assert(w>=0 && w<=1);sum+=w;}
                    assert(std::abs(sum-1.f)<1.e-6f);
                }
                ++count;
            });
            assert(ok && count>0 && used==63);
            ++surfaces;
        }
    }
    // Internal sides are absent from the stock mesh of a continuous lane.
    for(bool reverse:{true,false}) {
        st::SnowFaces lane;
        assert(lane.add(plane(1,true,.125,reverse),0));
        for(unsigned axis:{0u,1u,2u}) for(bool positive:{true,false}) {
            st::Quad cut{};
            auto f=plane(axis,positive,.5,!positive);
            for(int i=0;i<4;++i) cut[i].position=f.position[i];
            unsigned wall=3;
            auto projection=lane.select(cut,&wall);
            if(axis==1) {
                assert(bool(projection)==positive && wall==3);
            } else {
                assert(!lane.select(cut));
                assert(projection && wall==axis && projection->flip==reverse);
                auto p=cut[0].position;
                p[axis]=0.;
                auto base=projection->weights(p);
                p[axis]=.5;
                assert(projection->weights(p)!=base);
            }
        }
    }
    st::SnowFaces invalid;
    auto face=plane(1,true,1.,false);
    face.position[1][1]=0.5;
    assert(!invalid.add(face,0));
    face.position[1][1]=NAN;
    assert(!invalid.add(face,0));
    face=plane(1,true,1.,false);
    face.position[1]=face.position[2];
    assert(!invalid.add(face,0));
    assert(!invalid.select({}));
    std::cout<<surfaces<<" snow face projections, winding, UV interpolation and invalid inputs passed\n";
}
