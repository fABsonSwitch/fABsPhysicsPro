#pragma once
// Included once by Vegetation.cpp, inside its unnamed namespace. Custom pack
// geometry is built by the block pipeline and never reaches BlockTessellator.
// During one section build this replaces the mapper of the requested cells
// only. Shared schematics, materials, chunks and other blocks stay untouched.
namespace cbp=::ClientBlockPipeline;
using PackBlocks=std::vector<cbp::CustomGeometryBlock>;
std::atomic_uint64_t packBuilds{},packGates{},packCaptures{},packHidden{},packMissed{};
struct PackWork {
    std::shared_ptr<Slot> slot;
    Cell local;
    std::vector<pack::Box> boxes;
    bool failed{};
};
struct PackGate final : cbp::ISchematicsMapper {
    std::shared_ptr<cbp::ISchematicsMapper> inner;
    std::shared_ptr<PackWork> work;
    PackGate(std::shared_ptr<cbp::ISchematicsMapper> next,std::shared_ptr<PackWork> item)
        :inner(std::move(next)),work(std::move(item)) {}
    void execute(std::vector<cbp::CustomGeometryBox>& boxes,std::vector<cbp::CustomGeometryFace>& faces,
                 cbp::BlockVolumeArea const& area,cbp::BitsetCache const& opaque,
                 cbp::ArrayCache<::Block const*> const* culling,cbp::CustomGeometryBlock const& block,
                 cbp::BlockLookupData const& data,::BlockPos const& pos,::Matrix const& transform) const override {
        ::Block const* type=data.mBlock;
        bool const mine=type && pos.x==work->local.x && pos.y==work->local.y && pos.z==work->local.z &&
                        state(*type)==work->slot->state && db::packBlock(type->getTypeName());
        // Only a model that has already been drawn may hide its block.
        if(mine && work->slot->conceals(state(*type))) {++packHidden;return;}
        size_t const first=boxes.size();
        inner->execute(boxes,faces,area,opaque,culling,block,data,pos,transform);
        if(!mine) return;
        try {
            for(size_t i=first;i<boxes.size();++i)
                work->boxes.push_back({boxes[i].mMatrix->_m,unsigned(std::popcount(unsigned(boxes[i].mMask->faceMask)&63u))});
        } catch(std::exception const&) {work->failed=true;}
    }
};
struct PackScope {
    struct Swap {std::shared_ptr<PackBlocks> list;size_t index;std::shared_ptr<PackGate> gate;};
    static inline thread_local PackScope* current{};
    PackScope* const previous=current;
    std::shared_ptr<Requests const> view;
    ::BlockPos origin;
    std::vector<Swap> swaps;
    PackScope(std::shared_ptr<Requests const> cells,::BlockPos pos):view(std::move(cells)),origin(pos) {current=this;}
    PackScope(PackScope const&)=delete;
    PackScope& operator=(PackScope const&)=delete;
    ~PackScope() {
        // The builder may keep these lists for its next section.
        for(auto& s:swaps) if(s.index<s.list->size()) {
            std::shared_ptr<cbp::ISchematicsMapper>& mapper=(*s.list)[s.index].mSchematicsMapper;
            if(mapper.get()==s.gate.get()) mapper=s.gate->inner;
        }
        current=previous;
    }
    void gate(std::shared_ptr<PackBlocks> const& list) {
        if(!list) return;
        for(size_t i=0;i<list->size();++i) {
            auto& block=(*list)[i];
            auto const& p=*block.mPosition;
            Cell const local{p.x,p.y,p.z};
            if(local.x>15 || local.y>15 || local.z>15) continue;
            auto const found=view->cells.find({origin.x+local.x,origin.y+local.y,origin.z+local.z});
            std::shared_ptr<cbp::ISchematicsMapper>& mapper=block.mSchematicsMapper;
            if(found==view->cells.end() || !mapper || found->second->kind!=Fixture::None) continue;
            auto next=std::make_shared<PackGate>(mapper,std::make_shared<PackWork>(PackWork{found->second,local,{}}));
            swaps.push_back({list,i,next});
            mapper=std::move(next);
            ++packGates;
        }
    }
    void collect(cbp::NamedMeshStreams const& streams) {
        for(auto& s:swaps) {
            auto& work=*s.gate->work;
            if(work.boxes.empty()) continue;
            std::optional<Mesh> found;
            unsigned hits=0;
            if(!work.failed) for(auto const& [layer,mesh]:*streams.mStreams) {
                if(layer==::BlockRenderLayer::RenderlayerBlend) continue;
                auto const& d=*mesh.mMeshData;
                mce::PrimitiveMode const mode=d.mMode;
                bool const plain=d.mIndices->empty();
                if(mode!=(plain?mce::PrimitiveMode::QuadList:mce::PrimitiveMode::TriangleList) &&
                   mode!=mce::PrimitiveMode::QuadList) continue;
                auto next=pack::model({*d.mPositions,*d.mTextureUVs[0],*d.mColors,*d.mIndices},work.boxes,work.local);
                if(next) {found=std::move(next);++hits;}
            }
            work.boxes.clear();
            if(hits!=1) found.reset();
            if(found) ++packCaptures;else ++packMissed;
            // The face is in this section already. A change of permission
            // queues another build, which then leaves the block out.
            s.gate->work->slot->observe(work.slot->state,std::move(found));
        }
    }
};
std::mutex packLock;
pack::Probe packProbe;
std::atomic<pack::Probe::State> packState{pack::Probe::State::Off};
std::array<uintptr_t,pack::Probe::slots> packTargets{};
std::array<bool,pack::Probe::slots> packHooked{};
bool packInstalled{};

