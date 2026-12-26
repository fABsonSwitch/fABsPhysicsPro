#define WIN32_LEAN_AND_MEAN
#include "PhysicsPro.h"
#include <assert.h>
#include <stdio.h>
typedef void (*Enable)(uint32_t);

int wmain(int argc,wchar_t** argv) {
    FppConnection c={0};
    assert(argc==2 && !fppConnect(&c) && c.lease.module==NULL);
    HMODULE fixture=LoadLibraryExW(argv[1],NULL,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(fixture && !fppConnect(&c));
    FabsModLease lease={0};
    assert(fabsModAcquire(&lease,L"fABsPhysicsPro.dll"));
    Enable enable=NULL;
    assert(!fabsModResolve(&lease,"absent",&enable,sizeof(enable)) && !enable);
    assert(fabsModResolve(&lease,"testSetEnabled",&enable,sizeof(enable)));
    enable(1);
    assert(fppConnect(&c) && fppConnect(&c));
    assert(c.boats && c.waves && c.poses && c.snow && c.surface && c.wind);
    assert(FreeLibrary(fixture));
    fabsModRelease(&lease);
    uint64_t owner=c.boats->register_type("example:dinghy");
    assert(owner && c.boats->classify("example:dinghy")==FPP_BOAT_CUSTOM);
    assert(c.boats->unregister_type(owner));
    enable(0);
    assert(!fppRefresh(&c) && !c.boats && !c.waves && !c.poses && !c.snow && !c.surface && !c.wind);
    enable(1);
    assert(fppRefresh(&c) && c.boats->classify("example:dinghy")==FPP_BOAT_NONE);
    enable(0);
    fppDisconnect(&c);
    fppDisconnect(&c);
    assert(!fppConnect(&c) && !GetModuleHandleW(L"fABsPhysicsPro.dll"));
    puts("Optional C API: absence, six capabilities, registration, disable, refresh and unload passed.");
}
