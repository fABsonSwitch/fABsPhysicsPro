#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PhysicsPro.h"
#include <cassert>
#include <cstdio>
#ifdef FPP_TEST_EPIC
#include "EpicFightApi.h"
#endif

struct TestTable { uint32_t version, structSize; };
extern "C" __declspec(dllexport) TestTable const* testGetTable(uint32_t version) {
    static TestTable const small{1,4}, wrong{3,8}, good{4,8};
    if(version==1) return &small;
    if(version==2) return &wrong;
    return version==4 ? &good : nullptr;
}

int main(){
    FabsModLease lease{};
    auto get=[&](uint32_t v){
        return fabsModQuery<decltype(&testGetTable)>(lease,"testGetTable",v,&TestTable::structSize);
    };
    assert(!get(4));
    assert(fabsModAcquire(&lease,L"optional-cpp.exe"));
    assert(!get(1) && !get(2) && !get(3) && get(4));
#ifdef FPP_TEST_EPIC
    // Compile with the actual host contract. This process has no game DLLs.
    assert(!fabsModQuery<EpicFightGetApiFn>(lease,"EpicFight_GetApi",1,&EpicFightApi::structSize));
#endif
    fabsModRelease(&lease);
    assert(!get(4));
    FppConnection physics{};
    assert(!fppConnect(&physics));
    std::puts("C++ optional API: missing, undersized, wrong version, valid and released tables passed.");
}
