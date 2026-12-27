// Standalone timing probe. No Bedrock reads, sound or rendering.
#include "LiquidSolver.h"
#include <cassert>
#include <chrono>
#include <cstdio>
using namespace physics_pro::liquid;
struct Scene {
    int mode;
    uint64_t calls{};
    Voxel operator()(BlockKey k) {
        ++calls;
        if(mode && (k.y<0 || (mode==2 && k.x>=3 && k.y<4))) return Voxel::Solid;
        return Voxel::Empty;
    }
};
int main() {
    for(auto n:{1024,3072}) for(int mode=0;mode<3;++mode) {
        Config cfg;cfg.capacity=n;
        Solver solver(cfg);
        Scene scene{mode};
        auto step=[&]{
            solver.enqueue({{0,1,0},Outlet::East,52});
            solver.advance(scene,[](Contact,physics_pro::Vector){});
        };
        for(int i=0;i<n/52+15;++i) step();
        scene.calls=0;
        constexpr int runs=31;
        std::array<double,runs> time{};
        for(int i=0;i<runs;++i) {
            auto t=std::chrono::steady_clock::now();
            step();
            time[i]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
        }
        assert(solver.data().size()==size_t(n));
        std::sort(time.begin(),time.end());
        unsigned through=0;
        for(auto const& q:solver.data()) {
            assert(std::isfinite(q.velocity.square()));
            auto p=solver.world(q.position);
            if(mode && p.y<.0538) ++through;
            if(mode==2 && p.y<4 && p.x>2.9462) ++through;
        }
        std::printf("%4d %-6s median %.3f ms p90 %.3f ms avg reads %llu contacts inside %u\n",
            n,mode==0?"air":mode==1?"floor":"wall",time[15],time[27],scene.calls/runs,through);
    }
}
