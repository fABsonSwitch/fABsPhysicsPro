#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Optional client-side renderer interface. Snapshot contains altered snow blocks only.
   Ignore records after level exit. No pointers to engine objects cross this boundary. */
#define FPP_SNOW_ABI_V1 1u
#define FPP_SNOW_MAX_BLOCKS_V1 4096u

typedef struct FppSnowBlockV1 {
    int32_t x, y, z;
    uint8_t layers;      /* 1..8, including 8 for full and powder snow */
    uint8_t resolution;  /* N = 2 or 4 samples per block axis */
    uint8_t priority;    /* player affected this block */
    uint8_t reserved;
    /* Local center (i+0.5)/N. Positive values inside snow. Entries beyond N^3 unused.
       Index = x + N * (z + N * y), signed range -127..127. */
    int8_t density[64];
} FppSnowBlockV1;

typedef struct FppSnowApiV1 {
    uint32_t size, version;
    /* Returns required count. If out is null or too small no records are copied.
       Optional revision changes whenever a new snapshot replaces the previous one.
       All fields and records come from the same client snapshot. */
    uint32_t (*copy)(FppSnowBlockV1* out, uint32_t capacity, uint64_t* revision);
} FppSnowApiV1;
typedef const FppSnowApiV1* (*FppGetSnowApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_SNOW)
__declspec(dllexport)
#endif
const FppSnowApiV1* fABsPhysicsPro_GetSnowApi(uint32_t version);
#ifdef __cplusplus
}
#endif
