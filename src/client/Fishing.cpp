#include "Fishing.h"
#include "Rope.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisWindClient.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/SupplementaryFieldAutoGenerationMode.h"
#include "mc/deps/minecraft_renderer/renderer/Mesh.h"
#include "mc/deps/minecraft_renderer/renderer/MeshData.h"
#include "mc/world/actor/ActorType.h"
#include "mc/legacy/ActorRuntimeID.h"
#include <atomic>

namespace physics_pro::fishing {
namespace {
using namespace rope;
std::atomic_bool enabled{},cast{};
std::mutex guard;
Settings options;
Line sim;
debris::native::Terrain terrain;
uint64_t tracked{},ticks{},draws{},matched{},contacts{};
Dimension* current{};
Vec relative,measured;
bool measuredValid{};
std::array<Vec,17> offsets{};
Vec vec(auto const& v){return {v.x,v.y,v.z};}
LL_TYPE_INSTANCE_HOOK(CastMesh,ll::memory::HookPriority::Normal,Tessellator,&Tessellator::end,mce::Mesh,
    Tessellator::UploadMode upload,std::string_view name,SupplementaryFieldAutoGenerationMode extra) {
    if(cast && mMeshData->mMode==mce::PrimitiveMode::LineStrip &&
       mMeshData->mPositions->size()==17 && name=="Untagged Tessellator Mesh") {
        auto& points=*mMeshData->mPositions;
        std::lock_guard lock(guard);
        auto delta=vec(points.front())-vec(points.back());
        bool reverse=(relative+delta).sq()<(relative-delta).sq();
        Vec span=reverse?delta*(-1.):delta;
        auto error=(relative-span).sq();
        ++draws;
        // Only replace the local cast. Leave outlines and other mods' lines
        // alone even if they happen to have the same vertex count.
        bool own=cast && error<3.24 && relative.sq()>1.;
        for(size_t i=1;i<16 && own;++i) {
            auto diff=vec(points[i])-vec(points.back())-delta*(1.-double(i)/16.);
            own=diff.x*diff.x+diff.z*diff.z<.0001 && std::abs(diff.y)<32.;
        }
        if(own) {
            ++matched;measured=span;measuredValid=true;
            auto const start=vec(reverse?points.front():points.back());
            for(size_t i=1;i<16;++i) {
                auto p=start+span*(double(i)/16.)+offsets[i];
                points[reverse?i:16-i]=glm::vec3(float(p.x),float(p.y),float(p.z));
            }
        }
    }
    return origin(upload,name,extra);
}
}
void tick(LocalPlayer& player,Dimension* dim,WeatherConfig const& config,WindDomain& field,std::span<Actor* const> actors) {
    Actor* hook=nullptr;
    for(auto a:actors)if(a && a->getEntityTypeId()==ActorType::FishingHook && a->hasRuntimeID() && a->getOwner()==&player) {
        hook=a;break;
    }
    if(!hook || !dim || &hook->getDimension()!=dim){if(cast)reset();return;}
    auto id=uint64_t(hook->getRuntimeID().rawID);
    if(current!=dim || tracked!=id){reset();tracked=id;current=dim;}
    auto tip=vec(hook->getPosition())+Vec{0,.25,0};
    auto eye=vec(player.getEyePos());
    auto hand=eye;
    {
        std::lock_guard lock(guard);
        if(measuredValid && (relative-measured).sq()<3.24)hand=eye+(relative-measured);
        measuredValid=false;
        relative=tip-eye;
    }
    Endpoints ends{hand,tip};
    if(!ends.valid() || (hand-tip).sq()>128.*128.){reset();return;}
    if(!sim.size() && !sim.initialize(Kind::Fishing,ends,options))return;
    Environment env;
    std::vector<Box> boxes;
    if(auto area=sim.queryBounds()) {
        auto scene=terrain.begin(dim->getBlockSourceFromMainChunkSource());
        bool available=true;
        for(double x=area->min.x;x<area->max.x && available;x+=7)
            for(double y=area->min.y;y<area->max.y && available;y+=7)
                for(double z=area->min.z;z<area->max.z && available;z+=7)
                    available=scene.visit({{x,y,z},{std::min(x+7.,area->max.x),std::min(y+7.,area->max.y),std::min(z+7.,area->max.z)}},
                        [&](Box b){if(boxes.size()<8192)boxes.push_back(b);});
        if(available)env.world=boxes;
    }
    debris::wind::Reader wind(player,dim,config,field);
    if(auto weather=wind.state()) {
        auto d=wind.direction(int(std::floor(hand.x)),int(std::floor(hand.y)),int(std::floor(hand.z)));
        env.windDirection={d.x,0,d.z};env.windStrength=weather->physicalStrength;
    }
    if(!sim.step(ends,env)){reset();return;}
    ++ticks;contacts+=sim.contacts();
    std::lock_guard lock(guard);
    for(size_t i=1;i<16;++i) {
        double t=double(i)/16.,u=t*double(sim.size()-1);
        size_t j=size_t(u);
        auto p=*sim.position(j);
        auto v=p+(*sim.position(j+1)-p)*(u-j);
        offsets[i]=v-(hand+(tip-hand)*t);
    }
    cast=true;
}
bool active(){return enabled;}
void tune(double length){
    if(options.fishingLineLength!=length){reset();options.fishingLineLength=length;}
}
bool start(double length){options.fishingLineLength=length;enabled=CastMesh::hook()>=0;return enabled;}
void reset(){
    std::lock_guard lock(guard);
    cast=false;measuredValid=false;sim.clear();current=nullptr;tracked=0;offsets={};
}
bool stop(){
    if(!enabled)return true;
    if(!CastMesh::unhook())return false;
    enabled=false;
    reset();
    ll::mod::NativeMod::current()->getLogger().info("Fishing ticks {} strips {} matches {} contacts {}",ticks,draws,matched,contacts);
    return true;
}
}
