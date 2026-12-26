#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "BoatApi.h"
#include "BoatPoseApi.h"
#include "WaveApi.h"
#include "SnowApi.h"
#include "SurfaceApi.h"
#include "WindApi.h"

typedef void (*SetEnabledFn)(uint32_t);
typedef void (*TickFn)(uint64_t, const char*);
uint32_t sampleBoatPose(FppGetBoatPoseApiFn, uint64_t, float, FppBoatPoseV1*);

#define RESOLVE(type,var,name) type var; do { \
    FARPROC address = GetProcAddress(provider, name); \
    assert(address != NULL && sizeof(address) == sizeof(var)); \
    memcpy(&var, &address, sizeof(var)); \
} while (0)

int wmain(int argc, wchar_t** argv) {
    assert(argc == 2);
    HMODULE provider = LoadLibraryExW(argv[1], NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    assert(provider != NULL);
    RESOLVE(FppGetBoatApiFn, boats, "fABsPhysicsPro_GetBoatApi");
    RESOLVE(FppGetWaveApiFn, waves, "fABsPhysicsPro_GetWaveApi");
    RESOLVE(FppGetBoatPoseApiFn, poses, "fABsPhysicsPro_GetBoatPoseApi");
    RESOLVE(FppGetSnowApiFn, snow, "fABsPhysicsPro_GetSnowApi");
    RESOLVE(FppGetSurfaceApiFn, surface, "fABsPhysicsPro_GetSurfaceApi");
    RESOLVE(FppGetWindApiFn, wind, "fABsPhysicsPro_GetWindApi");
    RESOLVE(SetEnabledFn, enable, "testSetEnabled");
    RESOLVE(TickFn, tick, "testTick");
    assert(!boats(1) && !waves(1) && !poses(1) && !snow(1));
    enable(1);
    assert(wind(1) && !wind(2) && wind(1)->camera && !wind(1)->camera(NULL));
    assert(surface(1) && !surface(2) && !surface(1)->read(NULL));
    assert(!snow(2) && snow(1) && snow(1)->size==sizeof(FppSnowApiV1));
    assert(snow(1)->copy(NULL,0,NULL)==0);
    assert(!boats(2) && !waves(2) && !poses(2));
    const FppBoatApiV1* registry = boats(1);
    const FppWaveApiV1* water = waves(1);
    assert(registry && water && poses(1));
    assert(registry->size == sizeof(*registry) && water->size == sizeof(*water));
    char name[] = "consumer:boat";
    const uint64_t token = registry->register_type(name);
    name[0] = 'x';
    assert(token && registry->classify("consumer:boat") == FPP_BOAT_CUSTOM);
    FppWaveStateV1 state = {0};
    FppWavePointV1 point = {1,63,1,0,0,62,1};
    FppWaveSampleV1 wave = {0};
    assert(water->initialize(&state) && water->advance(&state,0.05,0,0));
    assert(water->sample(&state,&point,&wave) && wave.normal_y > 0.);
    FppBoatPoseV1 pose = {0};
    const uint64_t id = UINT64_C(0x100000005);
    for (int i=0; i<20; ++i) tick(id,"consumer:boat");
    assert(sampleBoatPose(poses,id,0.5f,&pose));
    assert(pose.roll != 0. && pose.pitch != 0. && pose.y_offset != 0.);
    assert(!sampleBoatPose(poses,5,1.f,&pose));
    assert(registry->unregister_type(token));
    tick(id,"consumer:boat");
    assert(!sampleBoatPose(poses,id,1.f,&pose));
    enable(0);
    assert(!wind(1));
    assert(!surface(1));
    assert(!boats(1) && !waves(1) && !poses(1) && !snow(1));
    assert(FreeLibrary(provider));
    puts("C11 consumer passed DLL resolution, copied ID, wave, live pose, 64-bit runtime ID and cleanup checks.");
    return 0;
}
