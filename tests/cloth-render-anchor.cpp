// Skin cape drawn on a live attachment pose. Expected values are written out
// from the v190b default cape and hand-evaluated poses, not from Pose::apply.
#include "ClothAssignments.h"
#include "MobDraw.h"
#include "SkinCape.h"
#include <cstdio>
#include <functional>
#include <vector>

namespace c=physics_pro::cloth;
namespace d=physics_pro::debris;
namespace m=physics_pro::ragdoll::mesh;
using c::Vec;
using c::Pose;

static int failures=0;
#define CHECK(x) do {if(!(x)) {if(++failures<=20) std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)
static bool near(Vec a,Vec b,double eps=1.e-9) {return (a-b).sq()<=eps*eps;}
static bool near(double a,double b,double eps) {return std::abs(a-b)<=eps;}

// Ten model pixels across and sixteen down at 10 degrees from the body back.
constexpr double sin10=.17364817766693,cos10=.98480775301221;
struct Model {double x,down,back;};
static Model model(int column,int row) {
    return {-.3125+.0625*column,cos10*.0625*row,.125+sin10*.0625*row};
}
constexpr double size=.9375;
// At yaw 0 the player looks along +Z: model right is +X and its back is -Z.
static Vec facingSouth(Vec neck,Model p) {return {neck.x+size*p.x,neck.y-size*p.down,neck.z-size*p.back};}
// At yaw 90 the player looks along -X: model right is +Z and its back is +X.
static Vec facingWest(Vec neck,Model p) {return {neck.x+size*p.back,neck.y-size*p.down,neck.z+size*p.x};}

constexpr double half=.70710678118654752;
static Pose const south{{12.5,70.25,-8.75},{{1,0,0},0},{size,size,size}};
static Pose const moved{{12.75,70.375,-8.625},{{1,0,0},0},{size,size,size}};
static Pose const west{{13.125,70.5,-8.25},{{half,0,half},0},{size,size,size}};

using Mesh=std::vector<m::Triangle>;
// Each source quad emits corners 0,1,2 then 0,2,3, listed around the cell.
struct Cell {int column,row;};
static Cell cell(size_t triangle,int vertex) {
    static constexpr int dx[4]{0,1,1,0},dy[4]{0,0,1,1},order[2][3]{{0,1,2},{0,2,3}};
    auto const quad=int(triangle/2);
    int const k=order[triangle%2][vertex];
    return {quad%10+dx[k],quad/10+dy[k]};
}
static Mesh draw(c::Simulation const& sim,double partial,Pose const* anchor=nullptr) {
    Mesh out;
    CHECK(sim.draw(partial,[&](m::Triangle const& t,Vec,float){out.push_back(t);},false,0,anchor));
    CHECK(out.size()==320);
    return out;
}
template<class Fn>
static void visit(Mesh const& mesh,Fn&& fn) {
    for(size_t i=0;i<mesh.size();++i) {
        CHECK(mesh[i].source==i/2);
        for(int j=0;j<3;++j) {
            auto const at=cell(i,j);
            fn(at,size_t(at.row*11+at.column),mesh[i].vertices[j]);
        }
    }
}
static Vec winding(m::Triangle const& t) {
    return (t.vertices[1].position-t.vertices[0].position).cross(t.vertices[2].position-t.vertices[0].position).unit();
}

static void poses() {
    // The literal rotations agree with the helper used for a standing player.
    for(auto [yaw,pose]:{std::pair{0.,south},std::pair{90.,west}}) {
        auto const body=c::playerBody({},yaw);
        for(Vec p:{Vec{1,0,0},Vec{0,1,0},Vec{0,0,1}})
            CHECK(near(body.apply(p)-body.origin,pose.apply(p)-pose.origin));
    }
}

