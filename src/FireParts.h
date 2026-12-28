#pragma once
#include "BlockDebris.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <span>
#include <vector>

// A jointed model cuts each limb in two and fills the bend with a stack of
// nearly identical slices. v190b expects one cube per limb, so counting these
// cubes multiplies the flames. Limbs are joined in the unposed model, where
// bends do not matter. Models without such a stack keep one entry per cube.
namespace physics_pro::flames {
struct Rest {
    debris::Vec lo,hi; // model pixels
    bool turned{};
    double volume() const {return (hi.x-lo.x)*(hi.y-lo.y)*(hi.z-lo.z);}
    double half() const {return ((hi.x-lo.x)+(hi.y-lo.y)+(hi.z-lo.z))*.5;}
};
struct Limbs {
    std::vector<int> limb;    // per cube, -1 when it only fills a joint
    std::vector<double> half; // per limb, sum of its half edges in pixels
};
inline Limbs limbs(std::span<Rest const> cubes) {
    size_t const n=cubes.size();
    std::vector<size_t> root(n);
    std::iota(root.begin(),root.end(),size_t{});
    auto top=[&](size_t i){while(root[i]!=i) i=root[i];return i;};
    auto join=[&](size_t a,size_t b){a=top(a);b=top(b);root[std::max(a,b)]=std::min(a,b);};
    auto twins=[&](Rest const& a,Rest const& b) {
        for(int k=0;k<3;++k) if(std::abs(a.lo[k]-b.lo[k])>.06 || std::abs(a.hi[k]-b.hi[k])>.06) return false;
        return true;
    };
    auto shared=[&](Rest const& a,Rest const& b) {
        double v=1;
        for(int k=0;k<3;++k) v*=std::max(0.,std::min(a.hi[k],b.hi[k])-std::max(a.lo[k],b.lo[k]));
        return a.turned || b.turned?0.:v;
    };
    std::vector<char> slice(n),drop(n);
    // Each bend is a fan. Only its first slice has zero rotation. Use
    // that slice for overlap with the limb and keep the fan together.
    for(size_t i=0;i<n;++i) {
        auto const& a=cubes[i];
        if(a.turned || slice[i]) continue;
        auto const size=a.hi-a.lo;
        bool const thin=size.y<=.35*std::min(size.x,size.z);
        auto matches=[&](Rest const& b){return (thin || !b.turned) && twins(a,b);};
        if(std::count_if(cubes.begin(),cubes.end(),matches)<3) continue;
        for(size_t j=0;j<n;++j) if(matches(cubes[j])) {
            slice[j]=1;
            join(i,j);
        }
    }
    for(size_t i=0;i<n;++i) if(slice[i])
        for(size_t j=0;j<n;++j) if(shared(cubes[i],cubes[j])>=.2*cubes[i].volume()) join(i,j);
    std::vector<char> jointed(n);
    for(size_t i=0;i<n;++i) if(slice[i]) jointed[top(i)]=1;
    // Kneecaps and the backs of elbows lie inside the limb they belong to.
    for(size_t i=0;i<n;++i) if(!slice[i]) for(size_t j=0;j<n;++j) {
        if(i==j || slice[j] || drop[j] || !jointed[top(j)] || cubes[i].volume()>=cubes[j].volume() ||
           shared(cubes[i],cubes[j])<.9*cubes[i].volume()) continue;
        join(i,j);
        jointed[top(j)]=1;
        drop[i]=1;
        break;
    }
    for(size_t i=0;i<n;++i) if(slice[i]) {
        // A stack with no limb around it still needs one emitter.
        bool other=false;
        for(size_t j=0;j<n && !other;++j) other=j!=i && top(j)==top(i) && !drop[j] && (!slice[j] || j<i);
        drop[i]=other;
    }
    Limbs out;
    out.limb.assign(n,-1);
    std::vector<int> index(n,-1);
    std::vector<Rest> bounds;
    for(size_t i=0;i<n;++i) if(!drop[i]) {
        auto& id=index[top(i)];
        if(id<0) {id=int(bounds.size());bounds.push_back(cubes[i]);}
        auto& b=bounds[size_t(id)];
        for(int k=0;k<3;++k) {b.lo[k]=std::min(b.lo[k],cubes[i].lo[k]);b.hi[k]=std::max(b.hi[k],cubes[i].hi[k]);}
        out.limb[i]=id;
    }
    for(auto const& b:bounds) out.half.push_back(b.half());
    return out;
}

// A pose changes every frame, but its rest cubes usually do not. Compare
// the actual geometry so layer changes and resource reloads cannot reuse an
// unrelated plan. No actor or pack pointers survive the capture.
class LimbPlans {
    struct Entry {std::vector<Rest> cubes;Limbs plan;};
    std::array<Entry,4> entries;
    size_t cursor{};
public:
    Limbs const& lookup(std::span<Rest const> cubes) {
        for(auto const& entry:entries) {
            if(entry.cubes.size()!=cubes.size()) continue;
            if(std::equal(cubes.begin(),cubes.end(),entry.cubes.begin(),[](Rest const& a,Rest const& b) {
                if(a.turned!=b.turned) return false;
                for(int k=0;k<3;++k) if(a.lo[k]!=b.lo[k] || a.hi[k]!=b.hi[k]) return false;
                return true;
            })) return entry.plan;
        }
        auto& entry=entries[cursor++%entries.size()];
        entry.cubes.assign(cubes.begin(),cubes.end());
        entry.plan=limbs(cubes);
        return entry.plan;
    }
};
}