void packResult(size_t index,cbp::StepResult& result) {
    auto* scope=PackScope::current;
    auto const now=packState.load();
    if(now!=pack::Probe::State::Watch && !scope) return;
    auto* values=std::get_if<std::vector<std::any>>(&*result.mResults);
    if(!values) return;
    unsigned roles=0;
    for(auto& value:*values) {
        if(auto* list=std::any_cast<std::shared_ptr<PackBlocks>>(&value)) {
            roles|=pack::Probe::Blocks;
            if(scope) scope->gate(*list);
        } else if(auto* streams=std::any_cast<std::shared_ptr<cbp::NamedMeshStreams>>(&value)) {
            roles|=pack::Probe::Streams;
            if(scope && *streams) scope->collect(**streams);
        }
    }
    if(now==pack::Probe::State::Watch) {
        std::lock_guard lock(packLock);
        packProbe.result(index,roles);
        packState=packProbe.state();
    }
}
// The address comes from a live step's own virtual table, see findSteps.
// MS x64 instance methods receive the caller's result storage after this.
// Keep the error alternative owned by the game (no exported destructor).
static_assert(sizeof(cbp::StepResult)==40 && sizeof(void*)==8);
#define PACK_STEP(N) LL_TYPE_INSTANCE_HOOK(PackStep##N,ll::memory::HookPriority::Normal,cbp::Step,packTargets[N], \
    cbp::StepResult*,cbp::StepResult* storage,cbp::Inputs const& inputs) { \
    InFlight guard;auto* result=origin(storage,inputs); \
    if(result && result==storage) {try {packResult(N,*result);} catch(std::exception const&) {++packMissed;}} \
    return result;}
