# Run after building both x64 targets. Requires llvm-readobj on PATH.
param([string]$Python = "python")
$ErrorActionPreference = 'Stop'
Push-Location "$PSScriptRoot/.."
try {
    $id = "fABsPhysicsPro"
    $version = [regex]::Match((Get-Content common.lua -Raw), 'local version = "([^"]+)"').Groups[1].Value
    if (!$version) { throw "Missing version" }
    $out = New-Item -ItemType Directory -Path dist -Force
    $hashes = foreach ($side in "client","server") {
        $folder = (Resolve-Path "$side/bin/$id").Path
        $manifest = Get-Content "$folder/manifest.json" -Raw -Encoding utf8 | ConvertFrom-Json
        if ($manifest.name -cne $id -or $manifest.entry -cne "$id.dll" -or $manifest.version -cne $version -or
            $manifest.type -cne 'native' -or $manifest.platform -cne $side -or $manifest.modmenu.name -cne "fABs’ Physics Pro") {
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
        $files = @("manifest.json","$id.dll")
        if ($side -eq "client") {
            # Regenerate from the public definitions, never from an installed or local pack.
            $effects = "PhysicsPro-Effects.mcpack"
            $staged = Join-Path $folder "$effects.$([guid]::NewGuid()).tmp"
            & $Python -B tools/export_effects.py $staged
            if ($LASTEXITCODE) { throw "Effect pack export failed" }
            Move-Item -LiteralPath $staged -Destination "$folder/$effects" -Force
            $files += $effects
        }
        $name = "$id-$version-$side-windows-x64.zip"
        $temp = Join-Path $out.FullName "$name.$([guid]::NewGuid()).tmp"
        $archive = [IO.Compression.ZipFile]::Open($temp,'Create')
        try {
            foreach ($file in $files) {
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, "$folder/$file", "$id/$file")
            }
        } finally { $archive.Dispose() }
        $archive = [IO.Compression.ZipFile]::OpenRead($temp)
        try {
            if ($archive.Entries.FullName -match '(^|/)collapse\.json$') { throw "Refusing to distribute a world collapse profile" }
            if ($archive.Entries.Count -ne $files.Count) { throw "Unexpected entries" }
            foreach ($file in $files) {
                $entry = $archive.GetEntry("$id/$file")
                if (!$entry) { throw "Missing entry $file" }
                $stream = $entry.Open()
                try { $actual = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
                finally { $stream.Dispose() }
                if ($actual -ne (Get-FileHash "$folder/$file").Hash) { throw "Corrupt entry $file" }
            }
        } finally { $archive.Dispose() }
        $path = Join-Path $out.FullName $name
        Move-Item -LiteralPath $temp -Destination $path -Force
        "$((Get-FileHash $path).Hash)  $name"
    }
    $hashes | Set-Content "$out/SHA256SUMS-$version.txt" -Encoding ascii
    Get-ChildItem "$out/SHA256SUMS-*.txt" | Sort-Object Name | Get-Content |
        Set-Content "$out/SHA256SUMS.txt" -Encoding ascii
    $hashes
} finally { Pop-Location }
