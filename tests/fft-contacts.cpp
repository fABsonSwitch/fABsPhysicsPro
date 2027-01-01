#include "FftContacts.h"
#include "OceanTag.h"
#include "RippleBridge.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <sstream>
using namespace physics_pro;
static std::string tag(uint32_t side,float degrees=122.f) {
    std::string s="FPP-ripples";
    auto append=[&](auto v){s.append(reinterpret_cast<char*>(&v),sizeof(v));};
    append(int32_t(608));append(int32_t(-3552));append(degrees);append(side);
    return s+"fABsPhysicsPro/Bliss-fft-v1";
}
static bool check(std::string const& s,ExportedOcean& output) {
    std::istringstream stream(s);
    return readOceanTag(stream,output);
}
int main() {
    using namespace std::chrono_literals;
    ExportedOcean pack;
    assert(!check("",pack) && !check(tag(63),pack) && !check(tag(128,NAN),pack));
    assert(!check(tag(64,-1),pack) && !check(tag(512),pack));
    assert(check(tag(128),pack) && pack.originX==608 && pack.originZ==-3552 &&
        pack.fftSide==128 && pack.ripples && pack.heading==122.f);
    assert(!pack.relay && !pack.liquid && !pack.windHeading && !pack.triangles);
    assert(check("FPP-tris-v2FPP-liquidFPP-layeredFPP-ripplesFPP-wind"+tag(128).substr(11),pack)
        && pack.relay && pack.windHeading && pack.triangles && pack.liquid);
    assert(check("FPP-tris-v1"+tag(128),pack) && !pack.triangles);
    assert(!check("FPP-wind"+tag(128).substr(11),pack));
    assert(!pack.phaseSignal);
    assert(!check("FPP-sync"+tag(128).substr(11),pack));
    assert(check("FPP-layeredFPP-ripplesFPP-windFPP-sync"+tag(256).substr(11),pack)
        && pack.phaseSignal && pack.windHeading && pack.relay && !pack.pauseSignal);
    assert(!check("FPP-ripplesFPP-windFPP-syncFPP-tune1"+tag(256).substr(11),pack));
    assert(check("FPP-ripplesFPP-windFPP-syncFPP-holdFPP-tune1"+tag(256).substr(11),pack) && pack.controls);
    assert(check(tag(64),pack) && !pack.controls);
    assert(!check("FPP-ripplesFPP-windFPP-hold"+tag(256).substr(11),pack));
    assert(check("FPP-layeredFPP-ripplesFPP-windFPP-syncFPP-hold"+tag(256).substr(11),pack)
        && pack.phaseSignal && pack.windHeading && pack.relay && pack.pauseSignal);
    auto const hold=ripple::pauseMarker();
    assert(std::round(hold.a*255)==251 && std::round(hold.b*255)==128 && std::round(hold.g*255)==140);
    for(double t : {0.,.0385,521.2345,4095.99,4096.,98765.4,524287.75}) {
        for(bool enabled : {false,true}) {
            auto const p=ripple::phaseMarker(t,enabled);
            assert(p && int(std::round(p->a*255))==(enabled?253:252));
            double const decoded=(p->u*.5+p->v*512.+(std::round(p->b*255)-128)*1048576.)/256.;
            assert(std::abs(t-decoded)<1./256.);
        }
    }
    assert(!ripple::phaseMarker(-1,true) && !ripple::phaseMarker(NAN,false) && !ripple::phaseMarker(524288.,true));
    for(int i=0;i<36000;++i) {
        float const input=float(i)/100.f;
        ripple::WindMarker const wind(input);
        auto const m=wind.packet();
        assert(m.u>=0 && m.v>=0 && m.u<=2046 && m.v<=2046);
        assert((m.u*.5f+m.v*512.f)*(360.f/1048576.f)==wind.degrees());
        assert(std::abs(input-wind.degrees())<.00021f);
    }
    assert(check("FPP-liquidFPP-layered"+tag(128),pack) && pack.relay && pack.ripples && pack.liquid);
    assert(check("FPP-liquid"+tag(64),pack) && !pack.relay && pack.ripples && pack.liquid);
    assert(check("FPP-liquid"+tag(64).substr(11),pack) && !pack.relay && !pack.ripples && pack.liquid);
    assert(check("FPP-liquidX"+tag(64),pack) && !pack.liquid);
    assert(check("FPP-layered"+tag(128),pack) && pack.relay && pack.ripples);
    assert(check("FPP-layered"+tag(128).substr(11),pack) && !pack.relay && !pack.ripples);
    assert(check(tag(256).substr(11),pack) && !pack.ripples);
    assert(check(std::string(8,0)+"fABsPhysicsPro/Bliss-depth-v2",pack) && pack.tickClock &&
        !pack.fftSide && !pack.ripples);
    auto const classic=std::string("FPP-ripples")+std::string(8,0)+"fABsPhysicsPro/Bliss-depth-v2";
    assert(check(classic,pack) && pack.ripples && !pack.fftSide && !pack.relay);
    assert(check("FPP-layered"+classic,pack) && pack.ripples && pack.relay);
    assert(check("fABsPhysicsPro/Bliss-depth-v1",pack) && !pack.tickClock);
    fft::Settings settings;
    settings.resolution=64;
    fft::Frame retained{};
    FppWavePointV1 point{615.,63.,-3551.,608,-3552,62,.9375f};
    {
        fft::Contacts worker(settings);
        auto current=[&](int tick,uint64_t serial) {
            auto frame=worker.advance(tick,.75f,1.f);
            assert(frame.active && std::isfinite(frame.height(point)));
            for(int i=0;i<1000 && frame.serial<serial;++i) {
                std::this_thread::sleep_for(1ms);
                frame=worker.advance(tick,.75f,1.f);
            }
            assert(!worker.unavailable() && frame.serial==serial);
            return frame;
        };
        retained=current(23999,1);
        auto const original=retained.height(point);
        fft::Ocean reference(settings);
        assert(reference.update(float(retained.clock.seconds)));
        assert(std::abs(original-reference.contact(7,1,.9375f,retained.clock.amplitude()).y)<1.e-7);
        for(int i=0;i<9;i++) {
            auto view=current(i,i+2);
            assert(view.clock.seconds>retained.clock.seconds);
            assert(retained.height(point)==original);
            assert(reference.update(float(view.clock.seconds)));
            assert(std::abs(view.height(point)-reference.contact(7,1,.9375f,view.clock.amplitude()).y)<1.e-7);
        }
    }
    assert(std::isfinite(retained.height(point)));
    FppWaveSampleV1 contact{};
    auto height=[&](double x,double z){auto p=point;p.x+=x;p.z+=z;return retained.height(p);};
    point.y=61.5;
    assert(fft::contact(retained,point,13.f,{}, {},contact,true));
    assert(contact.contact==FPP_WAVE_INSIDE);
    assert(contact.force_x==height(-.5,0)-height(.5,0));
    assert(contact.force_z==height(0,-.5)-height(0,.5));
    assert(contact.force_y==(point.y>62.+8./9.+height(0,0) ? -1. : 0.));
    point.y=68;
    assert(fft::contact(retained,point,13.f,{}, {},contact,true));
    assert(contact.contact==FPP_WAVE_AIR);
    point.y=70;
    assert(fft::contact(retained,point,13.f,{}, {},contact,true));
    assert(contact.contact==FPP_WAVE_OUTSIDE);
    {
        WaveControls frozen{};
        frozen.speed=0;
        fft::Contacts worker(settings,frozen);
        auto waitFor=[&](int tick,uint64_t serial,float rain) {
            auto frame=worker.advance(tick,rain,rain);
            for(int i=0;i<1000 && frame.serial<serial;++i) {
                std::this_thread::sleep_for(1ms);
                frame=worker.advance(tick,rain,rain);
            }
            assert(frame.grid && frame.serial==serial);
            return frame;
        };
        auto clear=waitFor(1000,1,0);
        auto storm=waitFor(1030,2,1);
        assert(storm.clock.seconds==clear.clock.seconds);
        assert(storm.grid==clear.grid);
        assert(storm.clock.amplitude()!=clear.clock.amplitude());
    }
    std::cout<<"FFT tags, contact worker, midnight wrap, frozen phase, retained grids and teardown passed\n";
}
