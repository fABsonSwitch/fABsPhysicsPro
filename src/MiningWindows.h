#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace physics_pro::debris::mining::probe {
enum Group : size_t {Outside,Directed,Generic,Destroy,Silent,Groups};
inline bool clearTile(std::string_view path,float u0,float v0,float u1,float v1,unsigned width,unsigned height) {
    return (path=="textures/fpp/mining_clear" || path=="textures/fpp/mining_clear.png") &&
           width>=16 && height>=16 && u0>=0 && u0<u1 && u1<=1 && v0>=0 && v0<v1 && v1<=1;
}
struct Window {
    int event{};
    Group group{};
    double x{},y{},z{};
    bool withUv{};
    bool destroy() const {return group==Destroy || group==Silent;}
    bool matches(int bx,int by,int bz) const {
        return group!=Outside && std::floor(x)==bx && std::floor(y)==by && std::floor(z)==bz;
    }
};

// Publisher callbacks can nest. An unrelated event temporarily masks the
// outer one. Never carry scope across a dimension or an unbalanced exit.
class Windows {
    uint64_t generation{};
    std::array<Window,8> stack{};
    size_t depth{};
public:
    bool enter(uint64_t session,Window window) {
        if(session!=generation) {generation=session;depth=0;}
        if(depth<stack.size()) stack[depth]=window;
        return ++depth<=stack.size();
    }
    bool exit(uint64_t session,int event) {
        if(session!=generation || !depth) return false;
        if(--depth>=stack.size() || stack[depth].event==event) return true;
        depth=0;
        return false;
    }
    Window* top(uint64_t session) {
        return session==generation && depth && depth<=stack.size()?&stack[depth-1]:nullptr;
    }
};
}
