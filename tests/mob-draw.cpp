#include "MobDraw.h"
#include <cassert>
#include <cstdio>
using namespace physics_pro::debris;
namespace p=physics_pro::debris::particles;
int main() {
    Vec const grey{.8,.8,.8};
    std::array<draw::Vertex,3> points{{{{0,0,0},{},grey,{.25,.25}},
                                       {{1,0,0},{},grey,{.33,.32}},
                                       {{.4,.75,0},{},grey,{.27,.31}}}};
    for(bool tag:{true,false}) {
        p::Build b;
        assert(p::mob::append(b,points,tag));
        double area=0.;
        for(auto const& s:b.faces) {
            assert(p::valid(s) && s.normal.z>.999 && std::abs(s.center.z)<1.e-9);
            assert(bool(s.marker[0])==tag);
            area+=s.halfWidth*s.halfHeight*(tag?2.:4.);
        }
        if(tag) assert(std::abs(area-.375)<1.e-10);
        else {
            assert(area>=.375 && area<=.500001);
            for(unsigned i=0;i<=60;++i) for(unsigned j=0;j<=60-i;++j) {
                auto point=points[1].position*(i/60.)+points[2].position*(j/60.);
                assert(std::any_of(b.faces.begin(),b.faces.end(),[&](auto const& s){
                    auto offset=point-s.center;
                    return std::abs(offset.dot(s.right))<=s.halfWidth+1.e-10 &&
                           std::abs(offset.dot(s.up))<=s.halfHeight+1.e-10;
                }));
            }
        }
        auto const previous=b.faces.size();
        assert(!p::mob::append(b,points,tag,previous+1));
        assert(b.faces.size()==previous);
    }
    std::vector<draw::Vertex> large;
    for(int i=0;i<1200;++i) large.insert(large.end(),points.begin(),points.end());
    for(bool tag:{true,false}) {
        std::vector<p::Build> chunks;
        assert(p::mob::batches(chunks,large,tag) && chunks.size()>1);
        p::Build single;
        assert(p::mob::append(single,points,tag));
        size_t total=0;
        for(auto const& chunk:chunks) {
            assert(chunk.faces.size()<=p::faceCap);
            total+=chunk.faces.size();
        }
        assert(total==1200*single.faces.size());
        auto invalid=large;
        invalid.back().position.x=std::numeric_limits<double>::quiet_NaN();
        auto const previous=chunks.size();
        assert(!p::mob::batches(chunks,invalid,tag) && previous==chunks.size());
    }
    std::puts("Mob triangle planes, winding, clipping, fallback area and rollback passed");
}
