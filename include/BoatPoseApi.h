#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Client-only. Runtime ID refers to the current client level. No Actor pointers cross the DLL boundary. */
#define FPP_BOAT_POSE_ABI_V1 1u

typedef struct FppBoatPoseV1 {
    double y_offset;   /* blocks */
    double roll;       /* radians */
    double pitch;      /* radians */
    double velocity_y; /* blocks/tick at the latest simulation step */
    uint32_t airborne;
    uint32_t reserved;
} FppBoatPoseV1;

typedef struct FppBoatPoseApiV1 {
    uint32_t size;
    uint32_t version;
    /* partial_tick in [0,1] interpolates previous to current. Zero return leaves the output unchanged. */
    uint32_t (*read)(uint64_t runtime_id, float partial_tick, FppBoatPoseV1* out);
} FppBoatPoseApiV1;

typedef const FppBoatPoseApiV1* (*FppGetBoatPoseApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_POSES)
__declspec(dllexport)
#endif
const FppBoatPoseApiV1* fABsPhysicsPro_GetBoatPoseApi(uint32_t version);

#ifdef __cplusplus
}
#endif
