#pragma once
#include "FabsModApi.h"
#include "BoatApi.h"
#include "BoatPoseApi.h"
#include "WaveApi.h"
#include "SnowApi.h"
#include "SurfaceApi.h"
#include "WindApi.h"

/* Header-only client and dedicated-server adapter for optional integrations.
   Zero-initialize before connecting. Do not copy an active connection. */
typedef struct FppConnection {
    FabsModLease lease;
    const FppBoatApiV1* boats;
    const FppWaveApiV1* waves;
    const FppBoatPoseApiV1* poses;
    const FppSnowApiV1* snow;
    const FppSurfaceApiV1* surface;
    const FppWindApiV1* wind;
} FppConnection;

static inline void fppDisconnect(FppConnection* c) {
    if (!c) return;
    FabsModLease lease=c->lease;
    memset(c,0,sizeof(*c));
    fabsModRelease(&lease);
}

/* Fetch each capability independently. A disabled provider returns no tables.
   Refresh on enable/disable notifications, with no concurrent readers. */
static inline int fppRefresh(FppConnection* c) {
    if (!c) return 0;
#define FPP_BIND(member,feature) do { \
    FppGet##feature##ApiFn get=NULL; \
    c->member=NULL; \
    if (fabsModResolve(&c->lease,"fABsPhysicsPro_Get" #feature "Api",&get,sizeof(get))) { \
        const Fpp##feature##ApiV1* result=get(1u); \
        if (result && result->size>=sizeof(*result) && result->version==1u) c->member=result; \
    } \
} while(0)
    FPP_BIND(boats,Boat);
    FPP_BIND(waves,Wave);
    FPP_BIND(poses,BoatPose);
    FPP_BIND(snow,Snow);
    FPP_BIND(surface,Surface);
    FPP_BIND(wind,Wind);
#undef FPP_BIND
    return c->boats || c->waves || c->poses || c->snow || c->surface || c->wind;
}

static inline int fppConnect(FppConnection* c) {
    if (!c) return 0;
    if (!c->lease.module && !fabsModAcquire(&c->lease,L"fABsPhysicsPro.dll")) return 0;
    if (fppRefresh(c)) return 1;
    fppDisconnect(c);
    return 0;
}
