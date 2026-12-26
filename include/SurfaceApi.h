#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Client only. Positions are in world blocks. No actor, renderer or level pointers are shared. */
#define FPP_SURFACE_ABI_V1 1u
#define FPP_MAX_WEATHER_V1 512u
#define FPP_MAX_RIPPLES_V1 512u
enum FppWeatherKindV1 { FPP_RAIN = 1, FPP_SNOW = 2, FPP_DUST = 3 };
enum FppRippleKindV1 { FPP_RADIAL = 0, FPP_RAIN_RIPPLE = 1, FPP_BOAT_RIPPLE = 2 };

typedef struct FppPrecipitationV1 {
    double x, y, z;
    double previous_x, previous_y, previous_z;
    float quad_size;
    uint32_t argb;
    uint32_t kind;
    uint32_t age_ticks;
} FppPrecipitationV1;

typedef struct FppRippleV1 {
    double x, y, z;
    float strength, radius, softness, width;
    uint32_t kind;
    uint32_t reserved;
} FppRippleV1;

typedef struct FppSurfaceFrameV1 {
    uint64_t sequence;
    uint32_t particle_count, ripple_count;
    FppPrecipitationV1 particles[FPP_MAX_WEATHER_V1];
    FppRippleV1 ripples[FPP_MAX_RIPPLES_V1];
} FppSurfaceFrameV1;

typedef struct FppSurfaceApiV1 {
    uint32_t size, version;
    /* Caller owns output storage. Returns 1 for a current snapshot. Process ripple
       impulses only once per sequence. No backlog is retained if ticks are skipped.
       Returns 0 when disabled or outside the client world. */
    uint32_t (*read)(FppSurfaceFrameV1* out);
} FppSurfaceApiV1;
typedef const FppSurfaceApiV1* (*FppGetSurfaceApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_SURFACE)
__declspec(dllexport)
#endif
const FppSurfaceApiV1* fABsPhysicsPro_GetSurfaceApi(uint32_t version);
#ifdef __cplusplus
}
#endif
