#pragma once
#include "WeatherParticleBatch.h"
#include <array>
#include <limits>

// Skips weather quads that cannot touch the screen. Every doubtful case keeps
// the quad, so the result differs from drawing everything only in cost.
namespace physics_pro::weather_particles {
class View {
    struct Plane {double x{},y{},z{},w{};};
    std::array<Plane,5> planes{};
    bool active{};

public:
    // Half again the edge covers the corners in every orientation whether the
    // renderer reads the size as a full or a half extent (sqrt(2) at most).
    static constexpr double corner=1.5;
    // Blocks added to each bound, and the part of the screen kept beyond each
    // edge. Both are far above a shader pack's subpixel jitter.
    static constexpr double slack=0.125,border=0.02;
    // Largest distance between the eye and the origin of the view matrix.
    static constexpr double offset=8.;

    View()=default;
    // Column-major matrices of the draw about to be submitted. Their product
    // alone decides visibility, so any camera position, roll, field of view,
    // handedness and depth convention works without naming a camera mode.
    View(float const* view,float const* projection,Vector eye) {
        double v[16],p[16];
        for(int i=0;i<16;++i) {
            v[i]=view[i];p[i]=projection[i];
            if(!std::isfinite(v[i]) || !std::isfinite(p[i])) return;
        }
        if(!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z)) return;
        if(v[3]!=0. || v[7]!=0. || v[11]!=0. || v[15]!=1.) return;
        bool identity=true;
        for(int a=0;a<3;++a) for(int b=0;b<3;++b) {
            double const d=v[a*4]*v[b*4]+v[a*4+1]*v[b*4+1]+v[a*4+2]*v[b*4+2];
            if(!(std::abs(d-(a==b))<.01)) return;
            identity=identity && v[a*4+b]==double(a==b);
        }
        // The world particle pass uses one matrix even for an active camera.
        // Looking due north at zero pitch is an identity rotation. Require a
        // perspective lens to distinguish it from two untouched stacks.
        if(identity && !(p[0]>0. && p[5]>0. && p[3]==0. && p[7]==0. &&
                         std::abs(p[11])==1. && p[14]!=0. && p[15]==0.)) return;
        // Vertices are relative to the eye or absolute. Exactly one of the two
        // must put the eye near the view origin.
        auto reach=[&](Vector q) {
            double sum=0;
            for(int r=0;r<3;++r) {
                double const c=v[r]*q.x+v[4+r]*q.y+v[8+r]*q.z+v[12+r];
                sum+=c*c;
            }
            return std::sqrt(sum);
        };
        double const relative=reach({0,0,0}),absolute=reach(eye);
        bool const local=relative<=offset && absolute>4*offset;
        // Float translations are too coarse for the absolute form far out.
        bool const world=absolute<=offset && relative>4*offset &&
            std::max({std::abs(eye.x),std::abs(eye.y),std::abs(eye.z)})<=100000.;
        if(!local && !world) return;
        double clip[4][4];
        for(int r=0;r<4;++r) for(int c=0;c<4;++c)
            clip[r][c]=p[r]*v[c*4]+p[4+r]*v[c*4+1]+p[8+r]*v[c*4+2]+p[12+r]*v[c*4+3];
        for(int i=0;i<5;++i) {
            double n[4];
            for(int c=0;c<4;++c)
                n[c]=i==4 ? clip[3][c] : (1.+border)*clip[3][c]+(i&1?-1.:1.)*clip[i/2][c];
            if(world) n[3]+=n[0]*eye.x+n[1]*eye.y+n[2]*eye.z;
            double const length=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
            if(!(length>1e-6) || !std::isfinite(length+n[3])) return;
            planes[i]={n[0]/length,n[1]/length,n[2]/length,n[3]/length};
        }
        active=true;
    }
    explicit operator bool() const {return active;}

    // True only if a sphere around the whole quad is outside one side of the
    // view. The center is rounded the way the particle record stores it.
    bool hidden(Vector center,float size,Vector eye) const {
        if(!active) return false;
        double const wx=float(center.x),wy=float(center.y),wz=float(center.z);
        double const x=wx-eye.x,y=wy-eye.y,z=wz-eye.z;
        double const radius=size*corner+slack+
            4*double(std::numeric_limits<float>::epsilon())*(std::abs(wx)+std::abs(wy)+std::abs(wz));
        // Drops arrive in no useful order, so avoid a branch per side.
        auto beyond=[&](Plane const& p){return unsigned(p.x*x+p.y*y+p.z*z+p.w<-radius);};
        return (beyond(planes[0])|beyond(planes[1])|beyond(planes[2])|beyond(planes[3])|beyond(planes[4]))!=0;
    }
};

// Visit the visible rows in their stored order. Each source batch is flushed
// separately, so drops that blend together keep the grouping they had before.
// A batch with nothing visible is not submitted.
template<class Emit,class Flush>
void visit(std::span<Row const> rows,Vector eye,float t,View const& view,Emit&& emit,Flush&& flush) {
    for(size_t first=0;first<rows.size();first+=batchLimit) {
        size_t kept=0;
        for(auto const& row:rows.subspan(first,std::min(batchLimit,rows.size()-first))) {
            if(view.hidden(center(row,t),row.size,eye)) continue;
            emit(row,interpolate(row,eye,t));
            ++kept;
        }
        if(kept) flush(kept);
    }
}
}
