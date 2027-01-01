#include "PackBlockModel.h"
#include "DynamicBlockCapture.h"
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>
namespace v=physics_pro::vegetation;
namespace p=v::pack;
namespace db=physics_pro::dynamic_blocks;
using v::Vec;using v::Cell;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
// A section as the terrain builder leaves it: boxes in cells, their faces in
// one mesh, all in section coordinates.
struct Section {
    std::vector<glm::vec3> positions;
    std::vector<glm::vec2> uvs;
    std::vector<uint32_t> colors,indices;
    float base=0,winding=1;
    bool indexed=false;
    p::Mesh mesh() const {return {positions,uvs,colors,indices};}
    p::Box add(glm::mat4 const& m,glm::vec4 tile,unsigned omit=0) {
        p::Box box{m,0};
        for(int side=0;side<6;++side) {
            if(omit&(1u<<side)) continue;
            ++box.faces;
            int const a=side/2,b=(a+1)%3,c=(a+2)%3;
            glm::vec3 q[4]{};
            for(int k=0;k<4;++k) {q[k][a]=float(side%2);q[k][b]=float(k==1 || k==2);q[k][c]=float(k>1);}
            bool const flip=(side%2==0)!=(winding<0);
            auto const first=uint32_t(positions.size());
            for(int k=0;k<4;++k) {
                int const n=flip?3-k:k;
                positions.push_back(glm::vec3(m*glm::vec4(q[n]+base,1)));
                uvs.push_back({n==1 || n==2?tile.z:tile.x,n>1?tile.w:tile.y});
                colors.push_back(0xffc8c8c8u);
            }
            if(indexed) for(auto i:{0u,1u,2u,2u,3u,0u}) indices.push_back(first+i);
        }
        return box;
    }
    // Pixel box of a block model at a cell.
    p::Box pixels(Cell c,glm::vec3 lo,glm::vec3 size,glm::vec4 tile,unsigned omit=0) {
        auto m=glm::translate(glm::mat4(1),glm::vec3(c.x,c.y,c.z)+(lo+size*(-base))/16.f);
        return add(glm::scale(m,size/16.f),tile,omit);
    }
};
static glm::vec4 const emerald{.25f,.5f,.28125f,.53125f},gold{.75f,.125f,.78125f,.15625f},dirt{.5f,.5f,.53125f,.53125f};
static p::Box rod(Section& s,Cell c,glm::vec4 tile=emerald,unsigned omit=0) {return s.pixels(c,{5,0,5},{6,16,6},tile,omit);}
static bool rodShape(std::optional<v::Mesh> const& m) {
    return m && m->quads.size()==6 && (m->size-Vec{.375,1,.375}).sq()<1.e-9 && (m->center-Vec{.5,.5,.5}).sq()<1.e-9;
}
struct Breeze {
    physics_pro::vines::Wind wind(Vec) const {return {{1,0,0},.12f};}
    physics_pro::debris::Fluid fluid(Vec) const {return {};}
    template<class Emit> bool visit(physics_pro::vines::Box,Emit) const {return true;}
};
int main() {
    for(float base:{0.f,-.5f}) for(float winding:{1.f,-1.f}) for(bool indexed:{false,true}) {
        Section s;s.base=base;s.winding=winding;s.indexed=indexed;
        // Two linked rods between full neighbours, and an unselected twin.
        s.pixels({4,2,4},{0,0,0},{16,16,16},dirt);
        s.pixels({5,3,4},{0,0,0},{16,16,16},dirt);
        auto const low=rod(s,{4,3,4}),high=rod(s,{4,4,4},gold);
        auto const twin=rod(s,{7,3,4});
        auto const a=p::model(s.mesh(),std::array{low},{4,3,4}),b=p::model(s.mesh(),std::array{high},{4,4,4});
        CHECK(rodShape(a) && rodShape(b));
        physics_pro::debris::draw::Skin captured{};
        CHECK(!p::skinFromFaces({},captured));
        CHECK(a && p::skinFromFaces(*a,captured) && captured.valid());
        for(auto const& tile:captured.tiles)CHECK(tile.lo.u==emerald.x);
        CHECK(b && p::skinFromFaces(*b,captured) && captured.valid());
        for(auto const& tile:captured.tiles)CHECK(tile.lo.u==gold.x);
        // Each keeps its own texture although two faces coincide.
        if(a && b) for(int i=0;i<6;++i) CHECK(a->quads[i].lo.u==emerald.x && b->quads[i].lo.u==gold.x);
        CHECK(rodShape(p::model(s.mesh(),std::array{twin},{7,3,4})));
        // A reported face missing from the mesh, or a hidden side.
        auto wrong=low;wrong.faces=5;
        CHECK(!p::model(s.mesh(),std::array{wrong},{4,3,4}));
        auto gone=low;gone.matrix=glm::translate(gone.matrix,{0,.01f,0});
        CHECK(!p::model(s.mesh(),std::array{gone},{4,3,4}));
        CHECK(!p::model(s.mesh(),{},{4,3,4}));
        CHECK(!p::model(s.mesh(),std::array{low,low},{4,3,4}));
        Section culled;culled.base=base;culled.winding=winding;culled.indexed=indexed;
        auto const cut=rod(culled,{1,1,1},emerald,4);
        auto const five=p::model(culled.mesh(),std::array{cut},{1,1,1});
        CHECK(five && five->quads.size()==5);
        CHECK(five && p::skinFromFaces(*five,captured) && captured.valid());
        for(auto const& tile:captured.tiles)CHECK(tile.lo.u==emerald.x);
        // Turned box, and a flat cross whose edges have no area.
        Section other;other.base=base;other.winding=winding;other.indexed=indexed;
        auto turned=glm::translate(glm::mat4(1),{8.5f,8,8.5f});
        turned=glm::rotate(turned,glm::radians(22.5f),glm::vec3(0,1,0));
        turned=glm::scale(turned,{.25f,1,.25f});
        turned=glm::translate(turned,{-.5f-base,-base,-.5f-base});
        auto const box=other.add(turned,emerald);
        auto const spun=p::model(other.mesh(),std::array{box},{8,8,8});
        CHECK(spun && spun->quads.size()==6);
        std::vector<p::Box> cross;
        for(float angle:{45.f,-45.f}) {
            auto m=glm::translate(glm::mat4(1),{2.5f,2,2.5f});
            m=glm::rotate(m,glm::radians(angle),glm::vec3(0,1,0));
            m=glm::scale(m,{1,1,0});
            cross.push_back(other.add(glm::translate(m,{-.5f-base,-base,0}),gold));
        }
        auto const plant=p::model(other.mesh(),cross,{2,2,2});
        CHECK(plant && plant->quads.size()==4);
    }
    { // Broken meshes are declined.
        Section s;auto const box=rod(s,{0,0,0});
        auto uv=s;uv.uvs.pop_back();CHECK(!p::model(uv.mesh(),std::array{box},{0,0,0}));
        auto odd=s;odd.positions.pop_back();odd.uvs.pop_back();odd.colors.pop_back();CHECK(!p::model(odd.mesh(),std::array{box},{0,0,0}));
        auto far_=s;far_.indices={0,1,2,2,3,900};CHECK(!p::model(far_.mesh(),std::array{box},{0,0,0}));
        auto nan=s;nan.positions[3].x=NAN;CHECK(!p::model(nan.mesh(),std::array{box},{0,0,0}));
    }
    { // Never hidden before the same model was drawn, shown again afterwards.
        Section s;auto const box=rod(s,{4,3,4});
        v::Slot slot(77);
        CHECK(!slot.conceals(77));
        CHECK(!slot.observe(77,p::model(s.mesh(),std::array{box},{4,3,4})) && !slot.conceals(77));
        auto const shown=slot.read();
        CHECK(shown && slot.permit(shown) && slot.conceals(77) && !slot.conceals(78));
        CHECK(slot.permit({}) && !slot.conceals(77));
        CHECK(slot.permit(shown) && slot.conceals(77) && slot.retire() && !slot.conceals(77));
        v::Slot bad(77);
        bad.observe(77,{});
        CHECK(bad.rejected() && !bad.read() && !bad.conceals(77));
    }
    { // Two rods, fixed on the bottom, in wind.
        Section s;auto const low=rod(s,{4,3,4}),high=rod(s,{4,4,4},gold);
        std::array const models{std::make_shared<v::Mesh const>(*p::model(s.mesh(),std::array{low},{4,3,4})),
                                std::make_shared<v::Mesh const>(*p::model(s.mesh(),std::array{high},{4,4,4}))};
        auto rule=db::newRule(db::Type::Vine);
        rule.id="demo:plant";rule.partner="demo:top";rule.bottomFixed=rule.noGravity=true;
        db::VineBinding binding(rule);
        std::vector<physics_pro::vines::Block> blocks;
        for(int i=0;i<2;++i) blocks.push_back(binding.segment({4,3+i,4},models[i]->center,models[i]->size,uint32_t(i)));
        physics_pro::vines::Chain chain;
        CHECK(chain.initialize(blocks,binding.rules));
        Breeze air;
        double anchor=0,tip=0,ground=0,first=0;
        for(int tick=0;tick<400;++tick) {
            CHECK(chain.advance(.05,air).steps==2);
            for(size_t i=0;i<2;++i) {
                physics_pro::debris::particles::Build out;
                auto const n=chain.block(i)->model;
                CHECK(v::append(out,{models[n],*chain.pose(i,0.),*chain.pose(i)},1) && out.faces.size()==6);
                Vec const home=Vec{4,double(3+n),4}+Vec{.5,.5,.5};
                auto const moved=std::sqrt((chain.pose(i)->position-home).sq());
                if(!tick) first=std::max(first,moved);
                if(n==1) tip=std::max(tip,moved);
                if(n==0) { // bottom face centre of the drawn model
                    Vec const foot=chain.pose(i)->position+chain.pose(i)->rotation.apply(Vec{0,-.5,0});
                    anchor=std::max(anchor,std::sqrt((foot-Vec{4.5,3,4.5}).sq()));
                    ground=std::max(ground,3.-foot.y);
                }
            }
        }
        std::printf("two rods in wind: first tick %.5f, tip %.4f, foot drift %.6f, below ground %.6f blocks\n",first,tip,anchor,ground);
        CHECK(first<.05 && tip>.01 && tip<1.5 && anchor<.02);
    }
    { // Finding the two steps.
        using S=p::Probe::State;
        p::Probe probe;
        std::array<uintptr_t,4> const list{0x10,0x20,0x10,0x30};
        probe.offer(std::span{list}.first(1));CHECK(probe.state()==S::Seek);
        probe.offer(list);CHECK(probe.state()==S::Found && probe.size()==3);
        probe.installed(true);probe.result(1,p::Probe::Blocks);CHECK(probe.state()==S::Watch);
        probe.result(2,p::Probe::Streams);CHECK(probe.state()==S::Ready && !probe.role(0));
        p::Probe none;none.offer(list);none.installed(true);
        for(unsigned i=0;i<=p::Probe::patience;++i) none.result(0,0);
        CHECK(none.state()==S::Off);
        p::Probe many;std::array<uintptr_t,5> const five{1,2,3,4,5};many.offer(five);CHECK(many.state()==S::Off);
        p::Probe fail;fail.offer(list);fail.installed(false);CHECK(fail.state()==S::Off);
    }
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
