#ifdef NDEBUG
#undef NDEBUG
#endif
#include "FftOcean.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <limits>

using namespace physics_pro::fft;
namespace {
constexpr float bad=std::numeric_limits<float>::quiet_NaN();
bool close(double a,double b,double tolerance=1.e-5) {return std::abs(a-b)<=tolerance;}
template<class T> void check(Triple<T> p,double x,double y,double z,double tolerance=1.e-5) {
    if(!close(p.x,x,tolerance) || !close(p.y,y,tolerance) || !close(p.z,z,tolerance)) {
        std::fprintf(stderr,"got (%.10g, %.10g, %.10g), expected (%.10g, %.10g, %.10g)\n",p.x,p.y,p.z,x,y,z);
        assert(false);
    }
}
void settings() {
    auto s=Settings::controls(.33f,4,0,.8f);
    assert(s.resolution==64 && s.area==.1f && s.displacement==2 && close(s.foamStrength,.35));
    assert(Settings::controls(.34f,1,1,0).resolution==128);
    assert(Settings::controls(.67f,1,1,0).resolution==256);
    s.heading(-45);
    assert(s.rotation==315.f);
    s.heading(721);
    assert(s.rotation==1.f);
    s.heading(bad);
    assert(s.rotation==122.f);
    s.resolution=45;
    try {Ocean invalid(s);assert(false);} catch(std::invalid_argument const&) {}
    Clock c;
    assert(c.advance(.05,0));
    assert(close(c.scale,2.5) && close(c.seconds,.05*(.98+.02*std::exp(-.2))*.77,1.e-8));
    for(int i=0;i<500;++i) assert(c.advance(.05,1));
    assert(close(c.amplitude(),2.85/1.45) && close(c.speed,1.1));
    double const time=c.seconds;
    assert(c.advance(.1,1,-1) && c.seconds==time);
    assert(!c.advance(bad,1) && c.seconds==time);
    check(fallback({},1.25,3,-5,1,1),.1403456671,-.3458100321,.1198308734,1.e-9);
    check(fallback({},1.25,3,-5,-1,1),0,0,0);
}
void frequencies() {
    Settings s;
    s.resolution=32;
    Ocean field(s);
    assert(field.positions(0).empty() && !field.update(bad));
    assert(field.cullingPadding(1)==0);
    assert(field.update(0));
    assert(close(field.cullingPadding(0),7.3) && field.cullingPadding(100)==48);
    // Independent double-precision direct Fourier sums (no butterfly stages).
    check(field.positions(0)[3*32+1],.040637326,.021622922,-.138315291);
    check(field.positions(1)[5*32+2],.095448486,-.071654769,-.560155553);
    check(field.positions(2)[11*32+4],.891595651,-.603515890,.128803459);
    check(field.positions(3)[22*32+8],.340749977,.299579954,.489644865);
    assert(field.update(2.75f));
    check(field.positions(3)[22*32+8],-.116021582,-.581828153,-.831327388);
    assert(!field.setHeading(124.99f) && field.setHeading(125));
    assert(field.setHeading(234));
    assert(field.update(2.75f));
    check(field.positions(1)[5*32+2],.192049211,-.025290802,.005161726);
    assert(!field.update(bad));
    assert(!field.setHeading(234+360));
    assert(field.positions(-1).empty() && field.normalAndFoam(4).empty());
    assert(field.setHeading(359) && !field.setHeading(1));
}

// Independent direct sums on both sides of a strip boundary and on the
// wrap seam. Visit modes in natural order without the worker's permutation.
void stripEdges() {
    for(int n:{32,64,128,256}) {
        Settings s;
        s.resolution=n;
        s.rotation=37.f;
        float const angle=s.rotation*(std::numbers::pi_v<float>/180.f);
        float const c=std::cos(angle),sn=std::sin(angle);
        Ocean grid(s);
        constexpr float seconds=1.375f;
        assert(grid.update(seconds,false));
        for(int l=0;l<4;++l) {
            int const x[]={7,8,n-1,0},z[]={8,8,0,n-2};
            Sample expected[4]{};
            for(int j=0;j<n;++j) for(int i=0;i<n;++i) {
                auto const m=detail::mode(i,j,l,n,c,sn,s.turbulence);
                auto const bin=m.phase(m.turn(seconds*1.5f));
                for(int p=0;p<4;++p) {
                    double const a=2.*std::numbers::pi*((x[p]*i+z[p]*j)%n)/n;
                    double const cs=std::cos(a),ss=std::sin(a);
                    auto project=[&](Complex v){return v.r*cs+v.i*ss;};
                    expected[p]=expected[p]+Sample{project(bin.x),project(bin.y),project(bin.z)};
                }
            }
            for(int p=0;p<4;++p) {
                auto ref=expected[p]*((x[p]+z[p])%2 ? -1. : 1.);
                check(grid.positions(l)[z[p]*n+x[p]],ref.x,ref.y*vertical[l],ref.z);
            }
        }
    }
}

void channels() {
    Settings s;
    s.resolution=64;
    Ocean field(s);
    assert(field.update(1.125f));
    check(field.positions(2)[16*64+47],-.935941959,-.234350120,.844383257);
    for(int layer=0;layer<4;++layer) {
        Sample mean{};
        for(auto d:field.positions(layer)) {
            assert(std::isfinite(d.x) && std::isfinite(d.y) && std::isfinite(d.z));
            mean=mean+Sample{d.x,d.y,d.z};
        }
        check(mean*(1./4096),0,0,0,1.e-7);
        for(auto f:field.normalAndFoam(layer)) {
            assert(f.x>=0 && f.x<=1 && f.z>=0 && f.z<=1 && f.y>=0 && f.y<=1);
            assert(layer!=0 || f.y==0);
            assert(std::pow(f.x*2-1,2)+std::pow(f.z*2-1,2)<1.00001);
        }
    }
    auto const flat=detail::encode({},{},2,64,0,s);
    check(flat,.5,0,.5);
    auto const breaking=detail::encode({-2.f/192,0,0},{},2,64,0,s);
    assert(close(breaking.y,.035-.001*.9891));
    auto const small=detail::encode({-2.f/192,0,0},{},1,64,0,s);
    assert(close(small.y,.035*.25-.001*.9891));
    auto const aged=detail::encode({},{},2,64,.5f,s);
    assert(close(aged.y,.499*.9891));
    auto const p=field.vertex(-17,9,1,1,0);
    check(field.vertex(-17+600,9-600,1,1,0),p.x,p.y,p.z,1.e-10);
    check(field.vertex(-17,9,.5f,.5f,0),p.x*.25,p.y*.25,p.z*.25);
    check(field.vertex(-17,9,1,1,1000),0,0,0);
    check(field.vertex(-17,9,-1,1,0),0,0,0);
    check(field.contact(-17,9,0,1),0,0,0);
    check(field.contact(bad,9,.5f,1),0,0,0);
    Sample shifted{};
    for(int i=0;i<6;++i) shifted=field.vertex(-17-shifted.x,9-shifted.z,.75f,1,0);
    check(field.contact(-17,9,.75f,1),shifted.x,shifted.y,shifted.z,1.e-10);
    assert(!close(field.contact(-17,9,1,1).y,p.y));
}

void timing() {
    using ClockType=std::chrono::steady_clock;
    for(int n:{64,128,256}) {
        Settings s;
        s.resolution=n;
        auto const start=ClockType::now();
        Ocean field(s);
        auto const built=ClockType::now();
        assert(field.update(0));
        if(n==256) check(field.positions(3)[0],-.334244321,-.075339564,.475716515);
        auto const ready=ClockType::now();
        constexpr int count=5;
        for(int i=1;i<=count;++i) assert(field.update(float(i)/20));
        auto const done=ClockType::now();
        double sum=0.;
        for(int i=0;i<1000;++i) sum+=field.contact(i*.1,-i*.023,.9375f,1.72f).y;
        auto const end=ClockType::now();
        assert(std::isfinite(sum));
        auto ms=[](auto elapsed){return std::chrono::duration<double,std::milli>(elapsed).count();};
        std::printf("%d x 4, init %.2f ms, update %.2f ms, 1000 contacts %.2f ms (checksum %.4f)\n",
                    n,ms(built-start),ms(done-ready)/count,ms(end-done),sum);
    }
}
}
int main() {
    settings();
    frequencies();
    stripEdges();
    channels();
    timing();
    std::puts("FFT settings, directions, direct Fourier sums, normals, foam and contacts passed.");
}
