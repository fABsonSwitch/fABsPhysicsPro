// Player attachment of cloth against v190b: part cubes, long falls and dives,
// chest armour clearance and wading.
#include "ClothPlayer.h"
#include "SkinCape.h"
#include <cstdio>
#include <map>
#include <numbers>
#include <string>

using namespace physics_pro;
using namespace physics_pro::cloth;
static int failures=0;
#define CHECK(x) do {if(!(x)) {++failures;std::printf("FAILED line %d: %s\n",__LINE__,#x);}} while(0)

// HumanoidModel.createMesh: pivot, cube corner and size in model pixels.
struct Cube {char const* name;Vec pivot,from,size;};
static Cube const cubes[]{{"head",{0,0,0},{-4,-8,-4},{8,8,8}},{"body",{0,0,0},{-4,0,-2},{8,12,4}},
    {"right_arm",{-5,2,0},{-3,-2,-2},{4,12,4}},{"left_arm",{5,2,0},{-1,-2,-2},{4,12,4}},
    {"right_leg",{-1.9,12,0},{-2,0,-2},{4,12,4}},{"left_leg",{1.9,12,0},{-2,0,-2},{4,12,4}}};
static Box java(Cube const& c) {return {c.from*(1/16.),(c.from+c.size)*(1/16.)};}
// The box the client used for both arms.
static Box previous(Cube const& c) {
    return std::string_view(c.name).ends_with("arm")?Box{{-.125,0.,-.125},{.125,.75,.125}}:java(c);
}
static Rotation turn(int axis,double degrees) {
    double const half=degrees*std::numbers::pi/360.;
    Rotation q;
    q.v={};q.v[axis]=std::sin(half);q.w=std::cos(half);
    return q;
}
static Rotation then(Rotation a,Rotation b) {
    return {a.v*b.w+b.v*a.w+a.v.cross(b.v),a.w*b.w-a.v.dot(b.v)};
}
static Pose child(Pose const& body,Vec pivot,Rotation local) {
    return {body.apply(pivot*(1/16.)),then(body.rotation,local),body.scale};
}
template<class BoxOf>
static std::vector<Collider> rig(Pose const& from,Pose const& to,double arms,BoxOf boxOf) {
    std::vector<Collider> out;
    for(auto const& c:cubes) {
        double const swing=std::string_view(c.name).ends_with("arm")?arms:0;
        auto const q=turn(0,swing);
        out.push_back({child(from,c.pivot,q),child(to,c.pivot,q),boxOf(c)});
    }
    return out;
}
static bool step(Simulation& sim,Pose const& to,std::vector<Collider> const& parts,bool water=false) {
    Frame frame{to,parts};
    frame.localPlayer=true;
    frame.underwater=water;
    return sim.step(frame);
}

static void boxes() {
    for(auto const& c:cubes) {
        auto const want=java(c),got=playerBox(c.name);
        CHECK((want.min-got.min).sq()<1e-12 && (want.max-got.max).sq()<1e-12);
    }
    // A running pose: both arms swung back beside the cape. A cape point must
    // not be pushed by a part of the arm that does not exist.
    auto const cape=skinCapePattern();
    CHECK(cape);
    std::puts("Arms swung back: furthest any cape point is from where v190b's cubes leave it, in blocks");
    double worst=0;
    for(double degrees:{20.,40.,60.}) {
        auto const body=playerBody({},0);
        Simulation want,got,old;
        CHECK(want.initialize(cape,body) && got.initialize(cape,body) && old.initialize(cape,body));
        double now=0,before=0;
        for(int i=0;i<60;++i) {
            CHECK(step(want,body,rig(body,body,degrees,java)));
            CHECK(step(got,body,rig(body,body,degrees,[](Cube const& c){return playerBox(c.name);})));
            CHECK(step(old,body,rig(body,body,degrees,previous)));
        }
        for(size_t i=0;i<cape->nodes().size();++i) {
            now=std::max(now,(*want.position(i)-*got.position(i)).sq());
            before=std::max(before,(*want.position(i)-*old.position(i)).sq());
        }
        std::printf("  %2.0f degrees: previous box %.3f, new box %.3f\n",degrees,std::sqrt(before),std::sqrt(now));
        CHECK(now<1e-12);
        worst=std::max(worst,before);
    }
    CHECK(worst>1e-4);
}

