#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <utility>

namespace physics_pro::snow_terrain {
namespace modulation_detail {
// Both fields are sampled at nonnegative section-local lattice coordinates.
template<unsigned Period>
class Noise {
    static_assert(Period>0 && (Period&(Period-1))==0);
    std::array<unsigned char,Period> permutation{};

    constexpr unsigned index(unsigned x) const {return permutation[x&(Period-1)];}

public:
    explicit constexpr Noise(uint64_t seed) {
        // Forward shuffle with java.util.Random.nextInt(bound).
        constexpr uint64_t multiplier=0x5deece66dULL;
        uint64_t state=(seed^multiplier)&0xffffffffffffULL;
        auto random=[&](unsigned bound) {
            for(;;) {
                state=(state*multiplier+11)&0xffffffffffffULL;
                auto const bits=unsigned(state>>17);
                if(!(bound&(bound-1))) return unsigned((uint64_t(bits)*bound)>>31);
                auto const value=bits%bound;
                if(bits-value+bound-1<=INT32_MAX) return value;
            }
        };
        for(unsigned i=0;i<Period;++i) permutation[i]=uint8_t(i);
        for(unsigned i=0;i<Period;++i) std::swap(permutation[i],permutation[i+random(Period-i)]);
    }

    double at(double x,double y,double z) const {
        unsigned const ix=unsigned(x),iy=unsigned(y),iz=unsigned(z);
        x-=ix;y-=iy;z-=iz;
        auto corner=[&](unsigned a,unsigned b,unsigned c) {
            unsigned const h=index(index(index(ix+a)+iy+b)+iz+c)&15;
            double const u=h<8 ? x-a : y-b;
            double const v=h<4 ? y-b : (h==12 || h==14 ? x-a : z-c);
            return (h&1 ? -u : u)+(h&2 ? -v : v);
        };
        auto fade=[](double u){return u*u*u*(u*(6.*u-15.)+10.);};
        auto lerp=[](double a,double b,double t){return a+(b-a)*t;};
        double const fx=fade(x),fy=fade(y);
        auto plane=[&](unsigned c) {
            return lerp(lerp(corner(0,0,c),corner(1,0,c),fx),
                        lerp(corner(0,1,c),corner(1,1,c),fx),fy);
        };
        return lerp(plane(0),plane(1),fade(z));
    }
};

template<unsigned N>
struct Tile {
    static_assert(N==2 || N==4);
    static constexpr unsigned side=N*16;
    std::array<int8_t,side*side*side> bytes;
    Tile() {
        constexpr Noise<N> broad(0);
        constexpr Noise<N*8> fine(1);
        unsigned i=0;
        for(unsigned x=0;x<side;++x) for(unsigned z=0;z<side;++z) for(unsigned y=0;y<side;++y) {
            double const a=broad.at(x/16.,y/16.,z/16.)*.5+.5;
            double const b=fine.at(x/2.,y/2.,z/2.);
            int const raw=int((a*3.5+b*3.5)*.5*127.);
            bytes[i++]=int8_t(std::clamp(raw,-107,107));
        }
    }
};

template<unsigned N>
inline std::span<int8_t const> tile() {
    static Tile<N> const table;
    return table.bytes;
}
}

// Construct once when selecting a resolution, outside terrain callbacks.
// The two optional tables occupy 32 and 256 KiB, shared by all client threads.
class SnowModulation {
    std::span<int8_t const> data{};
    unsigned mask{},shift{};
public:
    explicit SnowModulation(int resolution) {
        if(resolution==2) {data=modulation_detail::tile<2>();mask=31;shift=5;}
        if(resolution==4) {data=modulation_detail::tile<4>();mask=63;shift=6;}
    }
    bool valid() const {return !data.empty();}
    bool matches(int resolution) const {
        return (resolution==2 && mask==31) || (resolution==4 && mask==63);
    }
    int8_t raw(int x,int y,int z) const {
        if(!valid()) return 0;
        auto wrap=[&](int p){return unsigned(p)&mask;};
        return data[(wrap(x)<<(shift*2))|(wrap(z)<<shift)|wrap(y)];
    }

    // StorageSnow's invalid flag is per voxel, not per altered block. A
    // missing section must be handled by the caller before applying this.
    int8_t sample(int x,int y,int z,int8_t stored,bool edited) const {
        if(edited || !valid()) return stored;
        if(stored==-127) return int8_t(std::max(-126,-127+raw(x,y,z)));
        if(stored<0) return stored;
        return int8_t(std::clamp(stored+raw(x,y,z),-127,127));
    }

    // v1 stores the resulting signed bytes without a separate edit bit.
    // Exempt every changed sample, including carved air in a filled row.
    // A write of -127 into a row already empty is indistinguishable from air.
    int8_t fromSnapshot(int x,int y,int z,int8_t original,int8_t stored) const {
        return sample(x,y,z,stored,original!=stored);
    }
};
}
