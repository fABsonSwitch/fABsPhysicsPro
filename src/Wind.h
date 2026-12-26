#pragma once
#include "Wake.h"
#include <array>
#include <algorithm>
#include <cstdint>
#include <string_view>

namespace physics_pro {
class WindNoise {
    std::array<int,512> permutation{};

    static double fade(double v) { return v*v*v*(v*(v*6.-15.)+10.); }
    static double blend(double a, double b, double f) { return a+(b-a)*f; }
    static int cell(double value) { return int(std::fmod(std::floor(value),256.)) & 255; }

public:
    // The 256-entry shuffle uses java.util.Random's bounded nextInt sequence.
    explicit WindNoise(uint64_t seed) {
        constexpr uint64_t multiplier = 0x5deece66dULL;
        constexpr uint64_t mask = (uint64_t{1}<<48)-1;
        uint64_t state = (seed ^ multiplier) & mask;
        auto random = [&](uint32_t bound) {
            for (;;) {
                state = (state*multiplier+11) & mask;
                auto const bits = uint32_t(state>>17);
                if ((bound & (bound-1)) == 0) return uint32_t((uint64_t(bits)*bound)>>31);
                auto const value = bits % bound;
                if (bits-value+bound-1 <= INT32_MAX) return value;
            }
        };
        for (int i=0; i<256; ++i) permutation[i]=i;
        for (int i=0; i<256; ++i) {
            std::swap(permutation[i], permutation[i+random(256-i)]);
            permutation[i+256] = permutation[i];
        }
    }

    double noise(double x, double y) const {
        if (!std::isfinite(x) || !std::isfinite(y)) return 0;
        int const ix = cell(x), iy = cell(y);
        x -= std::floor(x); y -= std::floor(y);
        auto corner = [&](int i, int j) {
            int const h = permutation[permutation[ix+i]+iy+j];
            return (h&1 ? -(x-i) : x-i) + (h&2 ? -(y-j) : y-j);
        };
        return blend(blend(corner(0,0),corner(1,0),fade(x)),
                     blend(corner(0,1),corner(1,1),fade(x)),fade(y));
    }

    double noise(double x, double y, double z) const {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return 0;
        int const ix = cell(x), iy = cell(y), iz = cell(z);
        x -= std::floor(x); y -= std::floor(y); z -= std::floor(z);
        auto corner = [&](int i, int j, int k) {
            int const h = permutation[permutation[permutation[ix+i]+iy+j]+iz+k] & 15;
            double const u = h<8 ? x-i : y-j;
            double const v = h<4 ? y-j : ((h == 12 || h == 14) ? x-i : z-k);
            return (h&1 ? -u : u) + (h&2 ? -v : v);
        };
        auto plane = [&](int k) {
            return blend(blend(corner(0,0,k),corner(1,0,k),fade(x)),
                         blend(corner(0,1,k),corner(1,1,k),fade(x)),fade(y));
        };
        return blend(plane(0),plane(1),fade(z));
    }
};

constexpr uint64_t windSeed(std::string_view path) {
    auto hash = [](std::string_view s) {
        uint32_t h=0;
        for (unsigned char c : s) h=h*31+c;
        return h;
    };
    int32_t const id = int32_t(31u * hash("minecraft") + hash(path));
    return uint64_t(int64_t(id)) * uint64_t(-7046029254386353131LL);
}

class WindField {
    WindNoise noise;
public:
    explicit WindField(uint64_t seed) : noise(seed) {}
    double angle(uint64_t tick,float partial) const {
        double const t=(double(tick)+partial)*50.;
        return (noise.noise(0.2412,t/200000.)+
                0.005*noise.noise(0.74128,t/50.))*1080.*std::numbers::pi/180.;
    }

    float heading(Vector direction, uint64_t tick, float partial=0.f) const {
        float const x=float(direction.x), z=float(direction.z);
        double const degrees=x*x+z*z>1.e-8f?std::atan2(double(z),double(x))*180./std::numbers::pi
                         :90.-angle(tick,partial)*180./std::numbers::pi;
        double normalized=std::fmod(degrees,360.);
        if(normalized<0.) normalized+=360.;
        float const value=float(normalized);
        return value>=0.f && value<360.f ? value : 122.f;
    }

    Vector direction(int blockX, int blockY, uint64_t tick, float partial=0.f) const {
        // v190b's field uses the first two coordinates. The third participates in its cache key.
        double const x = blockX*5., y = blockY*5., t = (double(tick)+partial)*50.;
        auto band = [&](double s, double a, double b, double time, double power, double period) {
            auto const px = noise.noise(x/a*s,y/a*s,t/time)*power + x/period*s;
            auto const py = noise.noise(x/b*s,y/b*s,t/time)*power + y/period*s;
            return noise.noise(px,py);
        };
        double const slow = band(1.,45.,35.,4000.,1.,50.);
        double const broad = band(0.1,45.,35.,4000.,4.,50.);
        double const gusts = band(1.,25.,15.,100.,1.,20.);
        double const horizontal = std::clamp((broad*0.5+0.5)*0.7 + slow*0.5*0.25 +
                                              (gusts*0.5+0.5)*0.05,0.,1.);
        double const vertical = std::clamp(band(0.1,45.,35.,4000.,1.,50.),0.,1.);
        double const theta=angle(tick,partial);
        return {float(std::sin(theta)*horizontal),float(vertical),float(std::cos(theta)*horizontal)};
    }
};
}
