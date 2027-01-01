# Run after building both x64 targets. Requires llvm-readobj on PATH.
param([string]$Python = "python")
$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    $id = "fABsPhysicsPro"
    $version = [regex]::Match((Get-Content common.lua -Raw), 'local version = "([^"]+)"').Groups[1].Value
    if (!$version) { throw "Missing version" }
    $runtime = [regex]::Match((Get-Content src/Mod.cpp -Raw), 'constexpr auto version\s*=\s*"([^"]+)"').Groups[1].Value
    if ($runtime -cne $version) { throw "Runtime and water library versions must match common.lua" }
    $out = New-Item -ItemType Directory -Path dist -Force
    $hashes = foreach ($side in "client","server") {
        $folder = (Resolve-Path "$side/bin/$id").Path
        $binary = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes("$folder/$id.dll"))
        if ($binary -match '\bQA[0-9]{3,}\s') { throw "Test instrumentation found in $side DLL. Rebuild before packaging." }
        # A cached wearable test build can still refer to a local texture.
        if ($binary.Replace("`0", '') -match 'cloth[/\\]qa[0-9]+\b') {
            throw "Local cape fixture found in $side DLL. Rebuild before packaging."
        }
        $manifest = Get-Content "$folder/manifest.json" -Raw -Encoding utf8 | ConvertFrom-Json
        if ($manifest.name -cne $id -or $manifest.entry -cne "$id.dll" -or $manifest.version -cne $version -or
            $manifest.type -cne 'native' -or $manifest.platform -cne $side -or $manifest.modmenu.name -cne "fABs’ Physics Pro" -or
            $manifest.modmenu.icon -cne 'icon.png') {
            throw "Wrong manifest for $side"
        }
        $dump = (& llvm-readobj --coff-exports --coff-imports "$folder/$id.dll") -join [Environment]::NewLine
        if ($LASTEXITCODE) { throw "Cannot inspect $side DLL" }
        $exports = [regex]::Matches($dump, '(?m)^\s*Name: (\S+)') | ForEach-Object { $_.Groups[1].Value }
        if ($dump -notmatch 'Format: COFF-x86-64' -or $exports -cnotcontains 'll_mod_load' -or
            $exports -cnotcontains 'LeviLamina.dll' -or $exports -cnotcontains 'fABsPhysicsPro_GetBoatApi' -or
            $exports -cnotcontains 'fABsPhysicsPro_GetWaveApi' -or
            $exports -cnotcontains 'fABsPhysicsPro_GetWindApi' -or
            ($exports -ccontains 'fABsPhysicsPro_GetBoatPoseApi') -ne ($side -eq 'client') -or
            ($exports -ccontains 'fABsPhysicsPro_GetSnowApi') -ne ($side -eq 'client') -or
            ($exports -ccontains 'fABsPhysicsPro_GetSurfaceApi') -ne ($side -eq 'client') -or
            ($exports -ccontains 'fABsPhysicsPro_ClientBuild') -ne ($side -eq 'client') -or
            ($exports -ccontains 'fABsPhysicsPro_ServerBuild') -ne ($side -eq 'server') -or
            ($dump -match 'getInterpolatedPosition@Actor') -ne ($side -eq 'client') -or
            $dump -notmatch 'getDimension@Actor' -or
            ($dump -match 'getFeetPos@Actor') -ne ($side -eq 'client') -or
            ($dump -match 'getTemperature@Biome') -ne ($side -eq 'client') -or
            ($dump -match 'getParticleEffectInfo@ParticleEffectGroup') -ne ($side -eq 'client') -or
            ($dump -match 'isRainingAt@Weather') -ne ($side -eq 'client') -or
            ($dump -match 'getClientInstance@bedrock') -ne ($side -eq 'client') -or
            $dump -notmatch 'getTypeName@BlockType' -or
            $dump -notmatch 'destroyBlock@GameMode') {
            throw "Wrong DLL for $side"
        }
        $files = [ordered]@{ "manifest.json" = "$folder/manifest.json"; "$id.dll" = "$folder/$id.dll"; "icon.png" = (Resolve-Path icon.png).Path }
        if ($side -eq "client") {
            $files.Add("licenses/playback-sdk.txt", (Resolve-Path src/third_party/playback/LICENSE).Path)
            # A mod resource directory is discovered by LeviLamina. Never bundle a private pack.
            $pack = Join-Path $out.FullName "effects-$([guid]::NewGuid().ToString('N')).tmp"
            & $Python -B tools/export_effects.py $pack --signals
            if ($LASTEXITCODE) { throw "Effect pack export failed" }
            $effects = [IO.Compression.ZipFile]::OpenRead($pack)
            try {
                $prefix = 'resource_packs/PhysicsPro/'
                foreach ($entry in $effects.Entries) {
                    $rel = $entry.FullName
                    if ($rel -notmatch '^[a-zA-Z0-9_.-]+(/[a-zA-Z0-9_.-]+)*$' -or $rel.Split('/') -contains '..') {
                        throw "Invalid effect path $rel"
                    }
                    $stream = $entry.Open()
                    $buffer = [IO.MemoryStream]::new()
                    try {
                        $stream.CopyTo($buffer)
                        $files.Add(($prefix + $rel), $buffer.ToArray())
                    } finally { $buffer.Dispose(); $stream.Dispose() }
                }
                $rp = [Text.Encoding]::UTF8.GetString($files[$prefix + 'manifest.json']) | ConvertFrom-Json
                if (!$files.Contains($prefix + 'pack_icon.png') -or
                    ![System.Linq.Enumerable]::SequenceEqual([byte[]]$files[$prefix + 'pack_icon.png'], [IO.File]::ReadAllBytes($files['icon.png']))) {
                    throw 'Effects pack icon must match the mod icon'
                }
                if ($rp.header.uuid -ne 'ac9581cb-a1cb-4ec9-b68b-8a75eb7f73c3' -or
                    $rp.modules[0].type -ne 'resources' -or !$files.Contains($prefix + 'particles/ocean_splash.json') -or
                    !$files.Contains($prefix + 'particles/liquid_surface.json') -or
                    !$files.Contains($prefix + 'textures/particle/fpp_solid.png') -or
                    !$files.Contains($prefix + 'particles/ripple_signal.json')) {
                    throw 'Missing Physics Pro resource pack'
                }
            } finally { $effects.Dispose(); [IO.File]::Delete($pack) }
        }
        $name = "$id-$version-$side-windows-x64.zip"
        $temp = Join-Path $out.FullName "$name.$([guid]::NewGuid()).tmp"
        $archive = [IO.Compression.ZipFile]::Open($temp,'Create')
        try {
            foreach ($file in $files.Keys) {
                if ($files[$file] -is [byte[]]) {
                    $stream = $archive.CreateEntry("$id/$file").Open()
                    try { $stream.Write($files[$file], 0, $files[$file].Length) } finally { $stream.Dispose() }
                } else {
                    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $files[$file], "$id/$file")
                }
            }
        } finally { $archive.Dispose() }
        $archive = [IO.Compression.ZipFile]::OpenRead($temp)
        try {
            if ($archive.Entries.FullName -match '(^|/)collapse\.json$') { throw "Refusing to distribute a world collapse profile" }
            if ($archive.Entries.Count -ne $files.Count) { throw "Unexpected entries" }
            foreach ($file in $files.Keys) {
                $entry = $archive.GetEntry("$id/$file")
                if (!$entry) { throw "Missing entry $file" }
                $stream = $entry.Open()
                try { $actual = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
                finally { $stream.Dispose() }
                if ($files[$file] -is [byte[]]) {
                    $source = [IO.MemoryStream]::new($files[$file])
                    try { $expected = (Get-FileHash -InputStream $source -Algorithm SHA256).Hash } finally { $source.Dispose() }
                } else { $expected = (Get-FileHash -LiteralPath $files[$file]).Hash }
                if ($actual -ne $expected) { throw "Corrupt entry $file" }
            }
        } finally { $archive.Dispose() }
        $path = Join-Path $out.FullName $name
        Move-Item -LiteralPath $temp -Destination $path -Force
        "$((Get-FileHash $path).Hash)  $name"
    }
    $hashes | Set-Content "$out/SHA256SUMS-$version.txt" -Encoding ascii
    & $Python -B tools/check_install.py $version
    if ($LASTEXITCODE) { throw "Installer metadata or placement failed" }
    Get-ChildItem "$out/SHA256SUMS-*.txt" | Sort-Object Name | Get-Content |
        Set-Content "$out/SHA256SUMS.txt" -Encoding ascii
    $hashes
} finally { Pop-Location }
