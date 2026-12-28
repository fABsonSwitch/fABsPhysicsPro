#pragma once
#include "PhysicsBindings.h"
#include <chrono>
#include <filesystem>

class Level;
namespace physics_pro::controls {
void start(std::filesystem::path const& directory,int grab,bool blocks);
bool stop();
void reset();
bool poll(::Level&);
void apply(Keys const&);
int takeGrab();
bool grabAvailable();
bool keysAvailable();
bool menuAvailable();
bool hudAvailable();
bool guiAvailable();
void resetGui();
void menuReady(bool);
bool debugEnabled();
void setDebug(bool);

struct Tick {
    using Clock=std::chrono::steady_clock;
    bool const active=debugEnabled();
    Clock::time_point const start=active?Clock::now():Clock::time_point{};
    Clock::time_point beginTime{};
    Sample sample;
    void begin() {if(active) beginTime=Clock::now();}
    void end(Part part) {
        if(active) sample.ms[part]=std::chrono::duration<double,std::milli>(Clock::now()-beginTime).count();
    }
    ~Tick();
};
}
