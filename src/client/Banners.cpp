#include "client/ClientPhysics.h"
#include "Wearables.h"
#include "Banners.h"
#include "Performance.h"
#include "ClothBanner.h"
#include "BannerPatternReader.h"
#include "BlockDebrisWindClient.h"
#include "BlockDebrisClient.h"
#include "BlockDebrisParticles.h"
#include "BlockDebrisSprites.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/blockactor/BlockActorRenderDispatcher.h"
#include "mc/deps/minecraft_renderer/framebuilder/dragon/RenderMetadata.h"
#include "mc/world/level/block/actor/component/IVanillaRenderBlockActorComponent.h"
#include "mc/world/level/block/actor/BannerBlockActor.h"
#include <map>

namespace physics_pro::banners {
namespace {
namespace b=cloth::banner;
using cloth::Vec;
using Batch=ragdoll::native::Batch;
using Key=std::array<int,3>;
struct Flag {
    b::Placement site;
    b::Banner cloth;
    motifs::Signature signature;
    std::unique_ptr<motifs::Design> design;
    uint64_t nextRead{};
    uint64_t seen{};
    bool initialized{};
};
std::map<Key,Flag> flags;
size_t flagLimit=performance::bannerMaximum;
BlockSource* region{};
std::mutex guard;
std::atomic_bool enabled{};
double radius=48.;
bool smooth{};
std::shared_ptr<ActorResourceDefinition> resource;
Vec viewer;
uint64_t tickId{};
debris::native::Terrain terrain;
struct Stats {uint64_t plain{},pattern{},patternReady{},patternReads{},hits{},steps{},submitted{},failed{},wind{},wall{};} stats;
void clear(){flags.clear();resource.reset();region=nullptr;tickId=0;}

void beam(Batch& batch,cloth::Pose const& pose,Vec lo,Vec hi) {
    Vec p[8];
    for(int i=0;i<8;++i)p[i]=pose.apply(Vec{i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z}*(1./16.));
    constexpr int corners[6][4]={{0,2,3,1},{4,5,7,6},{0,1,5,4},{2,6,7,3},{0,4,6,2},{1,3,7,5}};
    for(auto const& f:corners) {
        auto normal=(p[f[1]]-p[f[0]]).cross(p[f[2]]-p[f[0]]).unit();
        Vec color=Vec{.63,.49,.31}*debris::particles::directional(normal);
        for(auto i:{0,1,2,0,2,3})batch.vertices.push_back({p[f[i]],normal,color,{.5,.5},1.});
    }
}
bool prepare(BlockSource& source,IVanillaRenderBlockActorComponent& component,Block const& block,
             BlockPos const& pos,double partial,Batch& batch) {
    std::lock_guard lock(guard);
    if(!region || &region->getDimension()!=&source.getDimension() || !resource || !(partial>=0. && partial<=1.))return false;
    auto const& actor=static_cast<BannerBlockActor const&>(component.getBlockActor());
    unsigned color=actor.mBaseColor;
    auto const signature=motifs::identify(color,actor.mPatterns.get(),actor.mColors.get());
    if(!signature || actor.mBannerType!=BannerBlockType::Default) {
        ++stats.pattern;return false;
    }
    b::Placement site{pos.x,pos.y,pos.z};
    auto data=unsigned(block.getData());
    auto name=block.getTypeName();
    if(name=="minecraft:standing_banner")site.rotation=data;
    else if(name=="minecraft:wall_banner") {
        switch(data) {
            case 2: site.mount=b::Mount::North;break;
            case 3: site.mount=b::Mount::South;break;
            case 4: site.mount=b::Mount::West;break;
            case 5: site.mount=b::Mount::East;break;
            default:return false;
        }
        ++stats.wall;
    } else return false;
    if(!b::active(site,viewer,radius))return false;
    Key key{pos.x,pos.y,pos.z};
    if(flags.size()>=flagLimit && !flags.contains(key))return false;
    auto& flag=flags[key];
    if(flag.signature!=*signature) {
        flag.signature=*signature;
        flag.design.reset();
        flag.nextRead=0;
    }
    if(flag.site.mount!=site.mount || flag.site.rotation!=site.rotation)flag.initialized=false;
    flag.site=site;flag.seen=tickId;
    if(signature->count) {
        if(!flag.design){++stats.pattern;return false;}
        ++stats.patternReady;
    } else ++stats.plain;
    if(!flag.initialized)return false;
    batch.definition=resource;batch.triangulated=false;batch.solid=true;
    auto pole=b::beamPose(site);
    if(site.mount==b::Mount::Standing) {
        beam(batch,pole,b::post.min,b::post.max);
        beam(batch,pole,b::rail.min,b::rail.max);
    } else beam(batch,pole,{-10,-20.5,9.5},{10,-18.5,11.5});
    b::Layer layer{0,flag.design ? Vec{1,1,1}:motifs::tint(motifs::dye(color))};
    auto start=batch.vertices.size();
    bool valid=flag.cloth.draw(partial,{&layer,1},[&](cloth::mesh::Triangle const& tri,Vec tint,float alpha){
        for(auto const& v:tri.vertices)
            batch.vertices.push_back({v.position,v.normal,tint*debris::particles::directional(v.normal),{.5,.5},alpha});
    },smooth);
    if(!valid)return false;
    // Fit gentle curves to a single sprite. Keep both original triangles
    // when contact folds a cell too far out of its tangent plane.
    for(size_t i=start;i<batch.vertices.size();i+=6) {
        auto* v=batch.vertices.data()+i;
        auto a=v[0].position,r=v[1].position,c=v[2].position,d=v[5].position;
        if((a+c-r-d).sq()>.0001)continue;
        auto center=(a+r+c+d)*.25;
        auto right=(r+c-a-d).unit();
        auto up=right.cross(a+r-c-d).unit().cross(right);
        double width=0.,height=0.;
        for(auto p:{a,r,c,d}) {
            width=std::max(width,std::abs((p-center).dot(right)));
            height=std::max(height,std::abs((p-center).dot(up)));
        }
        if(!(width>1.e-6 && height>1.e-6))return false;
        auto x=right*(width+.0003),y=up*(height+.0003);
        if(!flag.cloth.clearRectangle(center,x,y))continue;
        v[0].position=v[3].position=center-x+y;
        v[1].position=center+x+y;
        v[2].position=v[4].position=center+x-y;
        v[5].position=center-x-y;
    }
    if(flag.design && !flag.design->paint(batch.vertices,start))return false;
    // Bedrock culls the back of an emitter-oriented sprite. Only cloth
    // needs an opposite winding: the wooden beams are closed boxes.
    auto const end=batch.vertices.size();
    batch.vertices.reserve(end+(end-start));
    for(size_t i=start;i<end;i+=6)for(auto corner:{0,5,2,0,2,1}) {
        auto vertex=batch.vertices[i+corner];
        vertex.normal=vertex.normal*(-1.);
        batch.vertices.push_back(vertex);
    }
    return true;
}
using Dispatch=void(BlockActorRenderDispatcher::*)(BaseActorRenderContext&,BlockSource&,IVanillaRenderBlockActorComponent&,
    Block const&,Vec3 const&,BlockPos const&,bool,mce::MaterialPtr const&,mce::ClientTexture const*,int,std::optional<dragon::RenderMetadata>);
LL_TYPE_INSTANCE_HOOK(FlagPass,ll::memory::HookPriority::Normal,BlockActorRenderDispatcher,
    static_cast<Dispatch>(&BlockActorRenderDispatcher::render),void,BaseActorRenderContext& ctx,BlockSource& source,
    IVanillaRenderBlockActorComponent& component,Block const& block,Vec3 const& renderPos,BlockPos const& pos,bool alpha,
    mce::MaterialPtr const& mat,mce::ClientTexture const* tex,int breaking,std::optional<dragon::RenderMetadata> metadata) {
    if(enabled && !controls::paused() && !alpha && !tex && breaking<=0 && component.getBlockActorType()==BlockActorType::Banner &&
       (!metadata || !metadata->mIsItem)) {
        Batch batch;
        if(prepare(source,component,block,pos,ctx.mFrameAlpha,batch)) {
            bool ok=debris::drawFlag(ctx,batch);
            std::lock_guard lock(guard);
            if(ok){++stats.submitted;return;}
            ++stats.failed;
        }
    }
    origin(ctx,source,component,block,renderPos,pos,alpha,mat,tex,breaking,metadata);
}
}
void reset(){std::lock_guard lock(guard);clear();}
void tick(Level& level,Dimension* dim,WeatherConfig const& config,WindDomain& field,int maximum,int clothThreads) {
    if(!enabled)return;
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    std::lock_guard lock(guard);
    flagLimit=size_t(std::clamp(maximum,0,performance::bannerMaximum));
    if(!dim || !player || !flagLimit){clear();return;}
    auto& source=dim->getBlockSourceFromMainChunkSource();
    if(region!=&source)clear();
    region=&source;
    resource=debris::particles::definition(*player);
    auto pos=player->getFeetPos();
    viewer={pos.x,pos.y,pos.z};
    ++tickId;
    std::erase_if(flags,[](auto const& e){return e.second.seen+3<tickId || !b::active(e.second.site,viewer,radius);});
    performance::limitFlags(flags,flagLimit,[](Flag const& flag){return (flag.site.block()-viewer).sq();});
    if(flags.empty())return;
    auto scene=terrain.begin(source);
    static WindNoise const noise(windSeed("overworld"));
    debris::wind::Reader wind(*player,dim,config,field);
    unsigned reads=0;
    struct Input {
        Flag* flag;
        b::Environment env;
        std::vector<cloth::Box> boxes;
        std::vector<cloth::Collider> parts;
    };
    std::vector<Input> inputs;
    inputs.reserve(flags.size());
    for(auto& [key,flag]:flags) {
        auto const& at=flag.site;
        if(flag.signature.count) {
            if(flag.nextRead<=tickId && reads<2) {
                ++reads;++stats.patternReads;
                flag.design.reset();
                try {
                    if(auto group=client->getTextureGroup())
                        flag.design=readDesign(source,BlockPos(at.x,at.y,at.z),flag.signature,*group);
                } catch(std::exception const&) {}
                flag.nextRead=tickId+(flag.design?200:20);
            }
            if(!flag.design)continue;
        }
        if(!flag.initialized && !flag.cloth.initialize(at))continue;
        b::Environment env;
        env.gameTime=level.getCurrentTick().tickID;
        if(auto weather=wind.state()) {
            auto here=*flag.cloth.position(0);
            auto d=wind.direction(int(std::floor(here.x)),int(std::floor(here.y)),int(std::floor(here.z)));
            env.windDirection={d.x,0,d.z};env.windStrength=weather->physicalStrength;
            if(env.windStrength>0)++stats.wind;
        }
        std::vector<cloth::Box> boxes;
        scene.visit({at.block()-Vec{2,1,2},at.block()+Vec{2,3,2}},[&](cloth::Box box){if(boxes.size()<256)boxes.push_back(box);});
        double nearest=100.;
        Player* closest=nullptr;
        auto const pinned=*flag.cloth.position(0);
        level.forEachPlayer([&](Player& candidate){
            if(candidate.isSpectator() || &candidate.getDimension()!=dim)return true;
            auto const feet=candidate.getFeetPos();
            Vec p{feet.x,feet.y,feet.z};
            double distance=(p-pinned).sq();
            if(distance<nearest){closest=&candidate;nearest=distance;env.nearestPlayer=p;}
            return true;
        });
        std::vector<cloth::Collider> colliders;
        if(closest)wearables::colliders(*closest,*env.nearestPlayer,colliders);
        inputs.push_back({&flag,env,std::move(boxes),std::move(colliders)});
    }
    jobs::clothBatch(unsigned(inputs.size()),clothThreads,[&](unsigned i){
        auto& input=inputs[i];
        input.env.world=input.boxes;
        input.env.parts=input.parts;
        input.flag->initialized=input.flag->cloth.step(input.env,noise);
    });
    for(auto const& input:inputs) {
        auto const& flag=*input.flag;
        if(flag.initialized){++stats.steps;stats.hits+=flag.cloth.stats().worldContacts;}
    }
}
void tune(double range,bool smoothing){
    std::lock_guard lock(guard);
    radius=range;smooth=smoothing;
}
bool start(double range,bool smoothing){
    radius=range;smooth=smoothing;
    if(FlagPass::hook()<0)return false;
    enabled=true;return true;
}
bool stop(){
    if(!enabled)return true;
    if(!FlagPass::unhook())return false;
    enabled=false;
    std::lock_guard lock(guard);
    ll::mod::NativeMod::current()->getLogger().info(
        "Banner plain {} wall {} pattern kept {} steps {} wind {} world {} draws {} rejected {}",
        stats.plain,stats.wall,stats.pattern,stats.steps,stats.wind,stats.hits,stats.submitted,stats.failed);
    if(stats.patternReads) ll::mod::NativeMod::current()->getLogger().info(
        "Banner pattern reads {} ready passes {}",stats.patternReads,stats.patternReady);
    clear();stats={};
    return true;
}
}
