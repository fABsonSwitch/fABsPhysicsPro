#pragma once
#include "BlockDebris.h"
#include "BlockDebrisSound.h"
#include <chrono>

namespace physics_pro::debris::sound {
// One instance per debris world. No world, body or engine pointer is kept
// between callbacks. Backend::hit supplies an optional event name. An empty
// string denotes a known set with no hit event, distinct from an unknown set.
struct SoundStats {
    uint64_t crossings{},lookups{},played{},missing{},limited{},unavailable{},silent{};
};
template<class Backend>
class Feedback : public StepEvents {
    using Key=std::pair<uint64_t,uint64_t>;
    static constexpr size_t cap=16384;
    std::vector<Key> previous,current;
    Contacts callback;
    Random pitch{0xFA843287u};
    uint64_t now{};
    float volume{};
    bool busy{};
public:
    Backend backend{};
    SoundStats stats{};
    void reset() {
        previous.clear();current.clear();
        callback=Contacts{};
        busy=false;volume=0;now=0;
    }
    // Call once before advancing the world, even when muting. Wall clock
    // governs actor cooldown, simulation steps govern the one-cue budget.
    void begin(float soundVolume=1.f,uint64_t timestamp=uint64_t(std::chrono::duration_cast<
               std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count())) {
        volume=soundVolume>=.01f && soundVolume<=2.f ? soundVolume : 0.f;
        now=timestamp;
    }
    void contact(Body& a,Body* b,Vec p,Vec impulse,double force) override {
        if(!(force>threshold) || !std::isfinite(force) || !p.valid() || !impulse.valid()) return;
        Key id{a.id,b?b->id:0};
        if(id.second>id.first) std::swap(id.first,id.second);
        if(current.size()>=cap) {++stats.limited;return;}
        current.push_back(id);
        // Each contact pair and each body/terrain manifold is emitted once.
        if(std::binary_search(previous.begin(),previous.end(),id)) return;
        ++stats.crossings;
        if(busy || volume==0 || impulse.sq()<=.00002) return;
        std::optional<std::string> name;
        bool silent=false;
        auto source=[&](Body* body) {
            Source s;
            if(!body) return s;
            s.last=body->lastSoundNs;
            if(!silent && !name && now>s.last && now-s.last>cooldownNs) {
                auto material=blockMaterial(body->id,body->name);
                if(!material.hit) {
                    silent=true;
                    s.sound=material;
                    return s;
                }
                ++stats.lookups;
                name=backend.hit(*body);
                if(name) {
                    material.hit=!name->empty();
                    s.sound=material;
                }
            }
            return s;
        };
        auto first=source(&a),second=source(b);
        // Cast only the local contact point to float, matching the Java
        // callback even at large world coordinates.
        Vec const offset{std::floor(p.x),std::floor(p.y),std::floor(p.z)};
        Point const point{impulse,p-offset};
        auto cue=callback.contact(true,{&point,1},&first,b?&second:nullptr,now,volume,float(pitch.unit()),offset);
        if(silent) ++stats.silent;
        else if((first.last!=a.lastSoundNs || (b && second.last!=b->lastSoundNs)) &&
                (!name || name->empty())) ++stats.missing;
        a.lastSoundNs=first.last;
        if(b) b->lastSoundNs=second.last;
        if(cue && name) {
            busy=true;
            if(backend.play(*name,*cue)) ++stats.played;
            else ++stats.unavailable;
        }
    }
    void finishStep() override {
        callback.finishStep();
        busy=false;
        std::sort(current.begin(),current.end());
        previous.swap(current);
        current.clear();
    }
};
}
