#pragma once
#include <algorithm>
#include <array>
#include <exception>
#include <execution>
#include <numeric>
#include <thread>

namespace physics_pro::jobs {
inline constexpr int maximum=32;
inline unsigned lanes(int setting,unsigned divisor,unsigned processors=std::thread::hardware_concurrency()) {
    unsigned const n=setting>0?unsigned(setting):processors/divisor;
    return std::clamp(n,1u,unsigned(maximum));
}
// A synchronous batch on the platform pool. Only pass independent numeric
// state here. All actor, world, and renderer access stays on the owner thread.
template<class F> void run(unsigned count,F&& job) {
    if(count<=1) {if(count)job(0u);return;}
    if(count>maximum) {for(unsigned i=0;i<count;++i)job(i);return;}
    std::array<unsigned,maximum> index{};
    std::iota(index.begin(),index.begin()+count,0u);
    std::array<std::exception_ptr,maximum> errors{};
    std::for_each(std::execution::par,index.begin(),index.begin()+count,[&](unsigned i) noexcept {
        try {job(i);} catch(...) {errors[i]=std::current_exception();}
    });
    for(unsigned i=0;i<count;++i) if(errors[i]) std::rethrow_exception(errors[i]);
}
template<class F> void clothBatch(unsigned n,int setting,F&& step) {
    if(n<2 || setting==1) {for(unsigned i=0;i<n;++i)step(i);return;}
    unsigned count=std::min(n,lanes(setting,8));
    run(count,[&](unsigned lane){
        for(unsigned i=lane;i<n;i+=count) step(i);
    });
}
}
