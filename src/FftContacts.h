#pragma once
#include "FftOcean.h"
#include "SurfaceClock.h"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace physics_pro::fft {
// Published once per client tick. All contact queries in that tick use the same grid.
struct Frame {
    std::shared_ptr<Ocean const> grid;
    Settings settings{};
    Clock clock{};
    uint64_t serial{};
    bool active{};

    double height(FppWavePointV1 const& p) const {
        double const x=p.x-p.anchor_x,z=p.z-p.anchor_z;
        return grid ? grid->contact(x,z,p.weight,clock.amplitude()).y :
                      fallback(settings,clock.seconds,x,z,p.weight,clock.amplitude()).y;
    }
};
inline bool contact(Frame const& frame,FppWavePointV1 const& p,float amplitude,
                    FppWaveApiV1 const& api,FppWaveStateV1 const& state,FppWaveSampleV1& value,bool forces=false) {
    if(!frame.active) return api.sample(&state,&p,&value)!=0;
    double const distance=std::abs(p.y-p.layer_y);
    value={};
    if(distance>amplitude*0.5) return true;
    double const width=std::max(1.,amplitude*0.5-1.);
    value.height=frame.height(p);
    double const warp=1.-std::clamp(distance-1.,0.,width)/width;
    value.offset=value.height*warp;
    if(forces) {
        double const still=p.layer_y+8./9.;
        double const surface=still+value.height;
        if(p.y>still && p.y>surface) value.contact=FPP_WAVE_AIR;
        else {
            // ProxyOceanLayer uses the same weight at all four half-block taps.
            auto height=[&](double x,double z) {auto q=p;q.x+=x;q.z+=z;return frame.height(q);};
            value.normal_x=height(-.5,0)-height(.5,0);
            value.normal_z=height(0,-.5)-height(0,.5);
            value.normal_y=1.;
            value.force_x=value.normal_x*warp;
            value.force_z=value.normal_z*warp;
            value.force_y=p.y>=still ? 1. : (p.y>surface ? -1. : 0.);
            if(!std::isfinite(value.force_x) || !std::isfinite(value.force_z)) return false;
            value.contact=FPP_WAVE_INSIDE;
        }
    }
    return std::isfinite(value.height);
}

// Only numerical data crosses this boundary. Late requests are superseded,
// and readers never wait on a transform or retain engine pointers.
class Contacts {
    Settings settings;
    WaveControls const waves;
    Clock clock{};
    int previous=-1;
    unsigned age{};
    std::mutex guard;
    std::condition_variable changed;
    uint64_t requested{};
    Clock next{};
    Frame complete{};
    bool exiting{};
    std::atomic_bool failed{};
    std::thread worker;

    void run() noexcept {
        try {
            uint64_t last=0;
            std::array<std::shared_ptr<Ocean>,3> slots{};
            std::shared_ptr<Ocean> current;
            float phase{};
            for(;;) {
                Clock time;
                {
                    std::unique_lock lock(guard);
                    changed.wait(lock,[&]{return exiting || requested!=last;});
                    if(exiting) return;
                    last=requested;
                    time=next;
                }
                // Frozen waves keep their phase. Amplitude lives in the clock,
                // so the published grid is still the exact answer.
                if(current && float(time.seconds)==phase) {
                    std::lock_guard lock(guard);
                    complete={current,settings,time,last,true};
                    continue;
                }
                auto const free=std::find_if(slots.begin(),slots.end(),
                    [](auto const& slot){return !slot || slot.use_count()==1;});
                if(free==slots.end()) continue;
                // Later grids copy the first and share its spectrum.
                if(!*free) *free=current ? std::make_shared<Ocean>(*current) : std::make_shared<Ocean>(settings);
                if(!(*free)->update(float(time.seconds),false)) continue;
                current=*free;
                phase=float(time.seconds);
                std::lock_guard lock(guard);
                complete={current,settings,time,last,true};
            }
        } catch(...) {
            failed=true;
        }
    }
public:
    explicit Contacts(Settings config,WaveControls controls={}):settings(config),waves(controls),worker([this]{run();}) {}
    Contacts(Contacts const&)=delete;
    Contacts& operator=(Contacts const&)=delete;
    ~Contacts() {
        {
            std::lock_guard lock(guard);
            exiting=true;
        }
        changed.notify_one();
        worker.join();
    }
    bool unavailable() const {return failed.load();}
    // Tick thread only. A completed contact grid may lag the clock by a tick.
    double simulationTime() const {return clock.seconds;}
    double phasePerTick() const {return .05*clock.speed*double(.77f)*waves.speed;}
    Frame advance(int gameTime,float rain,float thunder,Clock const* replayClock=nullptr) {
        int const now=(gameTime%24000+24000)%24000;
        bool const reset=previous<0 || (age<4 && previous<4 && now>20);
        if(replayClock) clock=*replayClock;
        else if(reset) {
            clock={};
            clock.seconds=now*0.0385;
        } else {
            float const weather=waves.weather(std::clamp(rain,0.f,1.f),std::clamp(thunder,0.f,1.f));
            for(int i=SurfaceClock::elapsed(now,previous);i>0;--i) clock.advance(.05,weather,waves.speed);
        }
        std::lock_guard lock(guard);
        if(now!=previous) {
            previous=now;
            if(age<4) ++age;
            next=clock;
            ++requested;
            changed.notify_one();
        }
        // Discard grids from the initial placeholder time or a stalled worker.
        // Faster waves cover more phase per tick, so keep the same lag in ticks.
        if(complete.active && std::abs(complete.clock.seconds-clock.seconds)<.20*std::max(1.f,waves.speed)) return complete;
        return {nullptr,settings,clock,0,true};
    }
};
}
