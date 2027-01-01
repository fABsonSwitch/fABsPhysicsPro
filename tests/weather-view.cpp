#include "WeatherView.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>

using namespace physics_pro;
namespace wp=physics_pro::weather_particles;
struct Mat {float m[16]{};};
struct Camera {Mat view,projection;Vector eye;};
using Axes=std::array<Vector,3>;
double inner(Vector a,Vector b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vector along(Axes const& a,double x,double y,double z) {
    return {a[0].x*x+a[1].x*y+a[2].x*z,a[0].y*x+a[1].y*y+a[2].y*z,a[0].z*x+a[1].z*y+a[2].z*z};
}
// right, up, back
Axes turn(double yaw,double pitch,double roll) {
    double const a=std::cos(yaw),b=std::sin(yaw),c=std::cos(pitch),d=std::sin(pitch),e=std::cos(roll),f=std::sin(roll);
    Vector const r{a,0,-b},u{b*d,c,a*d},k{b*c,-d,a*c};
    return {Vector{r.x*e+u.x*f,r.y*e+u.y*f,r.z*e+u.z*f},Vector{u.x*e-r.x*f,u.y*e-r.y*f,u.z*e-r.z*f},k};
}
struct Lens {double fov=70,aspect=2.5,shiftX=0,shiftY=0;bool left=false,reversed=false;};
Camera make(Vector eye,Axes axes,Lens lens,Vector bob={},bool absolute=false) {
    Camera out;out.eye=eye;
    if(lens.left) axes[2]={-axes[2].x,-axes[2].y,-axes[2].z};
    for(int r=0;r<3;++r) {
        double const t=r==0?bob.x:r==1?bob.y:bob.z;
        out.view.m[r]=float(axes[r].x);out.view.m[4+r]=float(axes[r].y);out.view.m[8+r]=float(axes[r].z);
        out.view.m[12+r]=float(t-(absolute?inner(axes[r],eye):0));
    }
    out.view.m[15]=1;
    double const f=1/std::tan(lens.fov*3.14159265358979/360),n=.05,far=1000,s=lens.left?1:-1;
    auto& p=out.projection.m;
    p[0]=float(f/lens.aspect);p[5]=float(f);p[8]=float(lens.shiftX);p[9]=float(lens.shiftY);p[11]=float(s);
    p[10]=float(lens.reversed?-s*n/(far-n):s*far/(far-n));p[14]=float(lens.reversed?far*n/(far-n):-far*n/(far-n));
    return out;
}
std::array<double,3> project(Camera const& c,Vector q,bool absolute) {
    if(!absolute) q={q.x-c.eye.x,q.y-c.eye.y,q.z-c.eye.z};
    double v[4],out[4];
    for(int r=0;r<4;++r) v[r]=c.view.m[r]*q.x+c.view.m[4+r]*q.y+c.view.m[8+r]*q.z+c.view.m[12+r];
    for(int r=0;r<4;++r) out[r]=c.projection.m[r]*v[0]+c.projection.m[4+r]*v[1]+c.projection.m[8+r]*v[2]+c.projection.m[12+r]*v[3];
    return {out[0],out[1],out[3]};
}
// A flat quad misses the screen for certain if all corners lie beyond the same
// clip plane. The planes are 1% wider than the screen to allow for jitter.
bool misses(Camera const& c,std::array<Vector,4> const& corners,bool absolute) {
    unsigned all=31;
    for(auto const& q:corners) {
        auto const [x,y,w]=project(c,q,absolute);
        unsigned out=w<0?16u:0u;
        if(x<-1.01*w) out|=1;
        if(x>1.01*w) out|=2;
        if(y<-1.01*w) out|=4;
        if(y>1.01*w) out|=8;
        all&=out;
    }
    return all!=0;
}
int main() {
    std::mt19937 random(8117);
    auto unit=[&]{return std::uniform_real_distribution<double>(0,1)(random);};
    auto between=[&](double a,double b){return a+(b-a)*unit();};
    size_t checked=0,hidden=0,visible=0,missed=0,corners=0;
    auto drops=[&](Vector eye,size_t count) {
        std::vector<FppPrecipitationV1> items;std::vector<uint32_t> seeds;
        while(items.size()<count) {
            double const x=between(-14,14),y=between(-14,14),z=between(-14,14);
            if(x*x+y*y+z*z>196) continue;
            uint32_t const kind=unit()<.8?FPP_RAIN:unit()<.5?FPP_SNOW:FPP_DUST;
            Vector const p{eye.x+x,eye.y+y,eye.z+z};
            // Terminal rain falls about three blocks a tick.
            Vector const v{between(-1,1),kind==FPP_RAIN?between(-3.,-.05):between(-.2,0),between(-1,1)};
            items.push_back({p.x+v.x,p.y+v.y,p.z+v.z,p.x,p.y,p.z,kind==FPP_RAIN?.23f:.14f,0xc8ffffffu,kind,1});
            seeds.push_back(random());
        }
        std::vector<wp::Row> rows;
        auto const ok=wp::collect(rows,items,seeds,[](Vector){return std::optional<wp::Light>{wp::Light{15,0,1}};});
        assert(ok && rows.size()==count);
        return rows;
    };
    auto check=[&](std::vector<wp::Row> const& rows,Camera const& c,float t,bool absolute=false) {
        wp::View const view(c.view.m,c.projection.m,c.eye);
        assert(view);
        size_t next=0,seen=0,flushed=0;
        std::vector<size_t> groups;
        std::vector<bool> drawn(rows.size());
        auto const before=rows;
        wp::visit(rows,c.eye,t,view,[&](wp::Row const& row,wp::Pose const& pose) {
            // Stored order, and the pose the complete draw would use.
            size_t const at=size_t(&row-rows.data());
            assert(at>=next);next=at+1;
            auto const direct=wp::interpolate(row,c.eye,t);
            assert(!std::memcmp(&direct.world,&pose.world,sizeof(pose.world)) &&
                   !std::memcmp(&direct.basis,&pose.basis,sizeof(pose.basis)));
            drawn[at]=true;
            ++seen;
        },[&](size_t n){assert(n && n<=wp::batchLimit);groups.push_back(n);flushed+=n;});
        assert(seen==flushed && groups.size()<=(rows.size()+wp::batchLimit-1)/wp::batchLimit);
        assert(!std::memcmp(before.data(),rows.data(),rows.size()*sizeof(wp::Row)));
        for(auto const& row:rows) {
            auto const pose=wp::interpolate(row,c.eye,t);
            bool const gone=view.hidden(pose.world,row.size,c.eye);
            assert(drawn[size_t(&row-rows.data())]==!gone);
            ++checked;
            Axes axes;
            auto const& b=pose.basis;
            if(row.kind==FPP_RAIN) axes={Vector{b.right.x,b.right.y,b.right.z},Vector{b.up.x,b.up.y,b.up.z},Vector{b.normal.x,b.normal.y,b.normal.z}};
            else axes=turn(between(0,7),between(-1.5,1.5),between(0,7));
            Vector const w{float(pose.world.x),float(pose.world.y),float(pose.world.z)};
            // Full and half extents.
            for(double half:{row.size*.5,double(row.size)}) {
                std::array<Vector,4> quad;
                for(int i=0;i<4;++i) {
                    auto const d=along(axes,(i&1)?half:-half,(i&2)?half:-half,0);
                    quad[i]={w.x+d.x,w.y+d.y,w.z+d.z};
                }
                bool const off=misses(c,quad,absolute);
                if(gone) {assert(off);++corners;}
                else if(off && half<row.size) ++missed;
            }
            gone?++hidden:++visible;
        }
    };
    // Every direction, roll, lens, handedness and depth convention, with view
    // bobbing and cameras behind or beside a player.
    for(int i=0;i<1500;++i) {
        Vector const player{between(-3000,3000),between(60,200),between(-3000,3000)};
        auto const rows=drops(player,300);
        auto const axes=turn(between(0,6.3),i%17==0?(i%2?1.5707:-1.5707):between(-1.57,1.57),i%3?0:between(-.4,.4));
        Vector eye=player;
        if(i%4==1) {auto d=along(axes,0,0,between(0,4));eye={player.x+d.x,player.y+d.y,player.z+d.z};}
        if(i%4==2) {auto d=along(axes,i%8==2?.8:-.8,.3,between(.5,4));eye={player.x+d.x,player.y+d.y,player.z+d.z};}
        if(i%4==3) {auto d=along(axes,0,0,-between(0,4));eye={player.x+d.x,player.y+d.y,player.z+d.z};}
        // The adapter receives the eye in single precision.
        eye={float(eye.x),float(eye.y),float(eye.z)};
        Lens lens{between(20,150),between(.5,4),i%5?0:between(-.3,.3),i%5?0:between(-.3,.3),i%2==1,i%6>2};
        Vector const bob=i%2?Vector{between(-.1,.1),between(-.1,.1),between(-.1,.1)}:Vector{};
        check(rows,make(eye,axes,lens,bob),float(unit()));
        check(rows,make(eye,axes,lens,bob,true),float(unit()),true);
    }
    // Coordinates at which floats are a whole block or more apart.
    for(double far:{100000.,1000000.,8000000.,29999000.}) for(int i=0;i<60;++i) {
        Vector const eye{float(far),90,float(-far)};
        check(drops(eye,300),make(eye,turn(between(0,6.3),between(-1.5,1.5),0),{}),float(unit()));
    }
    // A replay seek or export camera jumps without a new simulation frame. Two
    // split-screen players see the same rows, one after another.
    {
        Vector const player{120,80,-40};
        auto const rows=drops(player,5000);
        for(int i=0;i<40;++i) {
            Vector const eye{float(player.x+between(-60,60)),float(player.y+between(-20,60)),float(player.z+between(-60,60))};
            for(Lens lens:{Lens{70,1.25},Lens{95,5.},Lens{30,16./9}})
                check(rows,make(eye,turn(between(0,6.3),between(-1.5,1.5),0),lens),i%3?float(unit()):float(i%2));
        }
        // Away from the rain nothing is submitted.
        auto const away=make({120,80,-140},turn(.01,0,0),{});
        wp::View const view(away.view.m,away.projection.m,away.eye);
        size_t calls=0;
        wp::visit(rows,away.eye,.5f,view,[&](auto const&,auto const&){++calls;},[&](size_t){++calls;});
        assert(view && calls==0);
        auto const facing=make({120,80,-140},turn(3.14159265,0,0),{});
        wp::View const toward(facing.view.m,facing.projection.m,facing.eye);
        size_t seen=0;
        wp::visit(rows,facing.eye,.5f,toward,[&](auto const&,auto const&){++seen;},[](size_t){});
        assert(toward && seen==rows.size());
    }
    // Bedrock uses an identity rotation at pitch 0 and yaw -180. Test the
    // exact direction, neighbouring angles and a missing projection.
    {
        Vector const eye{612.5,147.62,-3516.4};
        auto const rows=drops(eye,9000);
        auto const before=hidden;
        for(double yaw:{0.,-1e-6,1e-6}) for(bool absolute:{false,true}) {
            auto const c=make(eye,turn(yaw,0,0),{}, {},absolute);
            check(rows,c,.5f,absolute);
        }
        assert(hidden-before>rows.size()*3);
        auto c=make(eye,turn(0,0,0),{});
        c.projection.m[0]=.5951516f;
        c.projection.m[5]=1.5398651f;
        c.projection.m[14]=-.050000496f;
        check(rows,c,.5f);
        for(int i:{0,5,11,14}) {
            auto bad=c;bad.projection.m[i]=0;
            assert(!wp::View(bad.view.m,bad.projection.m,eye));
        }
        c.projection.m[15]=1;
        assert(!wp::View(c.view.m,c.projection.m,eye));
    }
    // Anything unusual draws every row, in the original batches.
    {
        Vector const eye{50,90,70};
        auto const rows=drops(eye,9000);
        auto const good=make(eye,turn(.4,.2,0),{});
        auto all=[&](Camera const& c) {
            wp::View const view(c.view.m,c.projection.m,c.eye);
            assert(!view);
            std::vector<size_t> groups;size_t count=0;
            wp::visit(rows,eye,.3f,view,[&](auto const& row,auto const&){assert(&row==&rows[count]);++count;},[&](size_t n){groups.push_back(n);});
            assert(count==9000 && groups==(std::vector<size_t>{4096,4096,808}));
        };
        for(int i=0;i<16;++i) for(float bad:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
            auto c=good;c.view.m[i]=bad;all(c);
            c=good;c.projection.m[i]=bad;all(c);
        }
        auto c=good;c.view=Mat{};for(int i=0;i<4;++i) c.view.m[i*5]=1;
        c.projection=c.view;all(c);
        c=good;c.view=Mat{};all(c);
        c=good;c.projection=Mat{};all(c);
        // Orthographic
        c=good;c.projection=Mat{};for(int i=0;i<4;++i) c.projection.m[i*5]=.1f;
        all(c);
        // Stretched or detached view
        c=good;for(int i=0;i<4;++i) c.view.m[i]*=1.2f;
        all(c);
        c=good;c.view.m[12]=20;all(c);
        c=good;c.eye.x=std::numeric_limits<double>::quiet_NaN();all(c);
        c=good;c.eye={3,2,1};all(c);
        Vector const far{200000,90,200000};
        all(make(far,turn(.4,.2,0),{},{},true));
        wp::View const view(good.view.m,good.projection.m,eye);
        assert(view && !view.hidden({std::numeric_limits<double>::quiet_NaN(),0,0},.23f,eye));
        size_t calls=0;
        wp::visit({},eye,.5f,view,[&](auto const&,auto const&){++calls;},[&](size_t){++calls;});
        assert(!calls);
    }
    assert(hidden>checked/4 && visible>checked/50);
    std::printf("%zu views of drops, %zu hidden with %zu quads proven off screen, %zu drawn, %zu of those off screen\n",
        checked,hidden,corners,visible,missed);
}
