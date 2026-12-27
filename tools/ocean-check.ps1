# Run in a Visual Studio x64 developer shell with PowerShell 7 and Node on PATH.
param([Parameter(Mandatory)][string]$JarDirectory,[string]$Javap='javap')
$ErrorActionPreference='Stop'
$JarDirectory=(Resolve-Path $JarDirectory).Path
Push-Location "$PSScriptRoot/.."
try {
    $out="build/ocean-id01"
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $expected=@{
        fabric='16E8BC785408F3C189268569517BBDC1D0E37C8E02B53D774B58A5247DEC8736'
        forge='A29007D697687D032C48314C089A360AA057271F4E6EBB546E3ED0125581B2AD'
    }
    $hashes=@{}
    $methods=@{}
    $constants=@{}
    foreach($loader in 'fabric','forge') {
        $file=Join-Path $JarDirectory "physics-mod-pro-v190b-$loader-mc-26.4.jar"
        if((Get-FileHash $file).Hash -cne $expected[$loader]) {throw "Unexpected $loader archive"}
        $z=[IO.Compression.ZipFile]::OpenRead($file)
        try {
            $entries=@('physics/ocean/OceanLayer','physics/ocean/OceanProcessor','physics/ocean/ProxyOceanLayer',
                'physics/ocean/ShaderInjectionOcean','physics/ocean/WaveFunction','physics/settings/OceanSettingsScreen',
                'render/OceanRenderer','render/util/OceanChunkUniform','render/util/OceanUniform') |
                ForEach-Object {"net/diebuddies/$_.class"}
            $entries+=@('core/ocean.fsh','core/ocean.vsh','include/ocean_legacy.glsl',
                'include/ocean_v3_api_fragment_legacy.glsl','include/ocean_v3_api_vertex_legacy.glsl',
                'include/iris/ocean.glsl') | ForEach-Object {"assets/physicsmod/shaders/$_"}
            foreach($entry in $entries) {
                $item=$z.GetEntry($entry)
                if(!$item) {throw "Missing $entry"}
                $s=$item.Open()
                try { $hash=(Get-FileHash -InputStream $s).Hash } finally { $s.Dispose() }
                if($loader -eq 'fabric') {$hashes[$entry]=$hash}
                elseif($hash -cne $hashes[$entry]) {throw "Source mismatch $entry"}
            }
            $reader=[IO.StreamReader]::new($z.GetEntry('assets/physicsmod/shaders/include/ocean_legacy.glsl').Open())
            try { $source=$reader.ReadToEnd() } finally { $reader.Dispose() }
            foreach($m in [regex]::Matches($source,'const (?:int|float) PHYSICS_(\w+) = ([0-9.]+);')) {
                $constants[$m.Groups[1].Value]=[double]::Parse($m.Groups[2].Value,[cultureinfo]::InvariantCulture)
            }
            if($constants.Count -ne 17) { throw "Unexpected shader parameters" }
        } finally { $z.Dispose() }
        $world = (& $Javap -p -c -constants -classpath $file net.diebuddies.physics.ocean.OceanWorld) -join [Environment]::NewLine
        if($LASTEXITCODE) { throw "Cannot inspect $loader ocean world" }
        foreach($method in 'update','getOceanTime','getGlobalTime','getOceanHeight','getOceanNormalIterationCount','createRenderUniform','addChunkColumn') {
            $body=($world -split '(?m)(?=^  (?:private|public|protected) )') | Where-Object {$_ -match "^  public \S+ $method\("}
            if(!$body -or $body.Count -ne 1) {throw "Missing method $method"}
            $canonical=($body -replace '#\d+', '#') -replace '\s+',' '
            if($loader -eq 'fabric') {$methods[$method]=$canonical}
            elseif($canonical -cne $methods[$method]) {throw "Method differs $method"}
        }
        foreach($field in 'oceanWeatherClear','oceanWeatherRain','oceanWeatherThunder','oceanBaseSpeed','isFftOceanEnabled','getHorizontalWindDirectionDegrees') {
            if(!$methods.update.Contains($field)) { throw "Missing clock input $field" }
        }
        if(!$methods.getOceanNormalIterationCount.Contains('float 35.0f') -or !$methods.getOceanHeight.Contains('float 13.0f')) {
            throw 'Unexpected ocean detail or amplitude'
        }
    }
    $constants | ConvertTo-Json | Set-Content -Encoding utf8 "$out/constants.json"
    $hashes | ConvertTo-Json | Set-Content -Encoding utf8 "$out/digests.json"
    "Matched $($hashes.Count) entries and $($methods.Count) OceanWorld methods across both loaders."
    cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc tests/ocean-classic.cpp src/WaveApi.cpp src/BoatApi.cpp "/Fo:$out/" "/Fe:$out/test.exe" /link "/IMPLIB:$out/test.lib"
    if($LASTEXITCODE) { throw 'Test compilation failed' }
    & "./$out/test.exe"
    if($LASTEXITCODE) { throw 'Ocean test failed' }
    cl.exe /nologo /std:c++20 /EHsc /O2 /fp:strict /utf-8 /W4 /WX /Iinclude /Isrc tools/ocean-export.cpp "/Fo:$out/" "/Fe:$out/export.exe"
    if($LASTEXITCODE) { throw 'Export compilation failed' }
    & "./$out/export.exe" > "$out/samples.csv"
    if($LASTEXITCODE) { throw 'CSV export failed' }
    node tests/ocean-compare.cjs "$out/constants.json" "$out/samples.csv"
    if($LASTEXITCODE) { throw 'Independent coefficient comparison failed' }
} finally { Pop-Location }