// Fall and dive speeds follow the game's own motion: 0.08 gravity, 0.98 drag.
static void falls() {
    auto const cape=skinCapePattern();
    std::puts("Falling 6 s: speed, resets with 3 block limit, resets now, hem moved from its rest pose (both)");
    double lift[2]{},length[2]{},top=0;
    int resets[2]{};
    for(int kind=0;kind<2;++kind) {
        auto const limit=[&](Vec a,Vec b) {return kind?detached(a,b):(b-a).sq()>9.;};
        double speed=0,height=1000;
        auto body=playerBody({0,height,0},0);
        Simulation sim;
        CHECK(sim.initialize(cape,body));
        for(int tick=0;tick<120;++tick) {
            speed=(speed+.08)*.98;
            height-=speed;
            auto const next=playerBody({0,height,0},0);
            bool const fresh=limit(body.origin,next.origin);
            if(fresh) {++resets[kind];CHECK(sim.initialize(cape,next));}
            CHECK(step(sim,next,rig(fresh?next:body,next,0,java)));
            body=next;
        }
        top=speed;
        for(size_t i=0;i<cape->nodes().size();++i)
            lift[kind]=std::max(lift[kind],std::sqrt((*sim.position(i)-body.apply(cape->nodes()[i].position)).sq()));
        for(size_t i=0;i<cape->nodes().size();++i) CHECK(sim.position(i)->valid());
        // Middle column, pin to hem. v190b stretches at speed as well: it
        // solves links in file order and never calls its sorting step.
        for(size_t i=5;i+11<cape->nodes().size();i+=11) length[kind]+=std::sqrt((*sim.position(i+11)-*sim.position(i)).sq());
    }
    std::printf("  %.2f blocks per tick, %d, %d, %.3f and %.3f\n",top,resets[0],resets[1],lift[0],lift[1]);
    std::printf("  cape length %.2f and %.2f, at rest %.2f\n",length[0],length[1],.9375);
    CHECK(top>3 && resets[0]>0 && resets[1]==0);
    CHECK(lift[1]>.5 && lift[1]>lift[0]*2);
    // The limit itself: squared distance above 1000 in one move.
    CHECK(!detached({},{31.6,0,0}) && detached({},{31.7,0,0}));
    CHECK(detached({},{std::nan(""),0,0}));
}

// Compare the bare-body control with the actual armoured anchor and draw path.
static void armour() {
    auto const cape=skinCapePattern();
    auto shell=java(cubes[1]);
    shell=detail::expand(shell,1./16.);
    unsigned inside=0,pinned=0,overlap=0,vertices=0;
    for(double pitch:{0.,45.,80.,-45.,-80.}) {
        auto body=playerBody({},0);
        body.rotation=then(body.rotation,turn(0,pitch));
        Simulation sim;
        CHECK(sim.initialize(cape,body));
        for(int i=0;i<80;++i) CHECK(step(sim,body,rig(body,body,0,java)));
        for(size_t i=0;i<cape->nodes().size();++i) {
            auto const p=body.local(*sim.position(i));
            bool const in=p.x>shell.min.x && p.x<shell.max.x && p.y>shell.min.y && p.y<shell.max.y &&
                          p.z>shell.min.z && p.z<shell.max.z;
            (cape->nodes()[i].locked()?pinned:inside)+=in;
        }
        auto const anchor=capeAnchor(body,true);
        CHECK(sim.initialize(cape,anchor));
        for(int i=0;i<80;++i) CHECK(step(sim,anchor,rig(body,body,0,java)));
        for(size_t i=0;i<cape->nodes().size();++i) if(cape->nodes()[i].locked())
            CHECK(!detail::inside(body.local(*sim.position(i)),shell));
        for(double alpha:{0.,.25,.5,.75,1.}) {
            CHECK(drawSkinCape(sim,*cape,body,true,alpha,[&](auto const& face,Vec,float) {
                for(auto const& v:face.vertices) {
                    ++vertices;
                    overlap+=detail::inside(body.local(v.position),shell);
                }
            },true));
        }
    }
    std::printf("Bare control inside armour: %u free, %u pinned. Armoured draw: %u of %u vertices inside\n",
                inside,pinned,overlap,vertices);
    CHECK(inside==0 && pinned>0);
    CHECK(vertices==5*5*320*3 && !overlap);
}