static void attachment() {
    auto const cape=c::skinCapePattern();
    CHECK(cape && cape->nodes().size()==187 && cape->faces().size()==160);
    if(!cape) return;
    for(size_t i=0;i<187;++i) CHECK(cape->nodes()[i].locked()==(i<11));
    c::Simulation sim;
    CHECK(sim.initialize(cape,south));
    c::Frame frame;
    frame.anchor=moved;
    frame.localPlayer=true;
    CHECK(sim.step(frame));

    auto const start=draw(sim,0.),finish=draw(sim,1.);
    // Partial 0 is still the untouched bind pose from before this tick.
    visit(start,[](Cell at,size_t,m::Vertex const& v){
        CHECK(near(v.position,facingSouth(south.origin,model(at.column,at.row))));
    });
    size_t shifted=0;
    for(double partial:{0.,.25,.5,1.}) {
        auto const live=draw(sim,partial,&west),plain=draw(sim,partial);
        for(size_t i=0;i<live.size();++i) for(int j=0;j<3;++j) {
            auto const at=cell(i,j);
            auto const shape=model(at.column,at.row);
            auto const a=start[i].vertices[j].position,b=finish[i].vertices[j].position;
            Vec const mixed{a.x*(1-partial)+b.x*partial,a.y*(1-partial)+b.y*partial,a.z*(1-partial)+b.z*partial};
            auto const p=live[i].vertices[j].position,q=plain[i].vertices[j].position;
            if(at.row==0) {
                // A supplied pose replaces interpolation at every partial.
                CHECK(near(p,facingWest(west.origin,shape)));
                // Without one, the pins travel straight between tick poses.
                auto const from=facingSouth(south.origin,shape);
                CHECK(near(q,from+Vec{.25,.125,.125}*partial));
            } else {
                CHECK(near(p,mixed));
                CHECK(near(q,mixed));
                CHECK(!near(p,facingWest(west.origin,shape),.05));
                shifted+=(a-b).sq()>1.e-8;
            }
        }
    }
    CHECK(shifted>3000);

    // The next tick starts at the last solved sheet, not the render pose.
    frame.anchor=west;
    CHECK(sim.step(frame));
    auto const next=draw(sim,0.);
    for(size_t i=0;i<next.size();++i) for(int j=0;j<3;++j)
        CHECK(near(next[i].vertices[j].position,finish[i].vertices[j].position));

    // The client moves the pose into solver space, then every vertex back.
    Vec const lag{.375,-1.25,.5};
    auto solver=west;
    solver.origin=solver.origin-lag;
    auto const corrected=draw(sim,.25,&solver);
    visit(corrected,[&](Cell at,size_t,m::Vertex const& v){
        if(at.row==0) CHECK(near(v.position+lag,facingWest(west.origin,model(at.column,at.row))));
    });

    auto invalid=west;
    invalid.scale.x=0;
    size_t emitted=0;
    CHECK(!sim.draw(.25,[&](auto const&...){++emitted;},false,0,&invalid) && emitted==0);
}

static void texture() {
    // Java's 64x32 cape shows pixels 1-11 by 1-17 on the side seen from behind.
    c::Simulation sim;
    CHECK(sim.initialize(c::skinCapePattern(),west));
    auto const dynamic=draw(sim,.25,&west);
    Mesh rigid;
    CHECK(c::drawStatic(*c::skinCapePattern(),west,[&](m::Triangle const& t,Vec,float){rigid.push_back(t);}));
    CHECK(rigid.size()==320);
    std::array<int,187> uses{};
    for(Mesh const& mesh:{std::cref(dynamic),std::cref(rigid)}) visit(mesh,[&](Cell at,size_t point,m::Vertex const& v){
        CHECK(near(v.position,facingWest(west.origin,model(at.column,at.row))));
        double const u=v.u*64.,down=c::assignments::textureV(c::assignments::TextureSource::Own,v.v)*32.;
        CHECK(near(u,11.-at.column,.03) && near(down,1.+at.row,.03));
        ++uses[point];
    });
    for(int count:uses) CHECK(count>0);
    // The unscaled source values include a small inset at all four corners.
    auto const& top=dynamic.front().vertices[0];
    auto const& bottom=dynamic.back().vertices[1];
    CHECK(near(top.u,.171773,1.e-6) && near(top.v,.968608,1.e-6));
    CHECK(near(bottom.u,.0158441,1.e-6) && near(bottom.v,.4696353,1.e-6));
    // From behind at +X, screen right is -Z. Pixels must increase that way.
    auto const& left=dynamic[0].vertices[1];
    CHECK(top.position.z<left.position.z && top.u>left.u);
}

