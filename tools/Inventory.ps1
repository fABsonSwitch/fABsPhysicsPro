# Metadata and disassembly only. Never loads a supplied Java class.
param([Parameter(Mandatory)][string]$JarDirectory, [string]$Javap="javap")
$ErrorActionPreference="Stop"
$JarDirectory = (Resolve-Path $JarDirectory).Path
Push-Location "$PSScriptRoot/.."
try {
    New-Item -ItemType Directory build,reference -Force | Out-Null
    $classes = @('net.diebuddies.config.ConfigClient',
        'net.diebuddies.config.ConfigSnow',
        'net.diebuddies.config.ConfigServer',
        'net.diebuddies.config.ConfigBlocks',
        'net.diebuddies.config.ConfigCloth',
        'net.diebuddies.config.ConfigAnimations',
        'net.diebuddies.config.ConfigMobs',
        'net.diebuddies.config.ConfigVines',
        'net.diebuddies.render.fft.FftOceanSettings',
        'net.diebuddies.physics.snow.SnowConfiguration',
        'net.diebuddies.physics.wind.WeatherDomain',
        'net.diebuddies.physics.wind.WindSimulation',
        'net.diebuddies.minecraft.weather.WeatherEffects',
        'net.diebuddies.minecraft.weather.RainParticle',
        'net.diebuddies.minecraft.weather.SnowParticle',
        'net.diebuddies.minecraft.weather.DustParticle',
        'net.diebuddies.minecraft.weather.WeatherParticle',
        'net.diebuddies.physics.settings.blocks.BlockSetting',
        'net.diebuddies.physics.settings.mobs.MobSetting',
        'net.diebuddies.physics.DynamicsWorld')
    $inventory = [ordered]@{}
    foreach ($loader in 'fabric','forge') {
        $jar = Join-Path $JarDirectory "physics-mod-pro-v190b-$loader-mc-26.4.jar"
        $zip=[IO.Compression.ZipFile]::OpenRead($jar)
        try {
            $reader=[IO.StreamReader]::new($zip.GetEntry('physicsmod.mixins.json').Open())
            try { $mix = $reader.ReadToEnd() | ConvertFrom-Json } finally {$reader.Dispose()}
            $inventory[$loader] = [ordered]@{
                digest=(Get-FileHash $jar).Hash
                classes=@($zip.Entries.FullName | Where-Object { $_ -match '^net/diebuddies/.+\.class$' } |
                    ForEach-Object { $_.Substring(15).Replace('.class','') } | Sort-Object -CaseSensitive)
                mixins=@($mix.mixins)
                client=@($mix.client)
                server=@($mix.server)
            }
        } finally {$zip.Dispose()}
        & $Javap -classpath $jar -p -c -constants $classes > "build/settings-$loader.txt"
        if ($LASTEXITCODE) { throw "Cannot inspect $loader" }
    }
    $inventory | ConvertTo-Json -Depth 6 | Set-Content build/sources.json -Encoding utf8
    node tools/inventory.cjs
    if ($LASTEXITCODE) { throw "Could not reconcile loader inventory" }
} finally { Pop-Location }
