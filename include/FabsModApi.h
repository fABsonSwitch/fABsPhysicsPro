#pragma once
/* Optional Windows x64 mod discovery. No import library, DLL loading, or
   static initialization. Call from the mod lifecycle, never DllMain.
   Hold one reference until all consumers have stopped calling the API. */
#include <windows.h>
#include <stdint.h>
#include <string.h>

typedef struct FabsModLease { HMODULE module; } FabsModLease;

static inline int fabsModAcquire(FabsModLease* lease,const wchar_t* loadedName) {
    if (!lease || lease->module || !loadedName || !*loadedName) return 0;
    HMODULE h=NULL;
    if (!GetModuleHandleExW(0,loadedName,&h)) return 0;
    lease->module=h;
    return 1;
}

static inline void fabsModRelease(FabsModLease* lease) {
    if (!lease || !lease->module) return;
    HMODULE h=lease->module;
    lease->module=NULL;
    FreeLibrary(h);
}

/* Resolve into the provider's exact function pointer type. The typed getter
   must still be called to confirm the requested feature is currently enabled. */
static inline int fabsModResolve(const FabsModLease* lease,const char* symbol,
                                void* dest,size_t bytes) {
    if (!dest || bytes!=sizeof(FARPROC)) return 0;
    FARPROC fn=lease && lease->module && symbol && *symbol ?
               GetProcAddress(lease->module,symbol) : NULL;
    memcpy(dest,&fn,sizeof(fn));
    return fn!=NULL;
}

#ifdef __cplusplus
// Include the provider's own header and use its getter and size member.
// This also handles the original Epic Fight ABI (version, structSize).
template<class Getter,class Table>
inline Table const* fabsModQuery(FabsModLease const& lease,char const* name,
                                uint32_t version,uint32_t Table::*size) {
    Getter get=nullptr;
    if (!fabsModResolve(&lease,name,&get,sizeof(get))) return nullptr;
    auto const* api=get(version);
    return api && api->version==version && api->*size>=sizeof(Table) ? api : nullptr;
}
#endif