PACK_STEP(0)
PACK_STEP(1)
PACK_STEP(2)
PACK_STEP(3)
#undef PACK_STEP
bool setPackStep(size_t i,bool on) {
    if(packHooked[i]==on) return true;
    auto change=[&]<class Hook>(Hook*) {return on?Hook::hook()>=0:Hook::unhook();};
    bool const ok=i==0?change((PackStep0*)nullptr):i==1?change((PackStep1*)nullptr):
                  i==2?change((PackStep2*)nullptr):change((PackStep3*)nullptr);
    if(ok) packHooked[i]=on;
    return ok;
}
// The extractor starts the pipeline and depends on nothing. The finished
// mesh is a declared output. Look at no other step.
void findSteps(cbp::Description const& description) {
    std::vector<uintptr_t> found;
    auto add=[&](std::shared_ptr<cbp::Step const> const& step) {
        if(step) found.push_back((*reinterpret_cast<uintptr_t const* const*>(step.get()))[1]);
    };
    for(auto const& baked:*description.mBakedSteps) {
        if(!baked.mDependencies->empty()) continue;
        for(auto const& step:*description.mSteps) if(step && step->mStepId==baked.mStepId) add(step);
    }
    for(auto const& step:*description.mOutputs) add(step);
    std::lock_guard lock(packLock);
    packProbe.offer(found);
    packState=packProbe.state();
}
LL_TYPE_INSTANCE_HOOK(PackSection,ll::memory::HookPriority::Normal,::RenderChunkBuilder,&::RenderChunkBuilder::build,
    void,::RenderChunkGeometry& geometry,bool leaves,::BakedBlockLightType lighting,bool forExport,
    ::mce::framebuilder::FrameLightingModelCapabilities const& capabilities) {
    InFlight guard;
    auto const now=packState.load();
    std::shared_ptr<Requests const> view;
    ::BlockPos const at=*geometry.mPosition;
    if(!forExport && enabled && (now==pack::Probe::State::Watch || now==pack::Probe::State::Ready)) {
        view=requests.load();
        auto const& source=mLocalSource.get();
        if(view && (!source || view->dimension!=reinterpret_cast<uintptr_t>(static_cast<::Dimension*>(source->mDimension)) ||
           std::none_of(view->cells.begin(),view->cells.end(),[&](auto const& cell){
               auto const& k=cell.first;
               return (k[0]&~15)==at.x && (k[1]&~15)==at.y && (k[2]&~15)==at.z;
           }))) view.reset();
    }
    if(view) {
        PackScope scope(std::move(view),at);
        ++packBuilds;
        origin(geometry,leaves,lighting,forExport,capabilities);
        return;
    }
    origin(geometry,leaves,lighting,forExport,capabilities);
    if(now==pack::Probe::State::Seek) if(auto const& description=mPipelineDescription.get()) findSteps(*description);
}
// Client tick. Hooks change here, never from a worker building a section.
void servePacks() {
    if(!packInstalled) return;
    auto const now=packState.load();
    if(now==pack::Probe::State::Found) {
        bool ok=true;
        std::lock_guard lock(packLock);
        for(size_t i=0;i<packProbe.size();++i) {
            // The hook keeps its first address. A second session reuses it.
            if(packTargets[i] && packTargets[i]!=packProbe.target(i)) {ok=false;break;}
            packTargets[i]=packProbe.target(i);
        }
        for(size_t i=0;ok && i<packProbe.size();++i) ok=setPackStep(i,true);
        packProbe.installed(ok);
        packState=packProbe.state();
    } else if(now==pack::Probe::State::Ready || now==pack::Probe::State::Off) {
        // Drop steps that did not carry either kind of data.
        for(size_t i=0;i<packHooked.size();++i)
            if(packHooked[i] && (now==pack::Probe::State::Off || !packProbe.role(i))) setPackStep(i,false);
    }
}
void startPacks(bool wanted) {
    packProbe={};
    packState=pack::Probe::State::Off;
    if(!wanted) return;
    packInstalled=PackSection::hook()>=0;
    if(packInstalled) packState=pack::Probe::State::Seek;
}
bool stopPacks() {
    packState=pack::Probe::State::Off;
    if(packInstalled && !PackSection::unhook()) return false;
    packInstalled=false;
    for(size_t i=0;i<packHooked.size();++i) if(!setPackStep(i,false)) return false;
    return true;
}
