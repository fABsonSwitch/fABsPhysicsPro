#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FPP_WAVE_ABI_V1 1u
#define FPP_WAVE_OUTSIDE 0u
#define FPP_WAVE_AIR 1u
#define FPP_WAVE_INSIDE 2u

/* Caller-owned state. Initialize once per world, advance once per simulation step.
 * Copy this value or synchronize it before sampling on another thread. */
typedef struct FppWaveStateV1 {
    double ocean_time;
    float speed_factor, height_factor;
    float base_speed, height_multiplier, horizontal_scale;
    uint32_t reserved; /* zero */
} FppWaveStateV1;

/* Positions are in blocks. The anchor must be shared by all sampling points.
 * layer_y = top water block coordinate, weight = interpolated local ocean mask.
 * Only submit points belonging to a known water column. */
typedef struct FppWavePointV1 {
    double x, y, z;
    int32_t anchor_x, anchor_z, layer_y;
    float weight;
} FppWavePointV1;

typedef struct FppWaveSampleV1 {
    double height;     /* unattenuated wave height relative to still water */
    double offset;     /* vertical offset attenuated with distance from the layer */
    double normal_x, normal_y, normal_z;
    double force_x, force_y, force_z; /* Java contact vector, not acceleration */
    uint32_t contact;
    uint32_t reserved;
} FppWaveSampleV1;

/* Return 1 for success, 0 for invalid parameters without changing the destination. */
typedef struct FppWaveApiV1 {
    uint32_t size, version;
    uint32_t (*initialize)(FppWaveStateV1* state);
    uint32_t (*advance)(FppWaveStateV1* state, double seconds, float rain, float thunder);
    uint32_t (*sample)(const FppWaveStateV1* state, const FppWavePointV1* point, FppWaveSampleV1* result);
} FppWaveApiV1;

typedef const FppWaveApiV1* (*FppGetWaveApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_WAVES)
__declspec(dllexport)
#endif
const FppWaveApiV1* fABsPhysicsPro_GetWaveApi(uint32_t version);
#ifdef __cplusplus
}
#endif
