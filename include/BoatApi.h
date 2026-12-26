#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FPP_BOAT_ABI_V1 1u
#define FPP_BOAT_NONE 0u
#define FPP_BOAT_VANILLA 1u
#define FPP_BOAT_CUSTOM 2u

/* All strings are NUL-terminated lowercase namespace:path entity IDs.
 * The registry copies IDs. Handles are process-local and expire on disable.
 * No callbacks, allocation ownership or actor pointers cross this boundary. */
typedef struct FppBoatApiV1 {
    uint32_t size;
    uint32_t version;
    uint64_t (*register_type)(const char* entity_id); /* 0 = unavailable, invalid or already owned */
    uint32_t (*unregister_type)(uint64_t handle);     /* 1 = removed */
    uint32_t (*classify)(const char* entity_id);       /* FPP_BOAT_* */
} FppBoatApiV1;

typedef const FppBoatApiV1* (*FppGetBoatApiFn)(uint32_t version);
#if defined(_WIN32) && defined(FPP_BUILDING_API)
__declspec(dllexport)
#endif
const FppBoatApiV1* fABsPhysicsPro_GetBoatApi(uint32_t version);

#ifdef __cplusplus
}
#endif
