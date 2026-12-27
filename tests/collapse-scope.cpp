#undef NDEBUG
#include "CollapseScope.h"
#include <cassert>
#include <iostream>
using namespace physics_pro::debris::collapse;
int main() {
    using J=nlohmann::json;
    assert(!Scope{}.matches("",0) && !Scope{}.contains({0,0,0}));
    assert(!Scope::read(J::object()) && !Scope::read(nullptr));
    J request={{"levelId","qa-01"},{"min",{-5,0,-3}},{"max",{2,10,3}}};
    assert(!Scope::read(request));
    for(auto const& value:J::array({false,1,"true",nullptr})) {
        request["enabled"]=value;
        assert(!Scope::read(request));
    }
    request["enabled"]=true;
    for(auto key:{"collapseSpeed","maxCollapseObjects"}) {
        auto invalid=request;
        int limit=std::string_view(key)=="collapseSpeed"?1200:10000;
        for(auto const& value:J::array({-1,limit+1,0.25,4294967296ULL,true,"1",nullptr})) {
            invalid[key]=value;
            assert(!Scope::read(invalid));
        }
        invalid[key]=limit;
        assert(Scope::read(invalid));
    }
    for(auto key:{"materials","operatorsOnly","dropBlocks"}) {
        auto invalid=request;
        invalid[key]="unknown";
        assert(!Scope::read(invalid));
    }
    auto s=Scope::read(request);
    assert(s && s->matches("qa-01",0) && !s->matches("qa-02",0) && !s->matches("qa-01",1));
    assert(s->contains({-5,0,-3}) && s->contains({2,10,3}) && !s->contains({3,10,3}));
    for(auto key:{"min","max","levelId"}) {
        auto invalid=request;
        invalid.erase(key);
        assert(!Scope::read(invalid));
    }
    for(auto const& value:J::array({-1,3,0.5,4294967296ULL,"0"})) {
        auto invalid=request;
        invalid["dimension"]=value;
        assert(!Scope::read(invalid));
    }
    request["max"][0]=-6;
    assert(!Scope::read(request));
    std::cout<<"Vanilla gravity default and explicit world, dimension and region checks passed\n";
}
