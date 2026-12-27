#include "SnowModulation.h"
#include "SnowTerrain.h"
#include "SnowTracks.h"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>

using physics_pro::snow_terrain::SnowModulation;
using Clock=std::chrono::steady_clock;
namespace st=physics_pro::snow_terrain;

static void verifySheet(SnowModulation const& table,int n) {
    st::Style style{int(n==4)};
    auto sheet=[](st::Cell p){return st::Input{p[1]==0 ? 8 : 0};};
    int top=0,bottom=0;
    auto check=[&](st::Quad const& q) {
        for(auto const& vert:q) {
            auto const& p=vert.position;
            int const x=int(p[0]*n)-1,z=int(p[2]*n)-1;
            bool const upper=vert.normal[1]>0.;
            int const y=upper ? n-1 : -1;
            double expected=0.;
            for(int a=x;a<=x+1;++a) for(int b=z;b<=z+1;++b) {
                double const d=table.sample(a,y,b,upper ? 127 : -127,false);
                double const e=table.sample(a,y+1,b,upper ? -127 : 127,false);
                expected+=(y+.5+d/(d-e))/(4*n);
            }
            assert(std::abs(expected-p[1])<1.e-12);
            if(p[1]>1.) ++top;
            if(p[1]<0.) ++bottom;
        }
    };
    assert(st::buildBlock({0,0,0},style,sheet,check,false,0,&table));
    assert(top && bottom);
    auto substrate=[](st::Cell p){return st::Input{p[1]<=0 ? 8 : 0};};
    int count=0;
    auto above=[&](st::Quad const& q){assert(q[0].normal[1]>0);++count;};
    assert(st::buildBlock({0,0,0},style,substrate,above,true,0,&table) && count==n*n);
    auto track=physics_pro::snowBlock({0,0,0},8,n);
    std::fill_n(track.density,n*n*n,int8_t(-127));
    auto cleared=[&](st::Cell p){return p==st::Cell{} ? st::Input{8,&track} : st::Input{};};
    auto none=[](st::Quad const&){assert(false);};
    assert(st::buildBlock({},style,cleared,none,false,3,&table));
    style.quality=1-style.quality;
    assert(!st::buildBlock({},style,sheet,none,false,0,&table));
}

int main(int argc,char** argv) {
    std::ifstream oracle;
    if(argc==2) {oracle.open(argv[1],std::ios::binary);assert(oracle);}
    for(int n:{2,4}) {
        auto const start=Clock::now();
        SnowModulation const table(n);
        auto const built=Clock::now();
        int const side=n*16;
        uint64_t hash=0xcbf29ce484222325ULL;
        int lower=127,upper=-127,negative=0,positive=0;
        assert(table.valid());
        verifySheet(table,n);
        for(int x=0;x<side;++x) for(int z=0;z<side;++z) for(int y=0;y<side;++y) {
            int const a=table.raw(x,y,z);
            if(oracle.is_open()) assert(oracle.get()==uint8_t(a));
            hash=(hash^uint8_t(a))*0x100000001b3ULL;
            assert(a==table.raw(x-side,y+side,z-2*side));
            assert(a>=-107 && a<=107);
            assert(table.sample(x,y,z,-127,false)==std::max(-126,a-127));
            assert(table.sample(x,y,z,127,false)==std::min(127,127+a));
            assert(table.sample(x,y,z,0,false)==a);
            assert(table.sample(x,y,z,-1,false)==-1);
            assert(table.fromSnapshot(x,y,z,127,-127)==-127);
            assert(table.fromSnapshot(x,y,z,127,0)==0);
            for(int v:{-127,-99,0,60,127}) assert(table.sample(x,y,z,int8_t(v),true)==v);
            lower=std::min(lower,a);
            upper=std::max(upper,a);
            negative+=a<0;
            positive+=a>0;
        }
        assert(hash==(n==2 ? 0x22a10f4ea12cb181ULL : 0x7c9e44a1cdf008f5ULL));
        assert(upper==107 && lower<0 && negative && positive);
        std::cout<<side<<"^3 build "<<std::chrono::duration<double,std::milli>(built-start).count()
                 <<" ms, extrema "<<lower<<".."<<upper<<", negative "<<negative<<", positive "<<positive<<"\n";
    }
    if(oracle.is_open()) assert(oracle.get()==std::char_traits<char>::eof());
    SnowModulation const invalid(3);
    assert(!invalid.valid() && invalid.sample(0,0,0,-127,false)==-127);
    std::cout<<"Seeded snow modulation, signed wrapping, saturation and per-voxel edits passed\n";
}