// Buoyancy and heavy drag belong to submerged eyes, not to wet feet.
static void wading() {
    auto const cape=skinCapePattern();
    double hem[2]{};
    for(bool water:{false,true}) {
        auto const body=playerBody({},0);
        Simulation sim;
        CHECK(sim.initialize(cape,body));
        for(int i=0;i<200;++i) CHECK(step(sim,body,rig(body,body,0,java),water));
        hem[water]=sim.position(cape->nodes().size()-1)->y;
    }
    std::printf("Hem height above the feet: %.2f in air, %.2f with the underwater setting\n",hem[0],hem[1]);
    CHECK(hem[1]-hem[0]>.3);
}
// A shading change on a running cape must not move the simulated cloth.
static void crosswind() {
    auto const cape=skinCapePattern();
    auto body=playerBody({},0);
    Simulation still,wind;
    CHECK(still.initialize(cape,body) && wind.initialize(cape,body));
    for(int tick=1;tick<=60;++tick) {
        auto next=playerBody({0,0,tick*.15},0);
        auto parts=rig(body,next,35*std::sin(.5*tick),java);
        Frame frame{next,parts};
        frame.localPlayer=true;
        CHECK(still.step(frame));
        frame.windDirection={1,0,0};
        frame.windStrength=.7f;
        CHECK(wind.step(frame));
        body=next;
    }
    auto const hem=cape->nodes().size()-6;
    double const drift=wind.position(hem)->x-still.position(hem)->x;
    CHECK(drift>.01);
    for(size_t i=0;i<11;++i)
        CHECK((*wind.position(i)-body.apply(cape->nodes()[i].position)).sq()<1e-12);
    std::vector<mesh::Vertex> flat;
    CHECK(wind.draw(.5,[&](auto const& tri,Vec,double){
        for(auto const& v:tri.vertices)flat.push_back(v);
    },false));
    size_t index=0,changed=0;
    CHECK(wind.draw(.5,[&](auto const& tri,Vec,double){
        for(auto const& v:tri.vertices) {
            auto const& before=flat.at(index++);
            CHECK((before.position-v.position).sq()==0.);
            changed+=(before.normal-v.normal).sq()>1.e-9;
        }
    },true));
    CHECK(index==960 && changed>0);
    std::printf("Crosswind hem displacement %.3f, changed normals %zu of %zu\n",drift,changed,index);
}
static void jointedArms() {
    for(auto side:{-1.,1.}) for(auto angle:{0.,30.,90.,-145.}) {
        auto part=side<0.?"right_arm":"left_arm";
        Pose pose{{53.,101.,-203.},then(turn(1,37.),turn(2,angle)),{.9375,1.25,.8}};
        auto const adjusted=armAttachment(pose,part,{6.*side,-1.70317,-.01514});
        Vec const centre=playerBox(part).center();
        Vec const expected=pose.apply(Vec{0.,6.-1.70317,0.}*(1./16.));
        CHECK((adjusted.apply(centre)-expected).sq()<1.e-16);
        for(Vec wrong: {Vec{5.*side,-2.,0.},Vec{5.*side,-2.5,0.},Vec{6.*side,-1.8,0.},
                        Vec{-6.*side,-1.70317,-.01514}})
            CHECK((armAttachment(pose,part,wrong).origin-pose.origin).sq()==0.);
        CHECK((armAttachment(pose,"body",{6.*side,-1.70317,-.01514}).origin-pose.origin).sq()==0.);
    }
}
// Follow a sprint through straight runs and corners. The torso animator can
// finish a pose before the matching simulation tick reaches the renderer.
static void sprint() {
    auto const cape=skinCapePattern();
    for(bool armored:{false,true}) {
        Vec feet{-.25,69.,-20.5};
        auto body=playerBody(feet,0.);
        Simulation sim;
        CHECK(sim.initialize(cape,capeAnchor(body,armored)));
        unsigned frames=0,pins=0,inside=0,over=0;
        double worst=0.,drift=0.;
        double yaw=0.;
        for(unsigned tick=0;tick<240;++tick) {
            auto const turnRate=tick%60>=54?15.:0.;
            yaw+=turnRate;
            double const radians=yaw*std::numbers::pi/180.;
            feet=feet+Vec{-std::sin(radians),0,std::cos(radians)}*.28;
            auto next=playerBody(feet,yaw);
            next.origin.y+=.035*std::sin(.85*tick);
            next.rotation=then(next.rotation,turn(0,12.+3.*std::cos(.85*tick)));
            auto parts=rig(body,next,45.*std::sin(.65*tick),java);
            CHECK(step(sim,capeAnchor(next,armored),parts));
            for(double alpha:{0.,.25,.5,.75,1.}) {
                Pose live=interpolate(body,next,alpha);
                live.rotation=next.rotation;
                live.origin.y=next.origin.y;
                auto const expected=capeAnchor(live,armored);
                std::array<Vec,187> grid{};
                unsigned tris=0;
                auto emit=[&](mesh::Triangle const& face,Vec,float){
                    auto const& corners=cape->faces()[face.source].corners;
                    for(unsigned j=0;j<3;++j)
                        grid[corners[j && tris%2 ? j+1:j].point]=face.vertices[j].position;
                    ++tris;
                };
                CHECK(drawSkinCape(sim,*cape,live,armored,alpha,emit,true));
                CHECK(tris==320);
                for(unsigned i=0;i<grid.size();++i) {
                    if(i<11){
                        ++pins;
                        drift=std::max(drift,(grid[i]-expected.apply(cape->nodes()[i].position)).sq());
                        double const length=std::sqrt((grid[i]-grid[i+11]).sq())*16./live.scale.y;
                        worst=std::max(worst,length);
                        over+=length>2.;
                    }
                    Vec p=live.local(grid[i]);
                    inside+=std::abs(p.x)<.25 && p.y>.00001 && p.y<.75 &&
                            std::abs(p.z)<(armored?.1875:.125)-.00001;
                }
                ++frames;
            }
            body=next;
        }
        std::printf("Sprint armour %d: %u frames, %u pins, drift %.7f, inside %u, collar max %.3f px, >2px %u\n",
                    armored,frames,pins,std::sqrt(drift),inside,worst,over);
        CHECK(frames==1200 && pins==13200 && drift<1.e-16 && !inside && !over);
    }
}
int main() {
    sprint();
    jointedArms();
    crosswind();
    boxes();
    falls();
    armour();
    wading();
    std::printf("%d checks failed\n",failures);
    return failures!=0;
}
