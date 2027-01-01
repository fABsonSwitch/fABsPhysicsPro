#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <emmintrin.h>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <vector>

namespace physics_pro::fft {
inline constexpr std::array<float,4> domain{5,20,100,600};
inline constexpr std::array<float,4> visible{40,160,800,1000};
inline constexpr std::array<float,4> vertical{.5f,.5f,.6f,.9f};
inline constexpr float gravity=9.81f,tau=2.f*std::numbers::pi_v<float>;
inline constexpr float spectralWind=7.3f*1.45f;

struct Settings {
    int resolution=256;
    float rotation=122.f, turbulence=.096f;
    float area=1.f, displacement=1.f;
    float foamStrength=.35f, foamLifetime=.9f;

    static Settings controls(float detail,float height,float horizontal,float foam) {
        Settings s;
        s.resolution=detail<.34f ? 64 : detail<.67f ? 128 : 256;
        if(std::isfinite(height)) s.displacement=std::clamp(height,0.f,2.f);
        if(std::isfinite(horizontal)) s.area=std::clamp(horizontal,.1f,2.f);
        if(std::isfinite(foam)) s.foamStrength=std::clamp(foam*.4375f,0.f,.875f);
        return s;
    }
    void heading(float degrees) {
        rotation=std::isfinite(degrees) ? std::fmod(degrees,360.f) : 122.f;
        if(rotation<0.f) rotation+=360.f;
        if(rotation>=360.f) rotation=0.f;
    }
};

struct Clock {
    double seconds{};
    float scale=2.5f,speed=1.f;
    float amplitude() const {return scale/1.45f;}
    // weather is clear + interpolated rain * rainSetting + thunder * thunderSetting.
    bool advance(double dt,float weather,float baseSpeed=1.f) {
        if(dt<0 || !std::isfinite(dt) || !std::isfinite(weather) || !std::isfinite(baseSpeed)) return false;
        weather=std::max(0.f,weather);
        float const blend=float(1.-std::exp(-4.*std::min(dt,.25)));
        float const nextScale=scale+((1.45f+(3.f+weather)*.35f)-scale)*blend;
        float const nextSpeed=speed+((.98f+.12f*weather)-speed)*blend;
        double const next=seconds+dt*nextSpeed*double(.77f)*std::max(0.f,baseSpeed);
        if(!std::isfinite(next) || !std::isfinite(float(next)*1.5f) || !std::isfinite(nextScale)) return false;
        seconds=next; scale=nextScale; speed=nextSpeed;
        return true;
    }
};

template<class T> struct Triple {
    T x{},y{},z{};
    Triple operator+(Triple b) const {return {x+b.x,y+b.y,z+b.z};}
    Triple operator-(Triple b) const {return {x-b.x,y-b.y,z-b.z};}
    Triple operator*(T a) const {return {x*a,y*a,z*a};}
};
using V=Triple<float>;
using Sample=Triple<double>;
struct Complex {
    float r{},i{};
    Complex operator+(Complex b) const {return {r+b.r,i+b.i};}
    Complex operator-(Complex b) const {return {r-b.r,i-b.i};}
    Complex operator*(Complex b) const {return {r*b.r-i*b.i,r*b.i+i*b.r};}
};
using Bin=Triple<Complex>;

namespace detail {
// Each cascade reuses the same coordinate-only stream.
struct Random {
    std::uint32_t s;
    explicit Random(std::uint32_t index) {
        s=(index^61u)^(index>>16);
        s*=9u; s^=s>>4; s*=0x27d4eb2du; s^=s>>15;
    }
    float unit() {
        s^=s<<13; s^=s>>17; s^=s<<5;
        return float(s)*0x1p-32f;
    }
    float gaussian() {
        float const u=std::max(unit(),1.e-6f);
        return std::sqrt(-2.f*std::log(u))*std::cos(tau*unit());
    }
};
struct Mode {
    Complex forward,backward;
    float omega{},kx{},kz{};
    Complex turn(float t) const {
        float const angle=omega*t;
        return {std::cos(angle),std::sin(angle)};
    }
    Bin phase(Complex turned) const {
        float const c=turned.r,s=turned.i;
        Complex const h=forward*Complex{c,-s}+backward*Complex{c,s};
        // Conjugate all three fields once before the horizontal pass.
        return {{-h.i*kx,-h.r*kx},{h.r,-h.i},{-h.i*kz,-h.r*kz}};
    }
};

inline Mode mode(int x,int z,int layer,int n,float cosine,float sine,float turbulence) {
    float const i=float(x-n/2),j=float(z-n/2);
    if(i==0 && j==0) return {};
    float const d=tau/domain[layer];
    float const kx=(i*cosine+j*sine)*d,kz=(j*cosine-i*sine)*d;
    float const k=std::sqrt(kx*kx+kz*kz),omega=std::sqrt(gravity*k);
    float const peak=.87f*gravity/spectralWind;
    float const ratio=peak/omega;
    float const power=.0081f*gravity*gravity/std::pow(omega,5.f)*std::exp(-1.291f*std::pow(ratio,4.f));
    float const band=power*d*d*(gravity/(2.f*omega))/k;
    float const spread=std::max(turbulence,layer==0?.5f:layer==1?.25f:0.f);
    float const isotropic=.33661977236f*spread;
    float const directional=.63661977236f*(kx/k)*(kx/k)*(1.f-spread);
    Random noise(std::uint32_t(z*n+x));
    float const a=noise.gaussian()*std::sqrt(2.f*band*(isotropic+(kx>0?directional:0.f)));
    float const b=noise.gaussian()*std::sqrt(2.f*band*(isotropic+(kx<0?directional:0.f)));
    float const p=tau*noise.unit(),q=tau*noise.unit();
    float const cx=i*d,cz=j*d,length=std::sqrt(cx*cx+cz*cz);
    return {{a*std::cos(p),-a*std::sin(p)},{b*std::cos(q),-b*std::sin(q)},
            std::sqrt(gravity*length),cx/(length+.00001f),cz/(length+.00001f)};
}

inline V encode(V horizontal,V depth,int layer,int n,float history,Settings const& settings) {
    float const step=2.f/float(n);
    V const a=depth+V{0,0,step}, b=horizontal+V{step,0,0};
    V normal{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    float const norm2=normal.x*normal.x+normal.y*normal.y+normal.z*normal.z;
    float const flat=step*step;
    normal=norm2>flat*flat*1.e-6f ? normal*((normal.y<0?-1.f:1.f)/std::sqrt(norm2)) : V{0,1,0};
    float foam=0;
    if(layer>0 && spectralWind>4.f) {
        auto const dx=horizontal*(3.f*n),dz=depth*(3.f*n);
        float jac=(1.f+dx.x)*(1.f+dz.z)-dx.z*dz.x;
        if(layer==1) jac*=.25f;
        float const old=(history-.001f)*(.90f+.099f*settings.foamLifetime);
        foam=std::clamp(old+std::clamp(-jac,0.f,1.f)*settings.foamStrength*.1f,0.f,1.f);
    }
    return {.5f+.5f*normal.x,foam,.5f+.5f*normal.z};
}
// Mode data never changes between updates, so copies of an ocean share it.
// The horizontal pass consumes eight rows of each field at a time. Keep a
// strip contiguous in transform order so each cache line is read just once.
inline constexpr int lanes=8;
// Stagger adjacent scratch strips by one cache line. Without the pad
// the transpose writes the same sets at every power-of-two resolution.
constexpr int stripPitch(int n) {return 6*n*lanes+16;}
struct alignas(64) Modes {
    float fr[lanes],fi[lanes],br[lanes],bi[lanes],kx[lanes],kz[lanes];
};
struct Spectrum {
    std::vector<Modes> strips;
    std::vector<float> omega; // One quadrant, x then z, each 0..n/2.
};

// Several independent radix-2 transforms side by side. A vector lane belongs
// to one transform, so each value sees the operations of the scalar version
// in the same order. No contraction or reassociation is allowed here.
struct Plane {float *re,*im;};
struct Twiddle {
    __m128 r,i;
    explicit Twiddle(Complex c):r(_mm_set1_ps(c.r)),i(_mm_set1_ps(c.i)) {}
};
struct Wide {
    __m128 r,i;
    static Wide load(Plane p,int k) {return {_mm_loadu_ps(p.re+k),_mm_loadu_ps(p.im+k)};}
    void store(Plane p,int k) const {_mm_storeu_ps(p.re+k,r);_mm_storeu_ps(p.im+k,i);}
    Wide operator+(Wide b) const {return {_mm_add_ps(r,b.r),_mm_add_ps(i,b.i)};}
    Wide operator-(Wide b) const {return {_mm_sub_ps(r,b.r),_mm_sub_ps(i,b.i)};}
    Wide operator*(Twiddle const& b) const {
        return {_mm_sub_ps(_mm_mul_ps(r,b.r),_mm_mul_ps(i,b.i)),
                _mm_add_ps(_mm_mul_ps(r,b.i),_mm_mul_ps(i,b.r))};
    }
};
// Run stages len=2 up to len=last. Two stages share one pass over memory.
inline void stages(Plane p,int n,int last,Complex const* roots) {
    int half=1;
    for(;half*4<=last;half*=4) {
        int const delta=n/(4*half),stride=half*lanes;
        for(int j=0;j<half;++j) {
            Twiddle const a(roots[2*j*delta]),b(roots[j*delta]),c(roots[(j+half)*delta]);
            for(int row=j;row<n;row+=4*half) for(int k=row*lanes;k<(row+1)*lanes;k+=4) {
                auto const p0=Wide::load(p,k),p1=Wide::load(p,k+stride)*a;
                auto const p2=Wide::load(p,k+2*stride),p3=Wide::load(p,k+3*stride)*a;
                auto const q0=p0+p1,q1=p0-p1,q2=(p2+p3)*b,q3=(p2-p3)*c;
                (q0+q2).store(p,k);
                (q1+q3).store(p,k+stride);
                (q0-q2).store(p,k+2*stride);
                (q1-q3).store(p,k+3*stride);
            }
        }
    }
    if(half*2<=last) {
        int const delta=n/(2*half),stride=half*lanes;
        for(int j=0;j<half;++j) {
            Twiddle const a(roots[j*delta]);
            for(int row=j;row<n;row+=2*half) for(int k=row*lanes;k<(row+1)*lanes;k+=4) {
                auto const p0=Wide::load(p,k),p1=Wide::load(p,k+stride)*a;
                (p0+p1).store(p,k);
                (p0-p1).store(p,k+stride);
            }
        }
    }
}
} // namespace detail

// Temporary contact approximation while the renderer has no displacement readback.
// The twelve wavelengths and relative headings are the supplied fallback modes.
inline Sample fallback(Settings const& settings,double fftSeconds,double x,double z,float weight,float weather) {
    if(!(weight>0) || !std::isfinite(fftSeconds) || !std::isfinite(x) || !std::isfinite(z) ||
       !std::isfinite(weather) || !std::isfinite(settings.rotation) || !(settings.area>0)) return {};
    struct Component {double wavelength,degrees,amplitude;};
    static constexpr Component waves[]{
        {1.2,-34,.035},{2.4,8,.05},{4,47,.045},{6.5,-24,.07},{11,18,.095},{18,58,.07},
        {30,-18,.13},{58,28,.16},{92,66,.11},{150,-12,.19},{280,30,.17},{510,-52,.12}
    };
    double const wind=double(spectralWind)/7.3;
    double const scale=std::clamp(wind*wind*std::max(0.f,weather),.1,5.);
    Sample sum{};
    for(int i=0;i<12;++i) {
        auto const& w=waves[i];
        double const heading=(double(settings.rotation)+w.degrees)*std::numbers::pi/180.;
        double const dx=std::cos(heading),dz=std::sin(heading);
        double const k=2.*std::numbers::pi/std::max(.1,w.wavelength*settings.area);
        double const phase=k*(x*dx+z*dz)+std::sqrt(9.81*k)*fftSeconds*1.5+i*1.61803398875;
        double const amplitude=w.amplitude*scale*settings.area;
        double const push=amplitude*.85*std::cos(phase);
        sum=sum+Sample{push*dx,amplitude*vertical[i/3]*std::sin(phase),push*dz};
    }
    return sum*(double(std::min(weight,1.f))*std::max(0.f,settings.displacement));
}

// CPU reference for the four compute stages. Storage is reused across frames.
// One writer, no concurrent readers during update or heading changes.
class Ocean {
    Settings settings;
    int n,area;
    std::shared_ptr<detail::Spectrum const> modes;
    // Three complex fields. Work holds strips of eight columns in turn.
    std::vector<float> work,strip,turns;
    std::vector<V> displacement,normalFoam,temp,filtered;
    std::vector<Complex> roots;
    std::vector<int> reverse;
    float initializedRotation{};
    bool ready{};
    static int check(Settings const& s) {
        int const n=s.resolution;
        if((n!=32 && n!=64 && n!=128 && n!=256) ||
           !(s.turbulence>=0 && s.turbulence<=1 && s.area>=.1f && s.area<=8 &&
             s.displacement>=0 && s.displacement<=4 && s.foamStrength>=0 && s.foamStrength<=4 &&
             s.foamLifetime>=0 && s.foamLifetime<=1))
            throw std::invalid_argument("Invalid FFT ocean controls");
        return n;
    }
    void initialize() {
        initializedRotation=settings.rotation;
        float const a=settings.rotation*(std::numbers::pi_v<float>/180.f),c=std::cos(a),s=std::sin(a);
        auto next=std::make_shared<detail::Spectrum>();
        using detail::lanes;
        next->strips.resize(4*area/lanes);
        int const half=n/2,side=half+1;
        next->omega.resize(4*side*side);
        for(int l=0;l<4;++l) for(int block=0;block<n;block+=lanes)
        for(int row=0;row<n;++row) for(int k=0;k<lanes;++k) {
            int const x=reverse[row],z=block+k;
            auto const m=detail::mode(x,z,l,n,c,s,settings.turbulence);
            auto& group=next->strips[(l*area+block*n)/lanes+row];
            group.fr[k]=m.forward.r;group.fi[k]=m.forward.i;
            group.br[k]=m.backward.r;group.bi[k]=m.backward.i;
            group.kx[k]=m.kx;group.kz[k]=m.kz;
            if(x<=half && z<=half) next->omega[(l*side+x)*side+z]=m.omega;
        }
        modes=std::move(next);
    }
    // Mirroring or swapping x and z leaves the frequency unchanged. Evaluate
    // each rotation once, then lay out cosine and sine rows for every z.
    void rotate(int layer,float time) {
        int const half=n/2,side=half+1;
        float const* omega=modes->omega.data()+layer*side*side;
        float *c=turns.data(),*s=c+side*n;
        for(int x=0;x<=half;++x) {
            for(int z=x;z<=half;++z) {
                float const angle=omega[x*side+z]*time;
                c[x*n+z]=c[z*n+x]=std::cos(angle);
                s[x*n+z]=s[z*n+x]=std::sin(angle);
            }
        }
        for(int x=0;x<=half;++x) for(int z=1;z<half;++z) {
            c[x*n+n-z]=c[x*n+z];
            s[x*n+n-z]=s[x*n+z];
        }
    }
    // Plane f of a strip: fields x, y, z with real and imaginary parts.
    detail::Plane plane(float* strips,int field) const {
        int const size=n*detail::lanes;
        return {strips+2*field*size,strips+(2*field+1)*size};
    }
    void rows(int layer,int z) {
        using detail::lanes;
        auto const* groups=modes->strips.data()+(layer*area+z*n)/lanes;
        int const half=n/2;
        float const *cosines=turns.data(),*sines=cosines+(half+1)*n;
        detail::Plane const px=plane(strip.data(),0),py=plane(strip.data(),1),pz=plane(strip.data(),2);
        __m128 const negative=_mm_set1_ps(-0.f);
        for(int row=0;row<n;++row) {
            // Bit reversal is its own inverse. The strip already holds
            // this row's six inputs, only the phase needs its original x.
            int const x=reverse[row],turn=(x<=half?x:n-x)*n+z,out=row*lanes;
            auto const& m=groups[row];
            for(int k=0;k<lanes;k+=4) {
                auto read=[&](float const* v){return _mm_load_ps(v+k);};
                __m128 const c=_mm_loadu_ps(cosines+turn+k),s=_mm_loadu_ps(sines+turn+k);
                __m128 const back=_mm_xor_ps(s,negative);
                __m128 const fr=read(m.fr),fi=read(m.fi),br=read(m.br),bi=read(m.bi);
                __m128 const hr=_mm_add_ps(_mm_sub_ps(_mm_mul_ps(fr,c),_mm_mul_ps(fi,back)),
                                           _mm_sub_ps(_mm_mul_ps(br,c),_mm_mul_ps(bi,s)));
                __m128 const hi=_mm_add_ps(_mm_add_ps(_mm_mul_ps(fr,back),_mm_mul_ps(fi,c)),
                                           _mm_add_ps(_mm_mul_ps(br,s),_mm_mul_ps(bi,c)));
                // Conjugate all three fields once before the horizontal pass.
                __m128 const nr=_mm_xor_ps(hr,negative),ni=_mm_xor_ps(hi,negative);
                __m128 const kx=read(m.kx),kz=read(m.kz);
                _mm_storeu_ps(px.re+out+k,_mm_mul_ps(ni,kx));
                _mm_storeu_ps(px.im+out+k,_mm_mul_ps(nr,kx));
                _mm_storeu_ps(py.re+out+k,hr);
                _mm_storeu_ps(py.im+out+k,ni);
                _mm_storeu_ps(pz.re+out+k,_mm_mul_ps(ni,kz));
                _mm_storeu_ps(pz.im+out+k,_mm_mul_ps(nr,kz));
            }
        }
        for(int f=0;f<3;++f) detail::stages(plane(strip.data(),f),n,n,roots.data());
        // Turn finished rows into the bit-reversed input of the column pass.
        int const size=n*lanes;
        int const pitch=detail::stripPitch(n);
        for(int f=0;f<6;++f) for(int x=0;x<n;x+=4) {
            float* to=work.data()+(x/lanes)*pitch+f*size+(x&(lanes-1));
            float const* from=strip.data()+f*size+x*lanes;
            for(int k=0;k<lanes;k+=4) {
                __m128 a=_mm_loadu_ps(from+k),b=_mm_loadu_ps(from+lanes+k);
                __m128 c=_mm_loadu_ps(from+2*lanes+k),d=_mm_loadu_ps(from+3*lanes+k);
                _MM_TRANSPOSE4_PS(a,b,c,d);
                _mm_storeu_ps(to+reverse[z+k]*lanes,a);
                _mm_storeu_ps(to+reverse[z+k+1]*lanes,b);
                _mm_storeu_ps(to+reverse[z+k+2]*lanes,c);
                _mm_storeu_ps(to+reverse[z+k+3]*lanes,d);
            }
        }
    }
    void columns(int layer,int x) {
        using detail::lanes;
        float* data=work.data()+(x/lanes)*detail::stripPitch(n);
        for(int f=0;f<3;++f) detail::stages(plane(data,f),n,n/2,roots.data());
        // Only the real part is published, so the last stage computes no other.
        int const half=n/2;
        float const even[4]{0.f,-0.f,0.f,-0.f};
        __m128 const flipEven=_mm_loadu_ps(even),flipOdd=_mm_xor_ps(flipEven,_mm_set1_ps(-0.f));
        __m128 const height=_mm_set1_ps(vertical[layer]);
        V* out=displacement.data()+layer*area+x;
        for(int z=0;z<half;++z) {
            detail::Twiddle const root(roots[z]);
            __m128 const flip=(z&1)?flipOdd:flipEven; // half is even
            for(int k=0;k<lanes;k+=4) {
                __m128 top[3],bottom[3];
                for(int f=0;f<3;++f) {
                    auto const p=plane(data,f);
                    int const at=z*lanes+k,to=at+half*lanes;
                    __m128 const a=_mm_loadu_ps(p.re+at);
                    __m128 const b=_mm_sub_ps(_mm_mul_ps(_mm_loadu_ps(p.re+to),root.r),
                                              _mm_mul_ps(_mm_loadu_ps(p.im+to),root.i));
                    top[f]=_mm_xor_ps(_mm_add_ps(a,b),flip);
                    bottom[f]=_mm_xor_ps(_mm_sub_ps(a,b),flip);
                }
                top[1]=_mm_mul_ps(top[1],height);
                bottom[1]=_mm_mul_ps(bottom[1],height);
                interleave(&out[z*n+k].x,top);
                interleave(&out[(z+half)*n+k].x,bottom);
            }
        }
    }
    // Write four x, y, z triples.
    static void interleave(float* out,__m128 const (&p)[3]) {
        __m128 const xy=_mm_unpacklo_ps(p[0],p[1]),XY=_mm_unpackhi_ps(p[0],p[1]);
        __m128 const zx=_mm_shuffle_ps(p[2],p[0],_MM_SHUFFLE(1,1,0,0)); // z0 z0 x1 x1
        __m128 const yz=_mm_shuffle_ps(p[1],p[2],_MM_SHUFFLE(1,1,1,1)); // y1 y1 z1 z1
        __m128 const zX=_mm_shuffle_ps(p[2],p[0],_MM_SHUFFLE(3,3,2,2)); // z2 z2 x3 x3
        __m128 const YZ=_mm_shuffle_ps(p[1],p[2],_MM_SHUFFLE(3,3,3,3)); // y3 y3 z3 z3
        _mm_storeu_ps(out,_mm_shuffle_ps(xy,zx,_MM_SHUFFLE(2,0,1,0)));
        _mm_storeu_ps(out+4,_mm_shuffle_ps(yz,XY,_MM_SHUFFLE(1,0,2,0)));
        _mm_storeu_ps(out+8,_mm_shuffle_ps(zX,YZ,_MM_SHUFFLE(2,0,2,0)));
    }
    int index(int x,int z) const {return (z&(n-1))*n+(x&(n-1));}
    // Layer 3 samples the cubic B-spline exactly halfway between texel centers.
    void filter(V const* source) {
        temp.resize(area);
        filtered.resize(area);
        auto sum=[](V a,V b,V c,V d){return ((b+c)*23.f+(a+d))*(1.f/48.f);};
        for(int z=0;z<n;++z) for(int x=0;x<n;++x)
            temp[z*n+x]=sum(source[index(x-2,z)],source[index(x-1,z)],source[index(x,z)],source[index(x+1,z)]);
        for(int z=0;z<n;++z) for(int x=0;x<n;++x)
            filtered[z*n+x]=sum(temp[index(x,z-2)],temp[index(x,z-1)],temp[index(x,z)],temp[index(x,z+1)]);
    }
    void surface(int layer) {
        V const* src=displacement.data()+layer*area;
        if(layer==3) {filter(src);src=filtered.data();}
        float const inv=1.f/domain[layer];
        for(int z=0;z<n;++z) for(int x=0;x<n;++x) {
            auto const dx=(src[index(x+1,z)]-src[index(x-1,z)])*inv;
            auto const dz=(src[index(x,z+1)]-src[index(x,z-1)])*inv;
            auto& out=normalFoam[layer*area+z*n+x];
            out=detail::encode(dx,dz,layer,n,out.y,settings);
        }
    }
    Sample layerAt(int layer,double x,double z,bool fromReadback=false) const {
        float const patchLength=domain[layer]*settings.area;
        double const patch=fromReadback ? std::max(1.f,patchLength) : patchLength;
        if(!std::isfinite(x/patch) || !std::isfinite(z/patch)) return {};
        auto coordinate=[&](double v){double const t=v/patch; return (t-std::floor(t))*n-.5;};
        double const u=coordinate(x),v=coordinate(z);
        int const i=int(std::floor(u)),j=int(std::floor(v));
        auto point=[&](int a,int b) {
            auto p=displacement[layer*area+index(a,b)];
            return Sample{p.x,p.y,p.z};
        };
        auto row=[&](int b){auto a=point(i,b);return a+(point(i+1,b)-a)*(u-i);};
        auto a=row(j);
        return a+(row(j+1)-a)*(v-j);
    }
public:
    explicit Ocean(Settings s={}) : settings(s),n(check(s)),area(n*n),
        work(detail::stripPitch(n)*(n/detail::lanes)),strip(6*n*detail::lanes),turns(2*(n/2+1)*n),
        displacement(4*area),normalFoam(4*area),roots(n/2),reverse(n) {
        settings.heading(s.rotation);
        for(int i=0;i<n/2;++i) {
            float const angle=tau*i/n;
            roots[i]={std::cos(angle),-std::sin(angle)};
        }
        for(int i=1;i<n;++i) reverse[i]=(reverse[i/2]>>1)+(i%2)*(n/2);
        initialize();
    }
    bool setHeading(float rotation) {
        settings.heading(rotation);
        float const difference=std::abs(std::remainder(settings.rotation-initializedRotation,360.f));
        if(difference<3.f) return false;
        initialize();
        return true;
    }
    bool update(float fftSeconds,bool shading=true) {
        float const time=fftSeconds*1.5f;
        if(!std::isfinite(time) || !std::isfinite(time*64.f)) return false;
        for(int l=0;l<4;++l) {
            rotate(l,time);
            for(int z=0;z<n;z+=detail::lanes) rows(l,z);
            for(int x=0;x<n;x+=detail::lanes) columns(l,x);
            if(shading) surface(l);
        }
        ready=true;
        return true;
    }

