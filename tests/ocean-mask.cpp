#include "OceanMask.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace physics_pro::classic;

namespace {
bool near(float a,float b) {return std::abs(a-b)<2e-6f;}
void cases() {
    OceanMask m;
    auto sea=[](int,int,int){return 32;};
    assert(!m.ready() && m.vertex(1,0)==0.f && m.texture(1,0)==0.f);
    int count=m.update(-4,-7,62,24,sea,1);
    assert(count==1 && m.hasWater(-4,-7) && !m.ready() && m.vertex(-4,-7)==0);
    while(!m.ready()) {
        int const n=m.update(-4,-7,62,24,sea,173);
        assert(n>0 && n<=173);
        count+=n;
    }
    int const side=m.side();
    assert(count==side*side && !m.remaining());
    assert(m.vertex(0,0)==30.f/32.f && m.texture(0,0)==239.f/255.f);
    auto const rev=m.revision();
    for(int i=-4;i<=4;++i) assert(m.update(-4+i,-7,62,24,sea,100)==0);
    assert(m.revision()==rev);
    assert(m.update(1,-7,62,24,sea)==side*5);
    assert(m.update(6,-12,62,24,sea)==side*side-(side-5)*(side-5));
    m.invalidate(-3,-4);
    m.invalidate(-3,-4);
    assert(m.remaining()==1 && !m.ready());
    assert(m.update(6,-12,62,24,sea,0)==0 && m.vertex(-3,-4)==0);
    assert(m.vertex(-6,-4)==1.f/32.f);
    assert(m.update(6,-12,62,24,sea)==1 && m.vertex(-6,-4)==30.f/32.f);
    m.invalidateChunk(-1,-1);
    m.invalidateChunk(-1,-1);
    assert(m.update(6,-12,62,24,sea)==256 && m.ready());
    auto shore=[](int x,int,int){return x<0?32:0;};
    assert(m.update(6,-12,63,24,shore)==side*side);
    assert(m.vertex(-3,0)==1.f/32.f && m.vertex(0,0)==0.f && m.hasWater(-1,0));
    assert(m.texel(-3,0)==7.f/255.f && near(m.texture(-3.5,0.75),11.f/255.f));
    assert(!m.hasWater(0,0) && !m.hasWater(INT32_MIN,0));
    assert(m.texture(-3.5,0.25,-32)==0 && m.texture(-3.5,0.25,32)==0);
    assert(m.texture(NAN,0)==0 && m.texture(0,INFINITY)==0);
    m.invalidate(-3,0);
    m.update(6,-12,63,24,[](int,int,int){return OceanColumn{32,true};});
    assert(m.vertex(-3,0)==-1 && !m.hasWater(-3,0) && m.vertex(-4,0)==0);
    m.invalidate(-3,0);
    m.update(6,-12,63,24,[](int,int,int){return OceanColumn{32,false,true};});
    assert(m.vertex(-3,0)==0 && m.hasWater(-3,0));
    auto ceiling=[](int,int,int){return OceanColumn{9,false,false,32,9};};
    assert(m.update(0,0,80,24,ceiling)==side*side);
    assert(m.texture(0,0,9)==0 && m.texture(0,0,-9)>0);
    assert(m.texture(0,0,8)>0 && m.texture(0,0,-32)==0);
    m.invalidateChunk(INT32_MIN,INT32_MAX);
    m.clear();
    assert(!m.ready() && !m.hasWater(0,0));
    assert(!m.update(INT32_MAX,0,1,10,sea) && !m.update(0,0,1,10,sea,10,97));
}
void sensor() {
    auto water=[](int,int y,int){return y<50 || y>68?-1:y<=62?8:0;};
    auto c=measureColumn(0,62,0,32,true,water);
    assert(c.clearance==7 && c.depth==13 && c.height==7);
    assert(!measureColumn(0,62,0,32,false,water).clearance);
    auto flow=measureColumn(0,62,0,32,true,[&](int x,int y,int z){return x==1?4:water(x,y,z);});
    assert(flow.flowing && !flow.clearance);
    auto balanced=measureColumn(0,62,0,32,true,[&](int x,int y,int z){return x!=0?4:water(x,y,z);});
    assert(!balanced.flowing && balanced.clearance==7);
    auto logged=measureColumn(0,62,0,32,true,[&](int x,int y,int z){return !x && !z && y==62?-2:water(x,y,z);});
    assert(logged.waterlogged && !logged.flowing);
}

int randomChecks() {
    std::mt19937 rng(81329);
    int comparisons=0;
    for(int r:{2,3,5,13,16,32,47,64,96}) {
        int const k=r+14, s=2*k+1;
        std::vector<int> depths(s*s);
        for(auto& d:depths) d=rng()%37?r:int(rng()%r);
        OceanMask m;
        auto read=[&](int x,int,int z){return depths[(x+k)+(z+k)*s];};
        m.update(0,0,62,8,read,INT32_MAX,r);
        assert(m.side()==s);
        for(int pass=0;pass<20;++pass) {
            for(int it=0;it<3;++it) {
                int const x=int(rng()%27)-13, z=int(rng()%27)-13;
                depths[(x+k)+(z+k)*s]=int(rng()%(r+1));
                m.invalidate(x,z);
            }
            assert(m.update(0,0,62,8,read,100,r)<=3);
            // Separate literal obstacle and depth fields for the two Java sweeps.
            std::vector<int> solid(s*s),shallow(s*s);
            for(int i=0;i<s*s;++i) {
                solid[i]=depths[i]?0:r+1;
                shallow[i]=r-std::max(0,depths[i]-1);
            }
            auto blur=[&](auto& a,int edge){
                for(int axis:{0,1}) for(int i=0;i<s;++i) {
                    auto at=[&](int t)->int&{return a[axis?i*s+t:t*s+i];};
                    at(0)=std::max(edge,at(0));at(s-1)=std::max(edge,at(s-1));
                    for(int t=1;t<s;++t) at(t)=std::max(at(t),at(t-1)-1);
                    for(int t=s-2;t>=0;--t) at(t)=std::max(at(t),at(t+1)-1);
                }
            };
            blur(solid,r);blur(shallow,r-1);
            for(int z=-8;z<=8;++z) for(int x=-8;x<=8;++x) {
                int const idx=x+k+(z+k)*s;
                int const loss=std::max(solid[idx],shallow[idx])+1;
                float const weight=1.f-std::clamp(float(loss)/float(r),0.f,1.f);
                int const texel=255-std::clamp(int(loss*(256.f/r)),0,255);
                assert(m.vertex(x,z)==weight && m.texel(x,z)==float(texel)/255.f);
                ++comparisons;
            }
        }
    }
    return comparisons;
}
void motion() {
    OceanMask rolling;
    auto read=[](int x,int,int z) {return (uint32_t(x)*23+uint32_t(z)*19)%149==0?0:32;};
    int probes=0;
    auto const start=std::chrono::steady_clock::now();
    for(int frame=0;frame<1000;++frame) {
        int const x=frame-500;
        rolling.invalidate(x,2);
        probes+=rolling.update(x,2,62,64,read);
        assert(rolling.ready());
        if(frame%100==0) {
            OceanMask fresh;
            fresh.update(x,2,62,64,read);
            for(int i=-64;i<=64;++i) for(int j=-64;j<=64;++j)
                assert(rolling.vertex(x+i,2+j)==fresh.vertex(x+i,2+j));
        }
    }
    auto const elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    assert(probes<250000);
    std::printf("1000 moving updates including 10 reference rebuilds %.3f ms, %d rolling column reads.\n",elapsed,probes);
}
}
int main(){
    cases();sensor();
    int const count=randomChecks();
    motion();
    std::printf("%d two-field comparisons and 166410 moving overlap checks passed.\n",count);
}
