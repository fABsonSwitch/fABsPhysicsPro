/* C11 consumer and compile-time layout checks, independent of all game headers. */
#include "BoatApi.h"
#include "BoatPoseApi.h"
#include "WaveApi.h"
#include "SnowApi.h"
#include "SurfaceApi.h"
#include "WindApi.h"
#include <stddef.h>
_Static_assert(sizeof(FppWindApiV1)==24 && sizeof(FppWindQueryV1)==32,"wind table");
_Static_assert(sizeof(FppWindSampleV1)==20 && sizeof(FppCameraWindV1)==40,"wind sample");
_Static_assert(sizeof(FppSurfaceApiV1)==16 && sizeof(FppSurfaceFrameV1)==57360,"surface table");
_Static_assert(sizeof(FppPrecipitationV1)==64 && offsetof(FppPrecipitationV1,argb)==52,"weather sample");
_Static_assert(sizeof(FppRippleV1)==48 && offsetof(FppRippleV1,kind)==40,"ripple");
_Static_assert(sizeof(FppSnowApiV1)==16 && offsetof(FppSnowApiV1,copy)==8,"snow table");
_Static_assert(sizeof(FppSnowBlockV1)==80 && offsetof(FppSnowBlockV1,density)==16,"snow record");
_Static_assert(sizeof(FppBoatApiV1) == 32 && offsetof(FppBoatApiV1, classify) == 24, "boat ABI");
_Static_assert(sizeof(FppWaveApiV1) == 32 && offsetof(FppWaveApiV1, sample) == 24, "wave ABI");
_Static_assert(sizeof(FppWavePointV1) == 40 && offsetof(FppWavePointV1, weight) == 36, "wave query");
_Static_assert(sizeof(FppWaveStateV1) == 32 && offsetof(FppWaveStateV1, reserved) == 28, "wave state");
_Static_assert(sizeof(FppWaveSampleV1) == 72 && offsetof(FppWaveSampleV1, contact) == 64, "wave output");
_Static_assert(sizeof(FppBoatPoseApiV1) == 16 && offsetof(FppBoatPoseApiV1, read) == 8, "pose ABI");
_Static_assert(sizeof(FppBoatPoseV1) == 40 && offsetof(FppBoatPoseV1, airborne) == 32, "boat pose");

uint32_t sampleBoatPose(FppGetBoatPoseApiFn getter, uint64_t id, float alpha, FppBoatPoseV1* pose) {
    const FppBoatPoseApiV1* api = getter ? getter(FPP_BOAT_POSE_ABI_V1) : NULL;
    if (!api || api->version != FPP_BOAT_POSE_ABI_V1 || api->size < sizeof(*api)) return 0;
    return api->read(id, alpha, pose);
}
