# Optional integration for Windows mods

Use the headers in `include` from a Windows x64 C11 or C++20 project. Discover the installed provider during mod enable or after dependencies are ready. Neither helper loads a missing DLL. Ship your own mod without bundling another copy of the provider.

## Physics Pro

```cpp
#define NOMINMAX
#include "PhysicsPro.h"

FppConnection physics{};
uint64_t boatType{};

void connectBoat() {
    if (boatType || !fppConnect(&physics) || !physics.boats) return;
    boatType = physics.boats->register_type("example:dinghy");
}

void disconnectBoat() {
    if (boatType && physics.boats) physics.boats->unregister_type(boatType);
    boatType = 0;
    fppDisconnect(&physics);
}
```

Use a single owner per connection. Stop readers before refreshing or disconnecting. Call the disconnect path before provider shutdown and reconnect after enable. Registration handles expire on disable. Never call the loader from DllMain. Check each field before using it and keep the normal gameplay path when the provider is absent.

| Field | Targets | Purpose |
| --- | --- | --- |
| boats | Both | Register custom entity identifiers, classify and release ownership |
| waves | Both | Sample height, contact and force from caller-owned wave state |
| wind | Both | Sample wind. Check the optional client camera function separately |
| poses | Client | Read interpolated boat transforms using a 64-bit runtime ID |
| snow | Client | Copy changed block densities and a revision number |
| surface | Client | Copy weather and ripple events once per frame sequence |

Treat client data as visual input. A registration does not move the hull, change a hitbox or synchronize remote players. A custom renderer must apply the returned transform once to its own model. The game retains ownership of all entities.

## Other providers

Use `FabsModApi.h` independently for other Windows mods. This example uses the existing Epic Fight client header and its original field order.

```cpp
#include "EpicFightApi.h"
#include "FabsModApi.h"

FabsModLease lease{};
if (fabsModAcquire(&lease, L"fABsEpicFight.dll")) {
    auto const* host = fabsModQuery<EpicFightGetApiFn>(
        lease, "EpicFight_GetApi", 1, &EpicFightApi::structSize);
    if (host) {
        // Use the documented host thread for gameplay, the client thread for UI.
    }
    fabsModRelease(&lease);
}
```

Use only the documented getter from the matching provider header. New providers should export a versioned C function returning a read-only table of fixed-width fields and typed functions. Extend the end of a table for compatible additions. Change the ABI version for incompatible layouts. A consumer must stop using a table before releasing its module reference. Mods without a public interface need an adapter before they can exchange data.

## Importing a Java profile

Run `python tools/export_profile.py "path/to/Fabric 26.4" build/profile-export` after the first launch of v190b. The destination must be new. Review `coverage.json` and the five generated configuration files before installing. The exporter reads only the mod metadata and client settings. It leaves both games unchanged. Run `python tests/profile.py` to check aliases and validation.
