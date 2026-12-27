#include "Leads.h"
#include "Rope.h"
#include "BlockDebrisWindClient.h"
#include "BlockDebrisClient.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/world/phys/rope/RopePoint.h"
#include "mc/world/phys/rope/Rope.h"
#include "mc/world/phys/rope/RopeSystem.h"
#include "mc/legacy/ActorRuntimeID.h"
#include <map>
#include <shared_mutex>

namespace physics_pro::leads {
namespace {
using namespace rope;
Settings options;
struct Cable {
    Line line;
    Endpoints previous;
    bool seen{};
};
std::map<uint64_t,Cable> lines;
Dimension* activeDimension{};
debris::native::Terrain terrain;
struct Stats {uint64_t seen{},systems{},busy{},unready{},samples{},steps{},changed{},hits{},skipped{};} stats;
Vec vec(Vec3 const& p){return {p.x,p.y,p.z};}
Vec3 native(Vec p){return {float(p.x),float(p.y),float(p.z)};}
Endpoints pins(RopePoints const& points) {
    auto const& first=points.mPoints->front();
    auto const& last=(*points.mPoints)[size_t(points.mSize)-1];
    return {vec(*first.mOldPos)+vec(*first.mToNewPos),vec(*last.mOldPos)+vec(*last.mToNewPos)};
}
bool ready(RopePoints const& points) {
    return points.mSize>=3 && points.mSize<=256 && points.mSize<=points.mPoints->size();
}
Vec sample(Line const& line,double t,double partial) {
    auto const u=t*double(line.size()-1);
    size_t i=std::min(line.size()-2,size_t(u));
    auto const a=*line.position(i,partial);
    return a+(*line.position(i+1,partial)-a)*(u-i);
}
}
void setup(bool enabled,double length){options.leashPhysics=enabled;options.leashLength=length;}
bool active(){return options.leashPhysics;}
void reset(){
    if(stats.seen)ll::mod::NativeMod::current()->getLogger().info(
        "Leads seen {} systems {} busy {} pending {} samples {} steps {} changed {} contacts {} skipped {}",
        stats.seen,stats.systems,stats.busy,stats.unready,stats.samples,stats.steps,stats.changed,stats.hits,stats.skipped);
    stats={};activeDimension=nullptr;lines.clear();
}
void tick(LocalPlayer& player,Dimension* dimension,WeatherConfig const& config,WindDomain& field,std::span<Actor* const> actors) {
    if(dimension!=activeDimension){reset();activeDimension=dimension;}
    if(!dimension)return;
    for(auto& [id,cable]:lines)cable.seen=false;
    auto scene=terrain.begin(dimension->getBlockSourceFromMainChunkSource());
    debris::wind::Reader wind(player,dimension,config,field);
    for(auto* actor:actors) {
        if(!actor || !actor->mLeashRopeSystem.get() || !actor->hasRuntimeID() || !actor->isLeashed() || &actor->getDimension()!=dimension)continue;
        ++stats.seen;
        auto system=actor->mLeashRopeSystem.get();
        if(!system)continue;
        ++stats.systems;
        Endpoints ends;
        {
            std::shared_lock lock(system->mRenderMutex.get(),std::try_to_lock);
            if(!lock){++stats.busy;continue;}
            if(system->mRopes->size()!=1){++stats.unready;continue;}
            auto const& render=*system->mRopes->front().mRenderPoints;
            if(!ready(render)){++stats.unready;continue;}
            ends=pins(render);
            auto here=vec(actor->getPosition());
            if(++stats.samples==10)ll::mod::NativeMod::current()->getLogger().info(
                "Lead render points {} pin distances {} {} span {}",uint64_t(render.mSize),
                std::sqrt((here-ends.start).sq()),std::sqrt((here-ends.end).sq()),std::sqrt((ends.start-ends.end).sq()));
            if(!ends.valid() || std::min((here-ends.start).sq(),(here-ends.end).sq())>16. ||
               (ends.start-ends.end).sq()>256.){++stats.skipped;continue;}
        }
        auto const id=uint64_t(actor->getRuntimeID().rawID);
        if(lines.size()>=64 && !lines.contains(id))continue;
        auto& cable=lines[id];
        if(!cable.line.size() || (ends.start-cable.previous.start).sq()>9. || (ends.end-cable.previous.end).sq()>9.) {
            if(!cable.line.initialize(Kind::Leash,ends,options))continue;
        }
        cable.previous=ends;
        Environment env;
        std::vector<Box> boxes;
        if(auto area=cable.line.queryBounds()) {
            if(scene.visit(*area,[&](Box box){if(boxes.size()<8192)boxes.push_back(box);}))env.world=boxes;
        }
        if(auto weather=wind.state()) {
            auto at=ends.start;
            auto d=wind.direction(int(std::floor(at.x)),int(std::floor(at.y)),int(std::floor(at.z)));
            env.windDirection={d.x,0,d.z};env.windStrength=weather->physicalStrength;
        }
        if(!cable.line.step(ends,env))continue;
        ++stats.steps;cable.seen=true;stats.hits+=cable.line.contacts();
        // Only update existing render samples. Physics nodes, cut state, pins,
        // length and the owning gameplay component stay with the engine.
        std::unique_lock lock(system->mRenderMutex.get(),std::try_to_lock);
        if(!lock){++stats.busy;continue;}
        if(system->mRopes->size()!=1)continue;
        auto& render=*system->mRopes->front().mRenderPoints;
        if(!ready(render))continue;
        auto current=pins(render);
        if((current.start-ends.start).sq()>1.e-8 || (current.end-ends.end).sq()>1.e-8)continue;
        size_t n=render.mSize;
        for(size_t i=1;i+1<n;++i) {
            auto& point=(*render.mPoints)[i];
            double t=double(i)/(n-1);
            auto old=sample(cable.line,t,0.);
            point.mOldPos.get()=native(old);
            point.mToNewPos.get()=native(sample(cable.line,t,1.)-old);
        }
        ++stats.changed;
    }
    std::erase_if(lines,[](auto const& item){return !item.second.seen;});
}
}
