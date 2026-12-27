#pragma once
#include "LiquidCollision.h"
#include <numbers>
#include <stdexcept>
#include <vector>

namespace physics_pro::liquid {
struct Config {
    float radius=.075f,viscosity=.08f,friction=.3f,lifetime=6.f,variance=3.f,shrink=1.f;
    V gravity{0,-9.81f,0};
    int amount=4;
    uint32_t capacity=4096; // CPU budget, independently adjustable
};
struct Response {
    float historyBlend,damping,tangent;
    explicit Response(Config const& c)
        :historyBlend(std::clamp(c.viscosity,0.f,.35f)),
         damping(std::clamp(.9985f-std::max(0.f,c.viscosity)*.012f,.9f,.9999f)),
         tangent(std::clamp(.6f-std::clamp(c.friction,0.f,1.f),0.f,1.f)) {}
};
struct Particle {
    V position,previous,velocity; // blocks from origin, blocks/second
    float life{};
    uint32_t identity{};
};
struct Instance {Vector previous,position;float radius;uint32_t id;};
struct Tick {uint32_t admitted{},expired{},water{},magma{},missing{},retired{};};
struct Kernels {
    float h,h2,mass,poly,spiky,invQ,epsilon,limit,pressure;
    explicit Kernels(float size) {
        auto d=size*1.4137931f;
        h=size*2.689655f;h2=h*h;
        mass=1000.f*d*d*d;
        poly=float(315./(64.*std::numbers::pi*std::pow(double(h),9.)));
        spiky=float(-45./(std::numbers::pi*std::pow(double(h),6.)));
        invQ=1.f/std::max(1.e-8f,density((.3f*h)*(.3f*h)));
        float factor=size/.145f;factor*=factor;
        epsilon=120.f/factor;limit=.1f*factor;pressure=.0025f*factor;
    }
    float density(float distance2) const {
        float x=std::max(0.f,h2-distance2);
        return poly*x*x*x;
    }
    V gradient(V r,float d2) const {
        if(d2<=1.e-12f || d2>=h2) return {};
        float d=std::sqrt(d2),a=h-d;
        return r*(spiky*a*a/d);
    }
};
inline uint32_t mixBits(uint32_t x) {
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;
}
inline float unitFloat(uint32_t x) {return float(mixBits(x)>>8)*(1.f/16777216.f);}
inline uint32_t spatialHash(BlockKey k) {
    return uint32_t(k.x)*73856093u ^ uint32_t(k.y)*19349663u ^ uint32_t(k.z)*83492791u;
}

// One 25 ms snapshot, with a fresh epoch for every step. Cache plain values
// only. The caller is still authoritative on misses and after the step.
class VoxelFrame {
    struct Entry {BlockKey key;uint32_t epoch;Voxel type;uint8_t mask;};
    std::vector<Entry> table;
    uint32_t epoch=0;
    static constexpr uint32_t capacity=2048;
    Entry& slot(BlockKey key) {
        auto const hash=uint32_t(key.x)*0x9e3779b9u+uint32_t(key.y)*0x85ebca6bu+
                        uint32_t(key.z)*0xc2b2ae35u;
        return table[hash>>(32-11)];
    }
public:
    template<class Read> struct View {
        VoxelFrame& frame;
        Read& source;
        Voxel operator()(BlockKey key) {
            auto& row=frame.slot(key);
            if(row.epoch!=frame.epoch || row.key!=key) row={key,frame.epoch,source(key),0xff};
            return row.type;
        }
        uint32_t solidMask(BlockKey key) {
            auto& row=frame.slot(key);
            if(row.epoch==frame.epoch && row.key==key && row.mask!=0xff) return row.mask;
            uint32_t mask=0;
            for(unsigned i=0;i<6;++i) if((*this)(plus(key,offsets[i]))==Voxel::Solid) mask|=1u<<i;
            // Neighbor queries can collide with this key. Restore all fields.
            row={key,frame.epoch,Voxel::Solid,uint8_t(mask)};
            return mask;
        }
    };
    template<class Read> View<Read> begin(Read& source) {
        if(table.empty()) table.resize(capacity);
        if(++epoch==0) {for(auto& e:table) e.epoch=0;++epoch;}
        return {*this,source};
    }
};

class Solver {
    Config config;
    Kernels kernel;
    BlockKey anchor{};
    uint32_t cursor=0,sequence=0,segment=0,pending=0,overwritten=0;
    struct Node {BlockKey key;int slot;float lambda;V delta;uint32_t begin,end;};
    // Density and correction read identical positions within one iteration.
    // Reuse the exact accepted gradients and artificial-pressure terms, not
    // stale cell membership after the next position update.
    struct Neighbor {int index; V gradient; float artificial;};
    // Cache the complete 192-term correction for a full native CPU budget.
    // This storage grows with actual overlap, never with the requested cap.
    static constexpr int stencilLimit=4096;
    static constexpr size_t neighborLimit=size_t(stencilLimit)*192;
    std::vector<Neighbor> neighbors;
    VoxelFrame voxelFrame;
    std::vector<Particle> particles;
    std::vector<Node> grid;
    std::vector<int> head;
    static Config validate(Config c) {
        if(!std::isfinite(c.radius) || !std::isfinite(c.viscosity) || !std::isfinite(c.friction) ||
           !std::isfinite(c.lifetime) || !std::isfinite(c.variance) || !std::isfinite(c.shrink) ||
           !std::isfinite(c.gravity.square()) || c.capacity>4194304 || !c.capacity || c.amount<0)
            throw std::invalid_argument("Invalid liquid configuration");
        c.radius=std::clamp(c.radius,.025f,.25f);
        c.shrink=std::max(c.shrink,.05f);
        c.lifetime=std::max(0.f,c.lifetime);
        c.variance=std::max(0.f,c.variance);
        if(!std::isfinite(c.lifetime+c.variance)) throw std::invalid_argument("Liquid lifetime overflow");
        return c;
    }
    float radius(Particle const& p) const {return .72f*config.radius*std::clamp(p.life/config.shrink,0.f,1.f);}
    static bool safe(V p) {
        return std::abs(p.x)<65536 && std::abs(p.y)<65536 && std::abs(p.z)<65536;
    }
    Particle create(Batch b,uint32_t seed) const {
        constexpr V normals[]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        V const dir=normals[unsigned(b.outlet)];
        V const tangent=dir.cross(dir.y==0?V{0,1,0}:V{1,0,0}),bitangent=dir.cross(tangent);
        float const angle=unitFloat(seed^0x68bc21ebu)*(2.f*std::numbers::pi_v<float>);
        float const r=.4f*std::sqrt(unitFloat(seed^0x02e5be93u));
        auto const offset=tangent*(r*std::cos(angle))+bitangent*(r*std::sin(angle));
        auto const key=b.spawnCell;
        V const center{float(key.x-anchor.x)+.5f,float(key.y-anchor.y)+.5f,float(key.z-anchor.z)+.5f};
        auto const p=center+dir*(.5f+1.1f*.72f*config.radius)+offset;
        auto const v=dir*(3.2f*(.92f+.16f*unitFloat(seed^0x967a889bu)))+offset*.12f;
        float const life=std::max(config.shrink+.05f,config.lifetime+unitFloat(seed^0x51ed270bu)*config.variance);
        return {p,p,v,life,mixBits(seed)};
    }
    size_t bucket(BlockKey key) const {return spatialHash(key)&(head.size()-1);}
    BlockKey gridCell(V p) const {
        return cell({p.x/kernel.h,p.y/kernel.h,p.z/kernel.h});
    }
    // The hash chains now contain occupied cells, not individual particles.
    // Compute each cell's set of nonempty neighbors once. Neighbors are always
    // visited z/y/x, then in ascending particle order within that cell.
    struct Cell {
        BlockKey key;
        int next;
        unsigned begin,end;
    };
    struct Visit {unsigned begin,end; unsigned char x,y,z;};
    struct Stencil {
        unsigned count;
        Visit visits[27];
    };
    struct Packed {
        V p;int index;
    };
    std::vector<Cell> cells;
    std::vector<Stencil> stencils;
    std::vector<Packed> packed;
    int findCell(BlockKey key) const {
        for(int j=head[bucket(key)];j>=0;j=cells[j].next)
            if(cells[j].key==key) return j;
        return -1;
    }
    void index() {
        size_t n=64;
        while(n<particles.size()*4) n*=2;
        head.assign(n,-1);
        grid.resize(particles.size());
        if(cells.size()<particles.size()) cells.resize(particles.size());
        int used=0;
        packed.resize(particles.size());
        for(int i=int(particles.size())-1;i>=0;--i) {
            auto& g=grid[i];
            g.key=gridCell(particles[i].position);
            int idx=findCell(g.key);
            if(idx<0) {
                auto& first=head[bucket(g.key)];
                idx=used++;
                auto& slot=cells[idx];
                slot.key=g.key;slot.next=first;slot.end=0;
                first=idx;
            }
            g.slot=idx;
            ++cells[idx].end;
        }
        // Prefix sums give exclusive ends. Scatter backwards to retain the
        // original ascending order within each cell and the exact float sums.
        unsigned at=0;
        for(int i=0;i<used;++i) {
            auto& slot=cells[i];
            at+=slot.end;
            slot.begin=slot.end=at;
        }
        for(int i=int(particles.size())-1;i>=0;--i)
            packed[--cells[grid[i].slot].begin]={particles[i].position,i};
        auto const cached=std::min(stencilLimit,used);
        if(stencils.size()<size_t(cached)) stencils.resize(cached);
        for(int i=0;i<cached;++i) {
            auto const& slot=cells[i];
            auto& stencil=stencils[i];
            stencil.count=0;
            for(int z=0;z<3;++z) for(int y=0;y<3;++y) for(int x=0;x<3;++x) {
                auto const index=findCell(plus(slot.key,{x-1,y-1,z-1}));
                if(index>=0)
                    stencil.visits[stencil.count++]={cells[index].begin,cells[index].end,uint8_t(x),uint8_t(y),uint8_t(z)};
            }
        }
    }
    template<class Fn>
    void nearParticles(size_t i,Fn fn) const {
        V const p=particles[i].position;
        auto const q=gridCell(p);
        float dist[3][3]{};
        int const coord[]={q.x,q.y,q.z};
        for(int axis=0;axis<3;++axis) for(int dir=0;dir<3;++dir) {
            float const lo=float(coord[axis]+dir-1)*kernel.h;
            float const d=p[axis]-std::clamp(p[axis],lo,lo+kernel.h);
            dist[axis][dir]=d*d;
        }
        int visited=0;
        auto visit=[&](unsigned first,unsigned last) {
            for(unsigned k=first;k<last;++k) {
                auto const j=packed[k].index;
                if(size_t(j)==i) continue;
                V const r=p-packed[k].p;
                float const d=r.square();
                if(d>=kernel.h2) continue;
                fn(j,r,d);
                if(++visited>=192) return false;
            }
            return true;
        };
        // The pressure correction or collision sweep may have moved this
        // particle. Query the new center against the *original* index.
        int const idx=q==grid[i].key?grid[i].slot:findCell(q);
        if(idx>=0 && idx<stencilLimit) {
            auto const& slot=stencils[idx];
            for(unsigned k=0;k<slot.count;++k) {
                auto const& h=slot.visits[k];
                if(dist[0][h.x]+dist[1][h.y]+dist[2][h.z]<kernel.h2 && !visit(h.begin,h.end)) return;
            }
        } else {
            for(int z=0;z<3;++z) for(int y=0;y<3;++y) for(int x=0;x<3;++x) {
                if(dist[0][x]+dist[1][y]+dist[2][z]>=kernel.h2) continue;
                int const j=findCell(plus(q,{x-1,y-1,z-1}));
                if(j>=0 && !visit(cells[j].begin,cells[j].end)) return;
            }
        }
    }
    void pressure() {
        float const scale=kernel.mass/1000.f;
        neighbors.clear();
        auto artificial=[&](float density) {
            float const ratio=density*kernel.invQ;
            float const square=ratio*ratio;
            return kernel.pressure*square*square;
        };
        for(size_t i=0;i<particles.size();++i) {
            if(particles[i].life<=0) continue;
            auto& node=grid[i];
            bool const remember=neighbors.size()+192<=neighborLimit;
            node.begin=uint32_t(neighbors.size());
            V grad{};
            float rho=kernel.mass*kernel.density(0),squares=0;
            nearParticles(i,[&](int j,V r,float d) {
                float const density=kernel.density(d);
                auto const gradient=kernel.gradient(r,d);
                if(remember) neighbors.push_back({j,gradient,artificial(density)});
                rho+=kernel.mass*density;
                auto g=gradient*scale;
                grad=grad+g;
                squares+=g.square();
            });
            node.end=remember ? uint32_t(neighbors.size()) : UINT32_MAX;
            float a=(1.f-rho/1000.f)/(squares+grad.square()+kernel.epsilon);
            grid[i].lambda=std::clamp(a,-kernel.limit,kernel.limit);
        }
        for(size_t i=0;i<particles.size();++i) {
            if(particles[i].life<=0) continue;
            V total{};
            auto const& node=grid[i];
            auto add=[&](Neighbor const& n) {
                total=total+n.gradient*(node.lambda+grid[n.index].lambda-n.artificial);
            };
            if(node.end==UINT32_MAX) {
                nearParticles(i,[&](int j,V r,float d) {
                    add({j,kernel.gradient(r,d),artificial(kernel.density(d))});
                });
            } else for(auto k=node.begin;k<node.end;++k) add(neighbors[k]);
            grid[i].delta=(total*scale).limited(.12f*kernel.h);
        }
    }
    void compact() {
        auto const old=particles.size();
        std::erase_if(particles,[](auto const& p){return !(p.life>0);});
        if(old!=particles.size()) cursor=uint32_t(particles.size())%config.capacity;
    }
public:
    explicit Solver(Config settings={}) :config(validate(settings)),kernel(config.radius) {}
    void clear() {particles.clear();cursor=sequence=segment=pending=overwritten=0;anchor={};}
    Config const& settings() const {return config;}
    bool setGravity(V value) {
        if(!std::isfinite(value.square())) return false;
        config.gravity=value;
        return true;
    }
    BlockKey origin() const {return anchor;}
    std::span<Particle const> data() const {return particles;}
    Vector world(V p) const {return {anchor.x+double(p.x),anchor.y+double(p.y),anchor.z+double(p.z)};}
    template<class Draw> void positions(Draw&& draw) const {
        for(auto const& p:particles) {
            auto const old=(p.position-p.previous).square()>1.2f*1.2f?p.position:p.previous;
            draw(Instance{world(old),world(p.position),config.radius*1.62f*std::min(1.f,p.life/config.shrink),p.identity});
        }
    }
    uint32_t enqueue(Batch b) {
        if(!b.spawnCell.valid() || !b.count || unsigned(b.outlet)>=6 || pending>=pendingLimit) return 0;
        if(particles.empty()) anchor=b.spawnCell;
        if(!safe({float(b.spawnCell.x-anchor.x),float(b.spawnCell.y-anchor.y),float(b.spawnCell.z-anchor.z)})) return 0;
        auto const count=std::min(b.count,pendingLimit-pending);
        uint32_t left=std::min(count,config.capacity);
        while(left) {
            uint32_t n=std::min(left,config.capacity-cursor);
            for(uint32_t i=0;i<n;++i) {
                auto p=create(b,cursor+i+sequence);
                if(cursor+i>=particles.size()) particles.push_back(p);
                else {particles[cursor+i]=p;++overwritten;}
            }
            cursor=(cursor+n)%config.capacity;segment+=n;left-=n;
            if(!cursor) {sequence+=segment;segment=0;}
        }
        pending+=count;
        return count;
    }
    template<class Read,class Sink>
    Tick advance(Read&& source,Sink&& sink) {
        Tick result{pending,0,0,0,0,overwritten};
        sequence+=segment;segment=0;
        pending=overwritten=0;
        if(particles.empty()) return result;
        auto read=voxelFrame.begin(source);
        auto consume=[&](Particle& p,Contact c) {
            if(c.type==Voxel::Water) ++result.water;
            else if(c.type==Voxel::Magma) ++result.magma;
            else ++result.missing;
            if(c.type!=Voxel::Missing) sink(c,world(p.position));
            p.life=0.f;
        };
        using collision::Stage;
        for(auto& p:particles) {
            p.life-=timeStep;
            if(p.life<=0) {++result.expired;continue;}
            p.previous=p.position;
            p.velocity=p.velocity+config.gravity*timeStep;
            p.position=p.position+p.velocity*timeStep;
            if(!safe(p.position)) {p.life=0.f;++result.missing;continue;}
            Contact contact;
            if(!collision::process<Stage::Integrate>(p.position,p.previous,radius(p),anchor,read,&contact))
                consume(p,contact);
        }
        compact();
        if(particles.empty()) return result;
        index();
        for(int iteration=0;iteration<2;++iteration) {
            // Keep the Java step's cell membership, refresh only positions.
            if(iteration) for(auto& item:packed) item.p=particles[item.index].position;
            pressure();
            for(size_t i=0;i<particles.size();++i) {
                auto& p=particles[i];
                auto old=p.position;
                p.position=p.position+grid[i].delta;
                collision::process<Stage::Apply>(p.position,old,radius(p),anchor,read);
            }
        }
        Response const response(config);
        for(auto& p:particles) {
            float const r=radius(p);
            collision::Normals normals;
            Contact contact;
            if(!collision::process<Stage::Final>(p.position,p.position,r,anchor,read,&contact,&normals,
                                                 r+1.2413794f*config.radius)) {
                consume(p,contact);continue;
            }
            auto projection=((p.position-p.previous)*(1.f/timeStep)-p.velocity).limited(2.4f);
            for(int k=0;k<normals.count;++k) {
                auto const n=normals.data[k],normal=n*projection.dot(n);
                projection=normal+(projection-normal)*response.tangent;
            }
            auto velocity=(p.velocity+projection*(1.f-response.historyBlend))*response.damping;
            for(int k=0;k<normals.count;++k) {
                auto const n=normals.data[k];
                float const speed=velocity.dot(n);
                velocity=velocity+n*(std::clamp(speed,0.f,2.f)-speed);
            }
            p.velocity=velocity.limited(24.f);
        }
        compact();
        return result;
    }
};
}
