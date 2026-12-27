#include "SnowTracks.h"
#include <iostream>
#include <fstream>
#include <cassert>
using namespace physics_pro;

int main(int argc,char** argv) {
    std::ifstream expected;
    if(argc==2) {expected.open(argv[1],std::ios::binary);assert(expected);}
    uint64_t hash=14695981039346656037ull;
    unsigned total=0,errors=0;
    for(int n:{2,4}) for(double w:{.3,.45}) for(int yaw:{0,90,45,-160})
    for(double speed:{4.317,5.612}) for(int t=0;t<16;++t) {
        double const x=-804.55-speed*t*.1,z=-4585.5;
        RoundBox box({{x-w,80,z-w},{x+w,81.8,z+w},double(yaw),w==.3},n);
        for(int a=-6;a<=6;++a) for(int b=-6;b<=2;++b) for(int c=-6;c<=6;++c) {
            auto const value=uint8_t(box.value(int(std::floor(x*n-.5))+a,int(std::floor(80.9*n-.5))+b,
                                                int(std::floor(z*n-.5))+c));
            if(argc==2 && expected.get()!=value) ++errors;
            hash=(hash^value)*1099511628211ull;
            ++total;
        }
    }
    if(argc==2) assert(expected.get()==EOF);
    std::cout<<total<<" track density values, mismatches "<<errors<<", fingerprint "<<std::hex<<hash<<std::endl;
    assert(errors==0 && hash==0x335eca6205368d74ull);
}
