#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace physics_pro::foam {
struct Pair { float r{},g{}; };

// Caller-owned interleaved RG8, level zero. Repeat on all three axes.
// The client reference expands RG to RGBA for upload without changing R or G.
class Volume {
    std::span<std::uint8_t const> bytes;
    struct Axis { int a,b; float fraction; };
    static Axis axis(float uv,int size) {
        float const pixel=(uv-std::floor(uv))*size-.5f;
        int const base=int(std::floor(pixel));
        return {(base+size)%size,(base+1)%size,pixel-base};
    }
    static Pair mix(Pair a,Pair b,float fraction) {
        return {a.r+fraction*(b.r-a.r),a.g+fraction*(b.g-a.g)};
    }
public:
    static constexpr int width=256,height=256,depth=16;
    static constexpr std::size_t byteCount=2*width*height*depth;
    explicit Volume(std::span<std::uint8_t const> rg) : bytes(rg) {}
    bool valid() const { return bytes.size()==byteCount; }
    Pair operator()(float u,float v,float t) const {
        if(!valid() || !std::isfinite(u) || !std::isfinite(v) || !std::isfinite(t)) return {};
        auto const x=axis(u,width), y=axis(v,height), z=axis(t,depth);
        auto plane=[&](int k) {
            auto row=[&](int j) {
                auto texel=[&](int i) {
                    auto const p=2*((k*height+j)*width+i);
                    return Pair{bytes[p]/255.f,bytes[p+1]/255.f};
                };
                return mix(texel(x.a),texel(x.b),x.fraction);
            };
            return mix(row(y.a),row(y.b),y.fraction);
        };
        return mix(plane(z.a),plane(z.b),z.fraction);
    }
};

struct Input {
    float localX,localZ;   // world minus wave anchor
    float phaseX,phaseZ;   // after the fragment's last drag iteration, in blocks
    float weight;
    float pixelHeight;     // includes ripple displacement and distance attenuation
    float normalY;         // upward normal after ripple slopes and before distance fade
    float globalSeconds;   // independent of weather and wave-speed scaling
    float amount=.8f, opacity=.5f, distanceBlend=1.f;
};

template<class Sample>
float coverageWithSampler(Input const& p,Sample&& read) {
    if(!std::isfinite(p.localX) || !std::isfinite(p.localZ) || !std::isfinite(p.phaseX) ||
       !std::isfinite(p.phaseZ) || !std::isfinite(p.weight) || !std::isfinite(p.pixelHeight) ||
       !std::isfinite(p.normalY) || !std::isfinite(p.globalSeconds) ||
       !std::isfinite(p.amount) || !std::isfinite(p.opacity) || !std::isfinite(p.distanceBlend) ||
       p.amount<=0 || p.opacity<=0 || p.distanceBlend<=0) return 0;
    float const drift=std::clamp(2.f*p.weight,.2f,1.f);
    float const x=std::lerp(p.localX,p.phaseX,drift),z=std::lerp(p.localZ,p.phaseZ,drift);
    float const t=p.globalSeconds/360.f;
    Pair const a=read(x*.26f,z*.26f,t);
    Pair const b=read(x*.02f,z*.02f,t+.5f);
    Pair const c=read(x*.10f,z*.10f,t+1.f);
    float const ny=std::max(p.normalY,0.f),ny2=ny*ny;
    float const crest=std::clamp(p.pixelHeight*ny2*ny2*1.2f,0.f,1.f);
    float const noise=2.8f*a.r*b.r*c.r;
    float const density=p.amount*std::lerp(noise,1.f,crest);
    float const cut=std::clamp((density-.45f)/.55f,0.f,1.f);
    float const pattern=.2f+.8f*a.g*(1.f-b.g);
    float const value=2.f*p.opacity*pattern*cut*cut*(3.f-2.f*cut);
    return std::isfinite(value) ? std::clamp(value,0.f,1.f)*std::clamp(p.distanceBlend,0.f,1.f) : 0.f;
}

inline float coverage(Input const& input,Volume const& volume) {
    if(!volume.valid()) return 0.f;
    return coverageWithSampler(input,[&](float u,float v,float w){return volume(u,v,w);});
}
} // namespace physics_pro::foam
