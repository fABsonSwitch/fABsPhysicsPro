#pragma once
// The two hot loops of the liquid solver, eight neighbors at a time. Only on
// processors that report AVX2, chosen at run time. Same operations and same
// order of additions as the four-lane code, so results are bit-identical.
// Fused multiply-add stays off for that reason.
#include <algorithm>
#include <array>
#include <cstdint>
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#ifdef __clang__
#define FPP_WIDE __attribute__((target("avx2")))
#define FPP_XSAVE __attribute__((target("xsave")))
#else
#define FPP_WIDE
#define FPP_XSAVE
#endif

namespace physics_pro::liquid::lanes8 {
FPP_XSAVE inline bool detect() {
#if defined(_MSC_VER)
    int r[4];
    __cpuid(r,0);
    if(r[0]<7) return false;
    __cpuid(r,1);
    if((r[2]&(1<<27))==0 || (r[2]&(1<<28))==0) return false; // OSXSAVE, AVX
    if((_xgetbv(0)&6)!=6) return false; // the system saves the upper halves
    __cpuidex(r,7,0);
    return (r[1]&(1<<5))!=0;
#else
    return __builtin_cpu_supports("avx2");
#endif
}
inline bool supported() {static bool const yes=detect();return yes;}
// For each mask, the lanes to keep, moved to the front.
inline constexpr auto keep=[] {
    std::array<std::array<uint32_t,8>,256> t{};
    for(unsigned m=0;m<256;++m) {
        unsigned n=0;
        for(unsigned i=0;i<8;++i) if(m>>i&1) t[m][n++]=i;
    }
    return t;
}();
// Rows need seven readable values after the end, the batch eight spare places.
template<unsigned Limit,class Run,class Batch>
FPP_WIDE unsigned collect(float const* px,float const* py,float const* pz,Run const* runs,unsigned count,
                          unsigned self,float reach,Batch& out) {
    static_assert(sizeof(out.x)/sizeof(float)>=Limit+8);
    __m256 const cx=_mm256_set1_ps(px[self]),cy=_mm256_set1_ps(py[self]),cz=_mm256_set1_ps(pz[self]),h2=_mm256_set1_ps(reach);
    __m256i const step=_mm256_setr_epi32(0,1,2,3,4,5,6,7);
    unsigned found=0;
    for(unsigned r=0;r<count;++r) for(unsigned k=runs[r].first;k<runs[r].last;k+=8) {
        __m256 const x=_mm256_sub_ps(cx,_mm256_loadu_ps(px+k)),y=_mm256_sub_ps(cy,_mm256_loadu_ps(py+k)),
                     z=_mm256_sub_ps(cz,_mm256_loadu_ps(pz+k));
        __m256 const d=_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(x,x),_mm256_mul_ps(y,y)),_mm256_mul_ps(z,z));
        unsigned mask=unsigned(_mm256_movemask_ps(_mm256_cmp_ps(d,h2,_CMP_NGE_UQ)));
        if(runs[r].last-k<8) mask&=(1u<<(runs[r].last-k))-1;
        if(self-k<8) mask&=~(1u<<(self-k));
        if(!mask) continue;
        __m256i const front=_mm256_loadu_si256(reinterpret_cast<__m256i const*>(keep[mask].data()));
        _mm256_storeu_ps(out.x+found,_mm256_permutevar8x32_ps(x,front));
        _mm256_storeu_ps(out.y+found,_mm256_permutevar8x32_ps(y,front));
        _mm256_storeu_ps(out.z+found,_mm256_permutevar8x32_ps(z,front));
        _mm256_storeu_ps(out.d+found,_mm256_permutevar8x32_ps(d,front));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out.index+found),
            _mm256_permutevar8x32_epi32(_mm256_add_epi32(_mm256_set1_epi32(int(k)),step),front));
        found+=unsigned(_mm_popcnt_u32(mask));
        if(found>=Limit) return Limit;
    }
    return found;
}
// Four rows of eight to eight rows of four, as {row n,row n+4} pairs.
FPP_WIDE inline void turn(__m256 (&v)[4]) {
    __m256 const a=_mm256_unpacklo_ps(v[0],v[1]),b=_mm256_unpackhi_ps(v[0],v[1]),
                 c=_mm256_unpacklo_ps(v[2],v[3]),d=_mm256_unpackhi_ps(v[2],v[3]);
    v[0]=_mm256_shuffle_ps(a,c,0x44);v[1]=_mm256_shuffle_ps(a,c,0xee);
    v[2]=_mm256_shuffle_ps(b,d,0x44);v[3]=_mm256_shuffle_ps(b,d,0xee);
}
// Writes whole blocks of eight terms, four floats each.
template<class Sums,class Kernel,class Batch>
FPP_WIDE Sums evaluate(Kernel const& kernel,unsigned found,float* out,Batch const& batch) {
    __m256 const scale=_mm256_set1_ps(kernel.mass/1000.f),mass=_mm256_set1_ps(kernel.mass),h=_mm256_set1_ps(kernel.h),
        h2=_mm256_set1_ps(kernel.h2),poly=_mm256_set1_ps(kernel.poly),spiky=_mm256_set1_ps(kernel.spiky),
        inverse=_mm256_set1_ps(kernel.invQ),pressure=_mm256_set1_ps(kernel.pressure),least=_mm256_set1_ps(1.e-12f);
    __m128 running=_mm_setr_ps(0,0,0,kernel.mass*kernel.density(0));
    float squares=0;
    for(unsigned k=0;k<found;k+=8) {
        __m256 const d2=_mm256_loadu_ps(batch.d+k),room=_mm256_sub_ps(h2,d2);
        __m256 const density=_mm256_mul_ps(_mm256_mul_ps(_mm256_mul_ps(poly,room),room),room);
        __m256 const d=_mm256_sqrt_ps(d2),a=_mm256_sub_ps(h,d);
        __m256 const slope=_mm256_div_ps(_mm256_mul_ps(_mm256_mul_ps(spiky,a),a),d);
        __m256 const apart=_mm256_cmp_ps(d2,least,_CMP_NLE_UQ);
        __m256 const x=_mm256_and_ps(_mm256_mul_ps(slope,_mm256_loadu_ps(batch.x+k)),apart),
                     y=_mm256_and_ps(_mm256_mul_ps(slope,_mm256_loadu_ps(batch.y+k)),apart),
                     z=_mm256_and_ps(_mm256_mul_ps(slope,_mm256_loadu_ps(batch.z+k)),apart);
        __m256 const ratio=_mm256_mul_ps(density,inverse),square=_mm256_mul_ps(ratio,ratio);
        __m256 rows[4]{x,y,z,_mm256_mul_ps(_mm256_mul_ps(pressure,square),square)};
        __m256 adds[4]{_mm256_mul_ps(scale,x),_mm256_mul_ps(scale,y),_mm256_mul_ps(scale,z),_mm256_mul_ps(mass,density)};
        alignas(32) float each[8];
        _mm256_store_ps(each,_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(adds[0],adds[0]),_mm256_mul_ps(adds[1],adds[1])),
                                           _mm256_mul_ps(adds[2],adds[2])));
        turn(rows);turn(adds);
        for(int i=0;i<4;++i) {
            _mm_storeu_ps(out+4*(k+i),_mm256_castps256_ps128(rows[i]));
            _mm_storeu_ps(out+4*(k+i+4),_mm256_extractf128_ps(rows[i],1));
        }
        unsigned const used=std::min(8u,found-k);
        for(unsigned i=0;i<used;++i) {
            running=_mm_add_ps(running,i<4?_mm256_castps256_ps128(adds[i]):_mm256_extractf128_ps(adds[i-4],1));
            squares+=each[i];
        }
    }
    alignas(16) float total[4];
    _mm_store_ps(total,running);
    return {total[3],squares,{total[0],total[1],total[2]}};
}
}
#undef FPP_WIDE
#undef FPP_XSAVE
