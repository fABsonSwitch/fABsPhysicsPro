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
    uint64_t delayed{},discarded{},delivered{},delayedTicks{},muted{};
    float peakGain{};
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
    struct Pending {std::string event;Cue cue;unsigned ticks;};
    std::vector<Pending> pending;
    uintptr_t dimension{};
    Vec camera{};
    static uint64_t nanos() {
        return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    void play(std::string const& event,Cue const& cue) {
        if(backend.play(event,cue)) {
            ++stats.played;
            stats.peakGain=std::max(stats.peakGain,cue.volume);
        }
        else ++stats.unavailable;
    }
    void discard() {
        stats.discarded+=pending.size();
        pending.clear();
    }
public:
    Backend backend{};
    SoundStats stats{};
    void reset() {
        previous.clear();current.clear();
        discard();dimension=0;
        callback=Contacts{};
        busy=false;volume=0;now=0;
    }
    // Call once before advancing the world, even when muting. Wall clock
    // governs actor cooldown, simulation steps govern the one-cue budget.
    void begin(float soundVolume=1.f,uint64_t timestamp=nanos()) {
        if(dimension) reset();
        volume=soundVolume>=.01f && soundVolume<=2.f ? soundVolume : 0.f;
        now=timestamp;
    }
    // Call instead of begin() once per client level tick. Do not tick the
    // pending queue on physics substeps or change the original cue in flight.
    void beginAt(Vec listener,uintptr_t scene,float soundVolume=1.f,uint64_t timestamp=nanos()) {
        if(!scene || !listener.valid()) {reset();return;}
        if(scene!=dimension) reset();
        dimension=scene;
        camera=listener;
        volume=soundVolume>=.01f && soundVolume<=2.f ? soundVolume : 0.f;
        now=timestamp;
        if(volume==0) {discard();return;}
        size_t keep=0;
        for(size_t i=0;i<pending.size();++i) {
            auto& queued=pending[i];
            ++stats.delayedTicks;
            if(--queued.ticks==0) {
                ++stats.delivered;
                play(queued.event,queued.cue);
            }
            else {
                if(keep!=i) pending[keep]=std::move(queued);
                ++keep;
            }
        }
        pending.resize(keep);
    }
    size_t queued() const {return pending.size();}
    void contact(Body& a,Body* b,Vec p,Vec impulse,double force) override {
        if(!(force>threshold) || !std::isfinite(force) || !p.valid() || !impulse.valid()) return;
        Key id{a.id,b?b->id:0};
        if(id.second>id.first) std::swap(id.first,id.second);
        if(current.size()>=cap) {++stats.limited;return;}
        current.push_back(id);
        // Each contact pair and each body/terrain manifold is emitted once.
        if(std::binary_search(previous.begin(),previous.end(),id)) return;
        ++stats.crossings;
        auto const strength=impulseSquared(impulse);
        if(busy || !std::isfinite(strength) || strength<=.00002) return;
        if(volume==0) {++stats.muted;return;}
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
        float const sample=name && !name->empty() ? float(pitch.unit()) : 0.f;
        auto cue=callback.contact(true,{&point,1},&first,b?&second:nullptr,now,volume,sample,offset);
        if(silent) ++stats.silent;
        else if((first.last!=a.lastSoundNs || (b && second.last!=b->lastSoundNs)) &&
                (!name || name->empty())) ++stats.missing;
        a.lastSoundNs=first.last;
        if(b) b->lastSoundNs=second.last;
        if(cue && name) {
            busy=true;
            auto const wait=dimension ? delayTicks(cue->position,camera) : std::optional<unsigned>{0u};
            if(!wait) {++stats.discarded;return;}
            if(!*wait) play(*name,*cue);
            else if(pending.size()<256) {
                pending.push_back({std::move(*name),*cue,*wait});
                ++stats.delayed;
            } else ++stats.limited;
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
