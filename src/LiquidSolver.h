#pragma once
#include "LiquidCollision.h"
#include "PhysicsJobs.h"
#include <numbers>
#include <stdexcept>
#include <vector>
#if !defined(FPP_LIQUID_SCALAR) && (defined(_M_X64) || defined(__SSE2__))
#define FPP_LIQUID_SSE2 1
#include <emmintrin.h>
#include "LiquidWide.h"
#endif
#include <atomic>

namespace physics_pro::liquid {
// Four independent IEEE operations. No reciprocal estimates, fused operations
// or horizontal sums, so every lane matches the one-at-a-time expression.
#ifdef FPP_LIQUID_SSE2
struct Lanes {
    __m128 v;
    static Lanes all(float x) {return {_mm_set1_ps(x)};}
    static Lanes load(float const* p) {return {_mm_loadu_ps(p)};}
    void store(float* p) const {_mm_storeu_ps(p,v);}
    Lanes operator+(Lanes b) const {return {_mm_add_ps(v,b.v)};}
    Lanes operator-(Lanes b) const {return {_mm_sub_ps(v,b.v)};}
    Lanes operator*(Lanes b) const {return {_mm_mul_ps(v,b.v)};}
    Lanes operator/(Lanes b) const {return {_mm_div_ps(v,b.v)};}
    Lanes root() const {return {_mm_sqrt_ps(v)};}
    unsigned below(Lanes b) const {return unsigned(_mm_movemask_ps(_mm_cmpnge_ps(v,b.v)));}
    // Keep lanes whose value exceeds the limit, zero the others.
    Lanes above(Lanes value,Lanes limit) const {return {_mm_and_ps(v,_mm_cmpnle_ps(value.v,limit.v))};}
    static void transpose(Lanes& a,Lanes& b,Lanes& c,Lanes& d) {_MM_TRANSPOSE4_PS(a.v,b.v,c.v,d.v);}
};
#else
struct Lanes {
    float v[4];
    template<class F> static Lanes each(F f) {return {{f(0),f(1),f(2),f(3)}};}
    static Lanes all(float x) {return {{x,x,x,x}};}
    static Lanes load(float const* p) {return {{p[0],p[1],p[2],p[3]}};}
    void store(float* p) const {for(int i=0;i<4;++i) p[i]=v[i];}
    Lanes operator+(Lanes b) const {return each([&](int i){return v[i]+b.v[i];});}
    Lanes operator-(Lanes b) const {return each([&](int i){return v[i]-b.v[i];});}
    Lanes operator*(Lanes b) const {return each([&](int i){return v[i]*b.v[i];});}
    Lanes operator/(Lanes b) const {return each([&](int i){return v[i]/b.v[i];});}
    Lanes root() const {return each([&](int i){return std::sqrt(v[i]);});}
    unsigned below(Lanes b) const {
        unsigned mask=0;
        for(int i=0;i<4;++i) mask|=unsigned(!(v[i]>=b.v[i]))<<i;
        return mask;
    }
    Lanes above(Lanes value,Lanes limit) const {return each([&](int i){return value.v[i]<=limit.v[i]?0.f:v[i];});}
    static void transpose(Lanes& a,Lanes& b,Lanes& c,Lanes& d) {
        Lanes const old[]{a,b,c,d};
        Lanes* rows[]{&a,&b,&c,&d};
        for(int i=0;i<4;++i) for(int j=0;j<4;++j) rows[i]->v[j]=old[j].v[i];
    }
};
#endif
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
        // The span stays valid until the source is asked about another cell.
        auto boxes(BlockKey key) requires requires(Read& r) {r.boxes(key);} {return source.boxes(key);}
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
    uint32_t firstCursor=0,firstSequence=0;
    std::vector<Batch> requests;
    struct Node {BlockKey key;int slot;};
    struct Solve {uint32_t begin,end;V delta;}; // in cell order
    // Density and correction read identical positions within one iteration.
    // Reuse the exact accepted gradients and artificial-pressure terms, not
    // stale cell membership after the next position update.
    struct Term {float x,y,z,artificial;};
    // Cache the complete 192-term correction for a full native CPU budget.
    // This storage grows with actual overlap, never with the requested cap.
    static constexpr int stencilLimit=4096;
    static constexpr size_t neighborLimit=size_t(stencilLimit)*192;
    static constexpr unsigned visitLimit=192,batchSize=visitLimit+8;
    struct Nearby {float x[batchSize],y[batchSize],z[batchSize],d[batchSize];int index[batchSize];};
    struct Run {unsigned first,last;};
    struct Scratch {
        std::vector<Term> terms;
        std::vector<int> neighbors;
    };
    std::vector<Scratch> scratch;
    unsigned workers=1;
#ifdef FPP_LIQUID_SSE2
    bool wide=lanes8::supported();
#endif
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
    // Cells are packed z/y/x, so up to three x neighbors form one run. Cell x
    // of the row spans at[x] to at[x+1], which is empty where no cell exists.
    struct Row {unsigned at[4]; unsigned char y,z;};
    struct Stencil {
        unsigned count;
        Row rows[9];
    };
    static_assert(sizeof(Term)==4*sizeof(float));
    std::vector<Cell> cells;
    // Positions stay within 65,537 blocks and cells are at least 0.067 wide,
    // so each biased coordinate and its neighbors fit in 21 bits.
    struct Ordered {uint64_t key;int cell;};
    std::vector<Ordered> order;
    static uint64_t sortKey(BlockKey k) {
        auto const part=[](int v){return uint64_t(uint32_t(v+(1<<20)));};
        return part(k.z)<<42 | part(k.y)<<21 | part(k.x);
    }
    std::vector<Stencil> stencils;
    // Particles in cell order. Neighbors in a run are next to each other, and
    // both passes read positions and lambdas from these plain arrays.
    std::vector<float> px,py,pz,lambda;
    std::vector<int> member; // cell order to particle
    std::vector<Solve> solved;
    std::vector<V> shift; // in particle order
    int findCell(BlockKey key) const {
        for(int j=head[bucket(key)];j>=0;j=cells[j].next)
            if(cells[j].key==key) return j;
        return -1;
    }
    void refresh() {
        for(size_t k=0;k<particles.size();++k) {
            auto const p=particles[member[k]].position;
            px[k]=p.x;py[k]=p.y;pz[k]=p.z;
        }
    }
    void index() {
        size_t n=64;
        while(n<particles.size()*4) n*=2;
        head.assign(n,-1);
        grid.resize(particles.size());
        if(cells.size()<particles.size()) cells.resize(particles.size());
        int used=0;
        // Whole blocks of eight.
        for(auto* row:{&px,&py,&pz}) row->resize(particles.size()+7);
        lambda.resize(particles.size());member.resize(particles.size());solved.resize(particles.size());
        shift.resize(particles.size());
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
        order.resize(used);
        for(int i=0;i<used;++i) order[i]={sortKey(cells[i].key),i};
        std::sort(order.begin(),order.end(),[](auto const& a,auto const& b){return a.key<b.key;});
        unsigned at=0;
        for(auto const& item:order) {
            auto& slot=cells[item.cell];
            at+=slot.end;
            slot.begin=slot.end=at;
        }
        for(int i=int(particles.size())-1;i>=0;--i)
            member[--cells[grid[i].slot].begin]=i;
        refresh();
        auto const cached=std::min(stencilLimit,used);
        if(stencils.size()<size_t(cached)) stencils.resize(cached);
        // Each of the nine rows advances through the sorted cells once.
        size_t scan[9]{};
        for(auto const& item:order) {
            if(item.cell>=cached) continue;
            auto& stencil=stencils[item.cell];
            stencil.count=0;
            for(int r=0;r<9;++r) {
                int const y=r%3,z=r/3;
                auto const target=item.key+(uint64_t(z)<<42)+(uint64_t(y)<<21)-(1ull<<42)-(1ull<<21)-1;
                auto& k=scan[r];
                while(k<order.size() && order[k].key<target) ++k;
                if(k==order.size() || order[k].key>target+2) continue;
                auto& row=stencil.rows[stencil.count++];
                row.y=uint8_t(y);row.z=uint8_t(z);
                row.at[0]=cells[order[k].cell].begin;
                auto next=k;
                for(unsigned x=0;x<3;++x) {
                    bool const present=next<order.size() && order[next].key==target+x;
                    row.at[x+1]=present?cells[order[next++].cell].end:row.at[x];
                }
            }
        }
    }
    // Collect up to 192 neighbors of the k-th particle in visiting order.
    unsigned gather(size_t k,Nearby& batch) const {
        V const p{px[k],py[k],pz[k]};
        auto const q=gridCell(p);
        float dist[3][3]{};
        int const coord[]={q.x,q.y,q.z};
        for(int axis=0;axis<3;++axis) for(int dir=0;dir<3;++dir) {
            float const lo=float(coord[axis]+dir-1)*kernel.h;
            float const d=p[axis]-std::clamp(p[axis],lo,lo+kernel.h);
            dist[axis][dir]=d*d;
        }
        Run runs[27];
        unsigned count=0;
        // The pressure correction or collision sweep may have moved this
        // particle. Query the new center against the *original* index.
        auto const& node=grid[member[k]];
        int const idx=q==node.key?node.slot:findCell(q);
        if(idx>=0 && idx<stencilLimit) {
            auto const& slot=stencils[idx];
            for(unsigned r=0;r<slot.count;++r) {
                auto const& row=slot.rows[r];
                // Join neighboring cells that overlap the kernel.
                for(int x=0;x<3;++x) {
                    auto const overlaps=[&](int c){return dist[0][c]+dist[1][row.y]+dist[2][row.z]<kernel.h2;};
                    if(!overlaps(x)) continue;
                    int const first=x;
                    while(x<2 && overlaps(x+1)) ++x;
                    if(row.at[first]<row.at[x+1]) runs[count++]={row.at[first],row.at[x+1]};
                }
            }
        } else {
            for(int z=0;z<3;++z) for(int y=0;y<3;++y) for(int x=0;x<3;++x) {
                if(dist[0][x]+dist[1][y]+dist[2][z]>=kernel.h2) continue;
                int const j=findCell(plus(q,{x-1,y-1,z-1}));
                if(j>=0) runs[count++]={cells[j].begin,cells[j].end};
            }
        }
#ifdef FPP_LIQUID_SSE2
        if(wide) return lanes8::collect<visitLimit>(px.data(),py.data(),pz.data(),runs,count,unsigned(k),kernel.h2,batch);
#endif
        return collect(runs,count,unsigned(k),batch);
    }
    unsigned collect(Run const* runs,unsigned count,unsigned self,Nearby& batch) const {
        unsigned found=0;
        auto const cx=Lanes::all(px[self]),cy=Lanes::all(py[self]),cz=Lanes::all(pz[self]),h2=Lanes::all(kernel.h2);
        for(unsigned r=0;r<count;++r) for(unsigned k=runs[r].first;k<runs[r].last;k+=4) {
            auto const x=cx-Lanes::load(&px[k]),y=cy-Lanes::load(&py[k]),z=cz-Lanes::load(&pz[k]);
            auto const d=x*x+y*y+z*z;
            unsigned mask=d.below(h2);
            if(runs[r].last-k<4) mask&=(1u<<(runs[r].last-k))-1;
            if(self-k<4) mask&=~(1u<<(self-k));
            if(!mask) continue;
            float out[4][4];
            x.store(out[0]);y.store(out[1]);z.store(out[2]);d.store(out[3]);
            for(unsigned lane=0;lane<4;++lane) {
                batch.x[found]=out[0][lane];batch.y[found]=out[1][lane];
                batch.z[found]=out[2][lane];batch.d[found]=out[3][lane];
                batch.index[found]=int(k+lane);
                found+=(mask>>lane)&1u;
            }
            if(found>=visitLimit) return visitLimit;
        }
        return found;
    }
    struct Sums {float rho,squares;V gradient;};
    // Evaluate the kernels four at a time, then add them one neighbor at a
    // time. Rounding therefore follows the visiting order.
    Sums evaluate(unsigned found,Term* out,Nearby const& batch) const {
#ifdef FPP_LIQUID_SSE2
        if(wide) return lanes8::evaluate<Sums>(kernel,found,&out->x,batch);
#endif
        float const scale=kernel.mass/1000.f;
        auto const all=[](float x){return Lanes::all(x);};
        Sums sums{kernel.mass*kernel.density(0),0,{}};
        float total[4]{0,0,0,sums.rho};
        auto running=Lanes::load(total);
        for(unsigned k=0;k<found;k+=4) {
            auto x=Lanes::load(batch.x+k),y=Lanes::load(batch.y+k),z=Lanes::load(batch.z+k);
            auto const d2=Lanes::load(batch.d+k),room=all(kernel.h2)-d2;
            auto const density=all(kernel.poly)*room*room*room;
            auto const d=d2.root(),a=all(kernel.h)-d;
            auto const slope=all(kernel.spiky)*a*a/d;
            auto const least=all(1.e-12f);
            x=(slope*x).above(d2,least);y=(slope*y).above(d2,least);z=(slope*z).above(d2,least);
            auto const ratio=density*all(kernel.invQ),square=ratio*ratio;
            Lanes rows[]{x,y,z,all(kernel.pressure)*square*square};
            Lanes adds[]{all(scale)*x,all(scale)*y,all(scale)*z,all(kernel.mass)*density};
            float squares[4];
            (adds[0]*adds[0]+adds[1]*adds[1]+adds[2]*adds[2]).store(squares);
            Lanes::transpose(rows[0],rows[1],rows[2],rows[3]);
            Lanes::transpose(adds[0],adds[1],adds[2],adds[3]);
            for(unsigned lane=0;lane<4;++lane) rows[lane].store(&out[k+lane].x);
            unsigned const used=std::min(4u,found-k);
            for(unsigned lane=0;lane<used;++lane) {
                running=running+adds[lane];
                sums.squares+=squares[lane];
            }
        }
        running.store(total);
        sums.gradient={total[0],total[1],total[2]};
        sums.rho=total[3];
        return sums;
    }
    void density(size_t first,size_t last,Scratch& local,size_t limit) {
        auto& [terms,neighbors]=local;
        Nearby batch;
        Term overflow[batchSize];
        size_t used=0;
        for(size_t k=first;k<last;++k) {
            bool const remember=used+visitLimit<=limit;
            unsigned const found=gather(k,batch);
            if(remember && terms.size()<used+batchSize) {
                auto const size=std::min(limit+batchSize,std::max(used+batchSize,terms.size()*2));
                // terms.size() is the capacity check on the next step. Only
                // increase it once the matching index storage is available.
                neighbors.resize(size);terms.resize(size);
            }
            auto const sums=evaluate(found,remember?&terms[used]:overflow,batch);
            auto& row=solved[k];
            row.begin=uint32_t(used);
            if(remember) {
                std::copy_n(batch.index,found,neighbors.data()+used);
                used+=found;
            }
            row.end=remember ? uint32_t(used) : UINT32_MAX;
            float a=(1.f-sums.rho/1000.f)/(sums.squares+sums.gradient.square()+kernel.epsilon);
            lambda[k]=std::clamp(a,-kernel.limit,kernel.limit);
        }
    }
    void correct(size_t first,size_t last,Scratch const& local) {
        auto const& [terms,neighbors]=local;
        float const scale=kernel.mass/1000.f;
        for(size_t k=first;k<last;++k) {
            auto& row=solved[k];
            float const mine=lambda[k];
            auto sum=Lanes::all(0.f);
            auto add=[&](Term const* term,int const* index,unsigned found) {
                for(unsigned n=0;n<found;++n)
                    sum=sum+Lanes::load(&term[n].x)*Lanes::all(mine+lambda[index[n]]-term[n].artificial);
            };
            if(row.end==UINT32_MAX) {
                Nearby batch;
                Term overflow[batchSize];
                unsigned const found=gather(k,batch);
                evaluate(found,overflow,batch);
                add(overflow,batch.index,found);
            } else if(row.begin<row.end) add(&terms[row.begin],&neighbors[row.begin],row.end-row.begin);
            float total[4];
            sum.store(total);
            row.delta=(V{total[0],total[1],total[2]}*scale).limited(.12f*kernel.h);
        }
    }
    // Every density part must finish before any neighbor's lambda is read. A
    // part belongs to the thread that claimed it, so waiting for claimed parts
    // cannot stall when the pool provides fewer threads than asked.
    void pressure() {
        size_t const n=particles.size();
        unsigned const count=std::min(workers,std::max(1u,unsigned(n/384)));
        // Crowded cells cost more. Small parts keep the threads even.
        unsigned const parts=count==1?1u:std::min(count*8,unsigned(n/64));
        if(scratch.size()<parts) scratch.resize(parts);
        std::atomic<unsigned> nextDensity{0},nextCorrection{0},done{0};
        std::atomic<bool> failed{false};
        jobs::run(count,[&](unsigned) {
            for(unsigned i;(i=nextDensity.fetch_add(1))<parts;) {
                struct Done {std::atomic<unsigned>& n;~Done() {n.fetch_add(1,std::memory_order_release);}} mark{done};
                try {density(n*i/parts,n*(i+1)/parts,scratch[i],neighborLimit/parts);}
                catch(...) {failed=true;throw;}
            }
            for(unsigned spins=0;done.load(std::memory_order_acquire)<parts;++spins) jobs::relax(spins);
            if(failed) return;
            for(unsigned i;(i=nextCorrection.fetch_add(1))<parts;)
                correct(n*i/parts,n*(i+1)/parts,scratch[i]);
        });
    }
    void compact() {
        auto const dead=[](auto const& p){return !(p.life>0);};
        if(std::none_of(particles.begin(),particles.end(),dead)) return;
        // A full list is a ring that starts at the cursor. Unroll it first so
        // that later overwrites still take the oldest particles.
        if(particles.size()==config.capacity) std::rotate(particles.begin(),particles.begin()+cursor,particles.end());
        std::erase_if(particles,dead);
        cursor=uint32_t(particles.size())%config.capacity;
    }
    uint32_t writeBatch(Batch const& b,uint32_t left) {
        uint32_t retired=0;
        while(left) {
            uint32_t n=std::min(left,config.capacity-cursor);
            for(uint32_t i=0;i<n;++i) {
                auto p=create(b,cursor+i+sequence);
                if(cursor+i>=particles.size()) particles.push_back(p);
                else {particles[cursor+i]=p;++retired;}
            }
            cursor=(cursor+n)%config.capacity;segment+=n;left-=n;
            if(!cursor) {sequence+=segment;segment=0;}
        }
        return retired;
    }
    // The Java backend clips one combined queue, then dispatches up to the
    // arena boundary and resumes at slot zero with an advanced sequence.
    // Preserve immediate enqueue previews. Only oversubscribed multi-batch
    // steps need their retained slots and jitter recomputed before integration.
    void commitRequests() {
        if(pending>config.capacity && requests.size()>1) {
            uint32_t skip=pending-config.capacity;
            cursor=firstCursor;
            sequence=firstSequence;
            segment=0;
            for(auto const& b:requests) {
                auto const discard=std::min(skip,b.count);
                skip-=discard;
                writeBatch(b,b.count-discard);
            }
        }
        sequence+=segment;segment=0;
        requests.clear();
    }
public:
    explicit Solver(Config settings={}) :config(validate(settings)),kernel(config.radius) {}
#ifdef FPP_LIQUID_SSE2
    // Same results either way. For tests and fault finding.
    void setWide(bool value) {wide=value && lanes8::supported();}
#endif
    void setThreads(int value) {workers=jobs::lanes(value,4);}
    void clear() {particles.clear();requests.clear();cursor=sequence=segment=pending=overwritten=0;anchor={};}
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
        if(!pending) {firstCursor=cursor;firstSequence=sequence;}
        requests.push_back({b.spawnCell,b.outlet,count});
        overwritten+=writeBatch(b,std::min(count,config.capacity));
        pending+=count;
        return count;
    }
    template<class Read,class Sink>
    Tick advance(Read&& source,Sink&& sink) {
        Tick result{pending,0,0,0,0,overwritten};
        commitRequests();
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
            collision::resolvePartials(p.position,p.previous,radius(p),anchor,read);
            if(!collision::process<Stage::Integrate>(p.position,p.previous,radius(p),anchor,read,&contact))
                consume(p,contact);
        }
        compact();
        if(particles.empty()) return result;
        index();
        for(int iteration=0;iteration<2;++iteration) {
            // Keep the Java step's cell membership, refresh only positions.
            if(iteration) refresh();
            pressure();
            for(size_t k=0;k<particles.size();++k) shift[member[k]]=solved[k].delta;
            for(size_t i=0;i<particles.size();++i) {
                auto& p=particles[i];
                auto old=p.position;
                p.position=p.position+shift[i];
                // The reference enables these colliders in the last pass only.
                if(iteration==1) collision::resolvePartials(p.position,old,radius(p),anchor,read);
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
            // The velocity pass sees the same position, band and voxel
            // snapshot as the projection pass. Keep the first partial
            // normal and rescan only for multi-face contacts, in order.
            V partialNormal{};
            int partialCount=0;
            auto touching=[&](bool reuse,auto&& apply) {
                float const band=r+1.2413794f*config.radius;
                if(reuse && partialCount<=1) {
                    if(partialCount==1) apply(partialNormal);
                } else collision::partials(p.position,p.position,band,anchor,read,[&](Box b) {
                    V n;
                    if(collision::touch(p.position,b,band,n)) {
                        if(!reuse && ++partialCount==1) partialNormal=n;
                        apply(n);
                    }
                });
                for(int k=0;k<normals.count;++k) apply(normals.data[k]);
            };
            touching(false,[&](V n) {
                auto const normal=n*projection.dot(n);
                projection=normal+(projection-normal)*response.tangent;
            });
            auto velocity=(p.velocity+projection*(1.f-response.historyBlend))*response.damping;
            touching(true,[&](V n) {
                float const speed=velocity.dot(n);
                velocity=velocity+n*(std::clamp(speed,0.f,2.f)-speed);
            });
            p.velocity=velocity.limited(24.f);
        }
        compact();
        return result;
    }
};
}
