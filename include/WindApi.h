#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define FPP_WIND_ABI_V1 1u
typedef struct FppWindQueryV1 {
    uint64_t tick;                 /* Level time in ticks, 20 per second */
    int32_t block_x, block_y;      /* v190b samples x and y, independent of z */
    float partial_tick;            /* [0,1] */
    float rain, thunder;           /* [0,1] */
    uint32_t reserved;             /* zero */
} FppWindQueryV1;

typedef struct FppWindSampleV1 {
    float x, y, z;                 /* local wind field, unscaled */
    float heading_degrees;         /* [0,360) counterclockwise from +X toward +Z */
    float strength;                /* multiply field by this for local motion */
} FppWindSampleV1;

typedef struct FppCameraWindV1 {
    uint64_t tick;
    FppWindSampleV1 wind;
    float exposure;                /* 0 fully sheltered, 1 unobstructed */
    float volume, pitch;           /* normalized gain at default windVolume and playback ratio */
} FppCameraWindV1;

typedef struct FppWindApiV1 {
    uint32_t size, version;
    /* Stateless Overworld query using the reference strength defaults, available to both targets.
       Returns 1 on success and leaves output unchanged on failure. */
    uint32_t (*sample)(const FppWindQueryV1* query, FppWindSampleV1* output);
    /* Live camera snapshot uses current client configuration and shelter. Null function
       pointer on a dedicated server. Returns 0 without a valid client snapshot. */
    uint32_t (*camera)(FppCameraWindV1* output);
} FppWindApiV1;
typedef const FppWindApiV1* (*FppGetWindApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_WIND)
__declspec(dllexport)
#endif
const FppWindApiV1* fABsPhysicsPro_GetWindApi(uint32_t version);
#ifdef __cplusplus
}
#endif