    int resolution() const {return n;}
    float cullingPadding(float weather) const {
        if(!ready || !std::isfinite(weather)) return 0;
        return std::clamp(settings.displacement*settings.area*7.3f*std::max(weather,1.f),4.f,48.f);
    }
    std::span<V const> positions(int l) const {
        if(!ready || l<0 || l>=4) return {};
        return {displacement.data()+area*l,std::size_t(area)};
    }
    std::span<V const> normalAndFoam(int l) const {
        if(!ready || l<0 || l>=4) return {};
        return {normalFoam.data()+area*l,std::size_t(area)};
    }
    // Anchor-relative world coordinates. Geometry also fades by camera distance.
    Sample vertex(double x,double z,float weight,float weather,double distance) const {
        if(!ready || !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(distance) ||
           !(weight>0 && weather>0 && std::isfinite(weather))) return {};
        Sample sum{};
        for(int l=0;l<4;++l) {
            double const t=std::clamp(distance/visible[l],0.,1.);
            sum=sum+layerAt(l,x,z)*(1.-t*t*t);
        }
        return sum*(settings.area*settings.displacement*weather*std::min(weight,1.f));
    }
    // The readback sampler inverts the horizontal displacement at the query point.
    Sample contact(double x,double z,float weight,float weather) const {
        if(!ready || !std::isfinite(x) || !std::isfinite(z) ||
           !(weight>0 && weather>0 && std::isfinite(weather))) return {};
        double const scale=double(settings.area*settings.displacement)*std::min(weight,1.f)*weather;
        Sample sum{};
        for(int i=0;i<=5;++i) {
            double const u=x-sum.x*scale,v=z-sum.z*scale;
            sum={};
            for(int l=0;l<4;++l) sum=sum+layerAt(l,u,v,true);
        }
        return sum*scale;
    }
};

} // namespace physics_pro::fft