static void sides() {
    c::Simulation sim;
    CHECK(sim.initialize(c::skinCapePattern(),west));
    auto const sheet=draw(sim,.5,&west);
    // Ten degrees up from +X, away from a player looking along -X.
    Vec const outside{cos10,sin10,0},inside{-cos10,-sin10,0};
    std::vector<d::draw::Vertex> front,back;
    for(auto const& t:sheet) {
        CHECK(near(winding(t),outside,1.e-6));
        for(auto const& v:t.vertices) CHECK(near(v.normal,outside,1.e-6));
        auto put=[](auto& out,m::Vertex const& v,double sign){
            out.push_back({v.position,v.normal*sign,{1,1,1},
                {v.u,c::assignments::textureV(c::assignments::TextureSource::Own,v.v)}});
        };
        for(bool lining:{false,true}) {
            auto& out=lining?back:front;
            size_t i=0;
            Vec const eye=t.vertices[0].position+(lining?inside:outside)*2.;
            c::visibleSide(t,eye,[&](m::Vertex const& v,double sign){
                CHECK(sign==(lining?-1.:1.));
                CHECK(&v==&t.vertices[lining && i ? 3-i : i]);
                put(out,v,sign);
                ++i;
            });
            CHECK(i==3);
        }
    }
    // Draw itself supplies the outside only. A culling renderer needs the
    // reversed copy for the lining. It uses the same pixel at every point.
    for(bool tagged:{true,false}) for(bool lining:{false,true}) {
        std::vector<d::particles::Build> chunks;
        auto const& source=lining?back:front;
        CHECK(d::particles::mob::batches(chunks,source,tagged) && !chunks.empty());
        for(auto const& chunk:chunks) for(auto const& sprite:chunk.faces)
            CHECK(near(sprite.normal,lining?inside:outside,1.e-6));
    }
    for(size_t i=0;i<front.size();i+=3) {
        size_t const match[3]{0,2,1};
        for(size_t j=0;j<3;++j) {
            auto const& a=front[i+j];
            auto const& b=back[i+match[j]];
            CHECK(near(a.position,b.position,0.) && a.uv.u==b.uv.u && a.uv.v==b.uv.v);
        }
    }
}

static void glide() {
    Vec const feet{625.5,156.75,-3551.5};
    auto const upright=c::playerBody(feet,0.);
    auto const height=upright.origin.y-feet.y;
    auto const level=c::rotateAttachment(upright,feet,c::glidePitch(0.,-90.));
    CHECK(near(level.origin,feet+Vec{0,0,height}));
    CHECK(near(level.apply({0,.75,.125}),feet+Vec{0,.125*size,height-.75*size}));
    auto const left=c::rotateAttachment(c::playerBody(feet,90.),feet,c::glidePitch(std::numbers::pi/2.,-90.));
    CHECK(near(left.origin,feet+Vec{-height,0,0}));
    for(double angle:{0.,-1.690,-15.524,-76.004,-97.998,-121.998}) {
        auto const pose=c::rotateAttachment(upright,feet,c::glidePitch(0.,angle));
        auto const radians=-angle*std::numbers::pi/180.;
        CHECK(pose.valid());
        CHECK(near(pose.origin,feet+Vec{0,height*std::cos(radians),height*std::sin(radians)}));
        CHECK(near(pose.local(pose.apply({.5,.25,.125})),{.5,.25,.125}));
    }
}

static void chestplate() {
    auto cape=c::skinCapePattern();
    for(auto const& body:{south,west}) {
        CHECK(near(c::capeAnchor(body,false).origin,body.origin));
        c::Simulation sim;
        CHECK(sim.initialize(cape,body));
        auto const before=sim.position(22);
        // The solver has a bare torso from the last tick. The next render
        // already has the plate and a moving collar.
        auto live=body;
        live.origin=body.apply({0.,0.,.06});
        for(double partial:{0.,.25,.5,.75,1.}) {
            Mesh mesh;
            CHECK(c::drawSkinCape(sim,*cape,live,true,partial,
                [&](m::Triangle const& face,Vec,float){mesh.push_back(face);},true));
            CHECK(mesh.size()==320);
            visit(mesh,[&](auto at,size_t index,auto const& vertex) {
                auto local=live.local(vertex.position);
                if(at.row==0) {
                    CHECK(near(local,Vec{(at.column-5.)/16.,0.,3.125/16.}));
                } else if(at.row<=13) {
                    CHECK(local.z>3./16.);
                } else if(at.row==16) {
                    CHECK(near(vertex.position,*sim.position(index,partial)));
                }
            });
        }
        CHECK(near(*before,*sim.position(22)));
    }
}

int main() {
    chestplate();
    glide();
    poses();
    attachment();
    texture();
    sides();
    if(failures) {std::printf("%d cape render anchor checks failed\n",failures);return 1;}
    std::puts("Cape render anchor passed: pins, partial ticks, offset, pixels and both windings");
}
