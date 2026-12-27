#pragma once
#include "BlockDebrisMesh.h"

namespace physics_pro::debris {

struct Blast {
    Vec center;
    float strength=5.f;
    bool valid() const {return center.valid() && strength>0 && std::isfinite(strength);}
};

template<class RigidBody>
inline bool applyBlast(RigidBody& body,Blast const& blast) {
    if(!(body.life>0) || !blast.valid() || !body.position.valid() || !body.velocity.valid()) return false;
    double const radius=double(blast.strength)*2.;
    auto const delta=body.position-blast.center;
    auto const d2=delta.sq();
    if(d2>radius*radius) return false;
    double const distance=std::sqrt(d2);
    // Exact coincidence makes the Java normalization undefined. The zero
    // vector fallback in unit() leaves only the upward bias in this case.
    auto const direction=(delta.unit()+Vec{0,2,0}).unit();
    double const speed=(1.-std::clamp(distance/radius,0.,1.))*15.;
    Vec next;
    for(int axis=0;axis<3;++axis)
        next[axis]=float(body.velocity[axis])+float(direction[axis]*speed);
    if(!next.valid()) return false;
    body.still=0;
    body.sleeping=false;
    body.velocity=next;
    return true;
}

// The delay is counted in solver steps, not 20 Hz level ticks. Integrate
// once per fixed step after updating bodies, including steps with no bodies.
class BlastQueue {
    struct Pending {Blast blast;unsigned delay;};
    std::array<Pending,32> entries{};
    size_t count=0;
public:
    struct Result {unsigned fired{},affected{};};
    void clear() {count=0;}
    size_t size() const {return count;}
    bool enqueue(Blast blast) {
        if(count==entries.size() || !blast.valid()) return false;
        entries[count++]={blast,2};
        return true;
    }
    template<class Bodies>
    Result step(Bodies&& bodies) {
        Result result;
        size_t kept=0;
        for(size_t i=0;i<count;++i) {
            auto e=entries[i];
            if(e.delay) {--e.delay;entries[kept++]=e;continue;}
            ++result.fired;
            for(auto& b:bodies) if(applyBlast(b,e.blast)) ++result.affected;
        }
        count=kept;
        return result;
    }
};

}
