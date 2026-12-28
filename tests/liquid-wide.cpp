// The eight-lane path and any thread count must give the four-lane results.
#include "LiquidSolver.h"
#include <bit>
#include <cstdio>
#include <cstdlib>
using namespace physics_pro::liquid;
static bool same(V a,V b) {
    for(int i=0;i<3;++i) if(std::bit_cast<uint32_t>(a[i])!=std::bit_cast<uint32_t>(b[i])) return false;
    return true;
}
int main() {
    auto world=[](BlockKey k) {return k.y<0 || k.x<0 || k.x>1 || k.z<0 || k.z>1?Voxel::Solid:Voxel::Empty;};
    auto quiet=[](Contact,physics_pro::Vector) {};
    size_t compared=0;
    for(float radius:{.025f,.075f,.145f,.25f}) {
        Config c;c.radius=radius;c.capacity=3072;
        Solver plain(c),fast(c);
#ifdef FPP_LIQUID_SSE2
        plain.setWide(false);
#endif
        plain.setThreads(1);
        for(int i=0;i<110;++i) {
            fast.setThreads(i%12+1);
            for(auto* s:{&plain,&fast}) {
                s->enqueue({{0,1,0},Outlet::East,i==0?1500u:52u});
                s->advance(world,quiet);
            }
            if(plain.data().size()!=fast.data().size()) {std::puts("different count");return 1;}
            for(size_t k=0;k<plain.data().size();++k,++compared) {
                auto const& a=plain.data()[k];auto const& b=fast.data()[k];
                if(!same(a.position,b.position) || !same(a.velocity,b.velocity) || !same(a.previous,b.previous) ||
                   a.identity!=b.identity || std::bit_cast<uint32_t>(a.life)!=std::bit_cast<uint32_t>(b.life)) {
                    std::printf("radius %.3f step %d particle %zu differs\n",radius,i,k);return 1;
                }
            }
        }
    }
    std::printf("%zu particle states identical\n",compared);
}
