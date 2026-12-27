#pragma once
#include "BlockDebris.h"
#include "BlockDebrisSound.h"

namespace physics_pro::debris::effects {
// The ordinal is private to this adapter. The persisted form uses Java IDs.
enum class Kind {
    None,Lava,Poof,ReversePortal,Splash,Smoke,WhiteSmoke,LargeSmoke,Flame,BlueFlame,
    Bubble,Crit,Heart,Portal,DripWater,DripLava,DripHoney,VillagerAngry,VillagerHappy,
    Enchant,Note,Witch,EndRod,DragonBreath,Spit,Totem,Ink,Slime,Snowball,Campfire,
    CampfireTall,Soul,Snowflake,SculkSoul,CherryLeaves,DustPlume,ElectricSpark,
    SporeBlossom,Mycelium,Explosion,ExplosionEmitter
};
inline Kind particle(std::string_view id) {
    static constexpr std::pair<std::string_view,Kind> table[]={
        {"lava",Kind::Lava},{"poof",Kind::Poof},{"reverse_portal",Kind::ReversePortal},
        {"splash",Kind::Splash},{"smoke",Kind::Smoke},{"white_smoke",Kind::WhiteSmoke},
        {"large_smoke",Kind::LargeSmoke},{"flame",Kind::Flame},{"soul_fire_flame",Kind::BlueFlame},
        {"bubble",Kind::Bubble},{"crit",Kind::Crit},{"heart",Kind::Heart},{"portal",Kind::Portal},
        {"dripping_water",Kind::DripWater},{"dripping_lava",Kind::DripLava},{"dripping_honey",Kind::DripHoney},
        {"angry_villager",Kind::VillagerAngry},{"happy_villager",Kind::VillagerHappy},
        {"enchant",Kind::Enchant},{"note",Kind::Note},{"witch",Kind::Witch},{"end_rod",Kind::EndRod},
        {"dragon_breath",Kind::DragonBreath},{"spit",Kind::Spit},{"totem_of_undying",Kind::Totem},
        {"squid_ink",Kind::Ink},{"item_slime",Kind::Slime},{"item_snowball",Kind::Snowball},
        {"campfire_cosy_smoke",Kind::Campfire},{"campfire_signal_smoke",Kind::CampfireTall},
        {"soul",Kind::Soul},{"snowflake",Kind::Snowflake},{"sculk_soul",Kind::SculkSoul},
        {"cherry_leaves",Kind::CherryLeaves},{"dust_plume",Kind::DustPlume},
        {"electric_spark",Kind::ElectricSpark},{"spore_blossom_air",Kind::SporeBlossom},
        {"mycelium",Kind::Mycelium},{"explosion",Kind::Explosion},{"explosion_emitter",Kind::ExplosionEmitter}
    };
    if(!id.starts_with("minecraft:")) return Kind::None;
    id.remove_prefix(10);
    for(auto [key,kind]:table) if(id==key) return kind;
    return Kind::None;
}

// Only return static names. Delayed cues must outlive a settings swap.
inline char const* soundEvent(std::string_view id) {
    static constexpr std::pair<std::string_view,char const*> table[]={
        {"block.lava.extinguish","random.fizz"},{"block.fire.extinguish","random.fizz"},
        {"entity.fox.sniff","mob.fox.ambient"},{"block.portal.ambient","portal.portal"},
        {"entity.dolphin.splash","mob.dolphin.splash"},{"entity.generic.splash","random.splash"},
        {"entity.generic.explode","random.explode"},{"entity.player.levelup","random.levelup"},
        {"entity.item.pickup","random.pop"},{"block.glass.break","random.glass"},
        {"block.lava.pop","liquid.lavapop"},{"block.lava.ambient","liquid.lava"},
        {"block.portal.travel","portal.travel"},{"block.anvil.land","random.anvil_land"},
        {"block.anvil.use","random.anvil_use"},{"entity.arrow.hit","random.bowhit"},
        {"ui.button.click","random.click"},{"entity.fox.ambient","mob.fox.ambient"}
    };
    if(!id.starts_with("minecraft:")) return nullptr;
    id.remove_prefix(10);
    for(auto [key,event]:table) if(id==key) return event;
    return nullptr;
}
struct Row {
    Kind kind=Kind::Smoke;
    unsigned amount=1;
    double spread=.2,chance=1;
    Vec velocity{};
    float volume=.1f;
    char const* event=nullptr;
};
struct Stats {
    uint64_t bodies{},rows{},passed{},unsupported{},particles{},limited{},delayed{},played{},unavailable{};
};
struct Sample {Kind kind; Vec point,velocity;};

// One timeline per client. Particle submissions are deferred until the solver
// leaves its body loop. Only value types and static event names survive the tick.
class Timeline {
    struct Sound {char const* event;sound::Cue cue;unsigned remaining;};
    std::vector<Sample> particles;
    std::vector<Sound> sounds;
    Vec camera{};
    uintptr_t dimension{};
    size_t work{},added{};
public:
    static constexpr size_t maxRows=2048,maxParticles=1024,maxCues=32,maxPending=256;
    Stats stats{};
    Random rng{0xa46ceb39u};
    void reset() {
        particles.clear();sounds.clear();dimension=0;
    }
    void begin(Vec listener,uintptr_t scene) {
        if(!scene || !listener.valid()) {reset();return;}
        if(scene!=dimension) reset();
        camera=listener;
        dimension=scene;
        work=added=0;
        particles.clear();
        for(auto& s:sounds) if(s.remaining) --s.remaining;
    }
    template<class Unit>
    void spawn(Vec p,std::span<Row const> rows,Unit&& unit) {
        if(!dimension || !p.valid() || rows.empty()) return;
        ++stats.bodies;
        for(auto const& row:rows) {
            if(work>=maxRows) {++stats.limited;break;}
            ++work;
            ++stats.rows;
            if(row.kind==Kind::None) {++stats.unsupported;continue;}
            if(!(unit()<row.chance)) continue;
            ++stats.passed;
            auto const count=std::min<size_t>(row.amount,maxParticles-particles.size());
            stats.limited+=row.amount-count;
            auto axis=[&](double center) {return center+unit()*row.spread-row.spread*.5;};
            for(size_t i=0;i<count;++i)
                particles.push_back({row.kind,{axis(p.x),axis(p.y),axis(p.z)},row.velocity});
            if(row.event) {
                auto pitch=.85f+float(unit())*.3f;
                if(!(row.volume>0)) continue;
                auto delay=sound::delayTicks(p,camera);
                if(!delay || added>=maxCues || sounds.size()>=maxPending) {++stats.limited;continue;}
                ++added;
                if(*delay) ++stats.delayed;
                sounds.push_back({row.event,{p,0,row.volume,pitch},*delay});
            }
        }
    }
    template<class Backend> void flush(Backend& sink) {
        for(auto const& sample:particles) {sink.emit(sample);++stats.particles;}
        particles.clear();
        size_t keep=0;
        for(auto const& s:sounds) {
            if(s.remaining) {sounds[keep++]=s;continue;}
            if(sink.play(s.event,s.cue)) ++stats.played;
            else ++stats.unavailable;
        }
        sounds.resize(keep);
    }
};

template<class Rules>
struct Listener final : StepEvents {
    Timeline& output;
    Rules const& rules;
    StepEvents& next;
    Listener(Timeline& line,Rules const& book,StepEvents& downstream)
        :output(line),rules(book),next(downstream) {}
    void expired(Body const& b) override {
        if(!b.transientParticle && !rules.effects.empty()) {
            auto const id=rules.animationId(b.name);
            if(auto it=rules.effects.find(id);id!=-1 && it!=rules.effects.end())
                output.spawn(b.position,it->second,[&]{return output.rng.unit();});
        }
        next.expired(b);
    }
    void drive(std::span<Body> bodies,double dt) override {next.drive(bodies,dt);}
    void contact(Body& a,Body* b,Vec p,Vec impulse,double force) override {next.contact(a,b,p,impulse,force);}
    void finishStep() override {next.finishStep();}
};
}
