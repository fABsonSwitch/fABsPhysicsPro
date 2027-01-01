param([string]$JsonInclude = $env:NLOHMANN_INCLUDE)
$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    New-Item -ItemType Directory build -Force | Out-Null
    cl.exe /nologo /std:c11 /W4 /WX /Iinclude /c tests/consumer.c /Fo:build/consumer.obj
    if ($LASTEXITCODE) { throw "Public C ABI layout test failed" }
    cl.exe /nologo /std:c++20 /EHsc /utf-8 /W4 /Iinclude /Isrc tests/boats.cpp src/BoatApi.cpp /Fo:build/ /Fe:build/boats.exe /link /IMPLIB:build/boats.lib
    if ($LASTEXITCODE) { throw "Test compilation failed" }
    & ./build/boats.exe
    if ($LASTEXITCODE) { throw "Boat tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /Isrc tests/entry.cpp /Fo:build/ /Fe:build/entry.exe
    if ($LASTEXITCODE) { throw "Entry test compilation failed" }
    & ./build/entry.exe
    if ($LASTEXITCODE) { throw "Water entry tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /Isrc tests/sprint.cpp /Fo:build/ /Fe:build/sprint.exe
    if ($LASTEXITCODE) { throw "Sprint test compilation failed" }
    & ./build/sprint.exe
    if ($LASTEXITCODE) { throw "Sprint tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /WX /Isrc tests/weather.cpp /Fo:build/ /Fe:build/weather.exe
    if ($LASTEXITCODE) { throw "Weather test compilation failed" }
    & ./build/weather.exe
    if ($LASTEXITCODE) { throw "Weather tests failed" }
    foreach ($side in 'C','S') {
        cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /WX "/DLL_PLAT_$side" /Isrc /Iinclude tests/wind.cpp src/WindApi.cpp src/BoatApi.cpp /Fo:build/ "/Fe:build/wind-$side.exe" /link "/IMPLIB:build/wind-$side.lib"
        if ($LASTEXITCODE) { throw "Wind $side test compilation failed" }
        & "./build/wind-$side.exe"
        if ($LASTEXITCODE) { throw "Wind $side tests failed" }
    }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /WX /Iinclude /Isrc tests/snow.cpp src/BoatApi.cpp src/client/SnowApi.cpp /Fo:build/ /Fe:build/snow.exe /link /IMPLIB:build/snow.lib
    if ($LASTEXITCODE) { throw "Snow test compilation failed" }
    & ./build/snow.exe
    if ($LASTEXITCODE) { throw "Snow tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /Iinclude /Isrc tests/snow_surface.cpp /Fo:build/ /Fe:build/snow_surface.exe
    if ($LASTEXITCODE) { throw "Snow surface test compilation failed" }
    & ./build/snow_surface.exe
    if ($LASTEXITCODE) { throw "Snow surface tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /WX /Iinclude /Isrc tests/surface.cpp src/BoatApi.cpp src/client/SurfaceApi.cpp /Fo:build/ /Fe:build/surface.exe /link /IMPLIB:build/surface.lib
    if ($LASTEXITCODE) { throw "Surface test compilation failed" }
    & ./build/surface.exe
    if ($LASTEXITCODE) { throw "Surface tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /WX /Iinclude /Isrc tests/storm.cpp /Fo:build/ /Fe:build/storm.exe
    if ($LASTEXITCODE) { throw "Weather cycle test compilation failed" }
    & ./build/storm.exe
    if ($LASTEXITCODE) { throw "Weather cycle tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /Iinclude /Isrc tests/waves.cpp src/WaveApi.cpp src/BoatApi.cpp /Fo:build/ /Fe:build/waves.exe /link /IMPLIB:build/waves.lib
    if ($LASTEXITCODE) { throw "Wave test compilation failed" }
    & ./build/waves.exe
    if ($LASTEXITCODE) { throw "Wave tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc tests/ocean-classic.cpp src/WaveApi.cpp src/BoatApi.cpp /Fo:build/ /Fe:build/ocean-classic.exe /link /IMPLIB:build/ocean-classic.lib
    if ($LASTEXITCODE) { throw "Ocean test compilation failed" }
    & ./build/ocean-classic.exe
    if ($LASTEXITCODE) { throw "Ocean tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc tests/ocean-mask.cpp /Fo:build/ /Fe:build/ocean-mask.exe
    if ($LASTEXITCODE) { throw "Ocean mask test compilation failed" }
    & ./build/ocean-mask.exe
    if ($LASTEXITCODE) { throw "Ocean mask tests failed" }
    if ($JsonInclude) {
        if (!(Test-Path -LiteralPath "$JsonInclude/nlohmann/json.hpp")) { throw "Missing nlohmann/json.hpp in JsonInclude" }
        foreach ($test in "cloth-assignments","cloth-wings","cloth-editor","cloth-render-anchor","cloth-visibility","wardrobe-tab","collapse-scope","block-defaults",
                          "hull-interior","cloth-player","dynamic-blocks","dynamic-hitbox","dynamic-ids",
                          "liquid-partial","liquid-response","wall-fuel","mob-parts","smoke-reference") {
            cl.exe /nologo /std:c++20 /EHsc /utf-8 /O2 /fp:strict /W4 /WX /Iinclude /Isrc "/I$JsonInclude" "tests/$test.cpp" /Fo:build/ "/Fe:build/$test.exe"
            if ($LASTEXITCODE) { throw "Compilation failed for $test" }
            if ($test -eq "smoke-reference") {
                & "./build/$test.exe" --strict
            } else {
                & "./build/$test.exe"
            }
            if ($LASTEXITCODE) { throw "Checks failed for $test" }
        }
    } else { Write-Host "Skipping wardrobe and block configuration tests. Pass -JsonInclude with the nlohmann include directory to run them." }
    foreach ($name in @("ocean-mesh","ocean-tile","rider","hullmask","wake-effects","entity-water","ripple-kernel","foam","fft-ocean","fft-contacts","tessellation","ocean-subdivision","ocean-subdivision-pairs","ocean-streams","weather-field","weather-particle-batch","cape-draw","weather-view","smoke","smoke-parity","playback-state","replay-view","smoke-seek","removal-policy","volumetric","fire","fire-parity","burning-debris","physics-burn","debris-clock","block-debris-effects","gui-physics","quick-setup","quick-setup-review","controls","performance","precipitation","wind-audio","weather-replacement","snow-terrain","snow-coverage","snow-lod","snow-camera","snow-modulation","snow-halo","snow-distance","snow-updates","snow-timing","snow-faces","splash-collision","explosion-spray","liquid-flow-audio","liquid-use","liquid-client","liquid-settings","liquid-parameters","liquid-solver","liquid-collision","block-debris","block-debris-draw","block-debris-water","block-debris-mining","mining-windows","block-debris-sprites","block-debris-triangles","block-debris-contacts","block-debris-sound","block-debris-grab","block-debris-grab-key","block-debris-grab-tap","block-debris-joint","block-debris-wind","block-debris-explosion","block-debris-collapse","ragdoll-rig","ragdoll-dynamics","ragdoll-mesh","ragdoll-roles","ragdoll-policy","mob-draw","mob-fragments","joint-blood","mob-rules","dropped-item","item-fragments","projectiles","cloth","cloth-banner","banner-pole","banner-patterns","rope","vines","plants","vegetation","dynamic-block-capture","hardware","physics-menu","liquid-surface","liquid-draw","ripple-bridge","ripple-relay")) {
        $extraSources = @()
        if ($name -eq "entity-water") { $extraSources = @("src/WaveApi.cpp","src/BoatApi.cpp") }
        cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc "tests/$name.cpp" @extraSources /Fo:build/ "/Fe:build/$name.exe" /link "/IMPLIB:build/$name.lib"
        if ($LASTEXITCODE) { throw "$name test compilation failed" }
        & "./build/$name.exe"
        if ($LASTEXITCODE) { throw "$name tests failed" }
    }
    cl.exe /nologo /std:c++20 /EHsc /O2 /utf-8 /W4 /Iinclude /Isrc tests/shore.cpp src/WaveApi.cpp src/BoatApi.cpp src/client/BoatPoseApi.cpp /Fo:build/ /Fe:build/shore.exe /link /IMPLIB:build/shore.lib
    if ($LASTEXITCODE) { throw "Shore test compilation failed" }
    & ./build/shore.exe
    if ($LASTEXITCODE) { throw "Shore and wake integration tests failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc tests/waterline.cpp src/WaveApi.cpp src/BoatApi.cpp /Fo:build/ /Fe:build/waterline.exe /link /IMPLIB:build/waterline.lib
    if ($LASTEXITCODE) { throw "Waterline test compilation failed" }
    & ./build/waterline.exe
    if ($LASTEXITCODE) { throw "Waterline checks failed" }
    cl.exe /nologo /std:c++20 /EHsc /O2 /MD /LD /utf-8 /W4 /DLL_PLAT_C /Iinclude /Isrc tests/provider.cpp src/WaveApi.cpp src/BoatApi.cpp src/WindApi.cpp src/client/BoatPoseApi.cpp src/client/SnowApi.cpp src/client/SurfaceApi.cpp /Fo:build/ /Fe:build/portable-provider.dll /link /IMPLIB:build/portable-provider.lib
    if ($LASTEXITCODE) { throw "DLL fixture compilation failed" }
    cl.exe /nologo /std:c11 /MT /W4 /WX /Iinclude tests/DynamicConsumer.c build/consumer.obj /Fo:build/ /Fe:build/consumer.exe
    if ($LASTEXITCODE) { throw "C consumer compilation failed" }
    & ./build/consumer.exe (Resolve-Path ./build/portable-provider.dll).Path
    if ($LASTEXITCODE) { throw "Consumer integration failed" }
} finally { Pop-Location }
