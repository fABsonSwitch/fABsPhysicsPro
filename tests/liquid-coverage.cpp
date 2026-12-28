#include "LiquidSurface.h"
#include <cassert>
#include <chrono>
#include <cstdio>

using namespace physics_pro::liquid;
using physics_pro::Vector;
namespace {
// Orthographic cross sections of the emitter and floor. Compare submitted
// coverage to projecting every simulated particle at the same radius.
struct Mask {
    static constexpr int width=512,height=256;
    std::vector<unsigned char> pixels=std::vector<unsigned char>(width*height);
    void add(Vector p,double r,bool top) {
        double x=(p.x+1.)*64, y=((top?p.z:p.y)+1.)*64;
        r*=64.;
        if(x+r<0 || x-r>=width || y+r<0 || y-r>=height)return;
        for(int j=std::max(0,int(y-r));j<=std::min(height-1,int(y+r));++j)
            for(int i=std::max(0,int(x-r));i<=std::min(width-1,int(x+r));++i)
                if((i+.5-x)*(i+.5-x)+(j+.5-y)*(j+.5-y)<=r*r)pixels[j*width+i]=1;
    }
    size_t count() const {return size_t(std::count(pixels.begin(),pixels.end(),1));}
};
void compare(unsigned capacity,int basin) {
    Config c;c.capacity=capacity;
    Solver solver(c);
    SurfaceFilter filter;
    std::vector<Billboard> marks;marks.reserve(2048);
    size_t expected[2]{},covered[2]{};
    double micros=0.;
    std::vector<unsigned char> previous;
    size_t change=0,area=0;
    int samples=0;
    for(int t=0;t<224;++t) {
        solver.enqueue({{0,1,0},Outlet::East,52});
        solver.advance([basin](BlockKey k){
            if(k.y<0)return Voxel::Solid;
            if(k.x>basin || k.z<3-basin || k.z>basin-2)return Voxel::Water;
            return Voxel::Empty;
        },[](Contact,Vector){});
        if(t<104 || (t&1))continue;
        marks.clear();
        auto start=std::chrono::steady_clock::now();
        auto s=filter.submit(solver,{2,2,-3},{2048,32.f,.075f,true},[&](Billboard b){marks.push_back(b);});
        micros+=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        ++samples;
        assert(s.sent==std::clamp(s.seen/2,1024u,2048u) && s.sent+s.overBudget==s.seen && marks.size()==s.sent);
        for(int i=0;i<2;++i) {
            Mask all,subset;
            solver.positions([&](Instance p){all.add(p.position,billboard(p).radiusCode/2048.,i==1);});
            for(auto b:marks)subset.add({b.origin.x+b.delta.x,b.origin.y+b.delta.y,b.origin.z+b.delta.z},
                                         b.radiusCode/2048.,i==1);
            expected[i]+=all.count();covered[i]+=subset.count();
            if(i==1) {
                if(!previous.empty())for(size_t k=0;k<previous.size();++k) {
                    change+=previous[k]!=subset.pixels[k];
                    area+=previous[k]||subset.pixels[k];
                }
                previous.swap(subset.pixels);
            }
        }
    }
    std::printf("%u limit, %zu live, %d frames, side %.2f%% floor %.2f%% change %.2f%% CPU %.2f us/frame\n",
        capacity,solver.data().size(),samples,100.*covered[0]/expected[0],100.*covered[1]/expected[1],
        100.*change/area,micros/samples);
    assert(covered[0]*100>=expected[0]*(basin==5?97:95));
    assert(covered[1]*100>=expected[1]*(basin==5?96:89));
    assert(change*100<area*(basin==5?13:22));
}
}
int main(){compare(3072,5);compare(20000,5);compare(20000,10);}
