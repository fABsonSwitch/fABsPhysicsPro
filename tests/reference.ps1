# Read the supplied archives without loading any of their classes into a JVM.
param([Parameter(Mandatory)][string]$JarDirectory, [string]$Javap = "javap")
$ErrorActionPreference = "Stop"
$expected = @{
    fabric = "16E8BC785408F3C189268569517BBDC1D0E37C8E02B53D774B58A5247DEC8736"
    forge = "A29007D697687D032C48314C089A360AA057271F4E6EBB546E3ED0125581B2AD"
}
$constants = @{}
$waves = @{}
$sprint = @{}
$wind = @{}
foreach ($loader in 'fabric','forge') {
    $jar = Join-Path $JarDirectory "physics-mod-pro-v190b-$loader-mc-26.4.jar"
    if ((Get-FileHash $jar).Hash -ne $expected[$loader]) { throw "Unexpected $loader reference" }
    $code = (& $Javap -classpath $jar -p -c net.diebuddies.mixins.ocean.MixinBoat) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect $loader MixinBoat" }
    $constants[$loader] = ([regex]::Matches($code, '// double (\S+)') | ForEach-Object { $_.Groups[1].Value }) -join ','
    foreach ($feature in 'areOceanPhysicsEnabled','oceanParticles','IN_WATER','isInPhysicsAir','calculateYOffset','horizontalDistance','getYRot','Mth.lerp') {
        if (!$code.Contains($feature)) { throw "Missing $feature" }
    }
    if ([regex]::Matches($code,'iconst_5').Count -ne 2 -or $code -notmatch 'bipush\s+8' -or
        !$constants[$loader].StartsWith('0.1d,-1.0d,0.6d,0.5d') -or $constants[$loader] -notmatch '1\.15d') {
        throw "Changed splash model"
    }
    $config = (& $Javap -classpath $jar -p -c net.diebuddies.config.ConfigClient) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect $loader ConfigClient" }
    $init = $config.Substring($config.LastIndexOf('static {};'))
    foreach ($pair in @{'oceanRipples:Z'='iconst_1';'oceanRainDropParticles:Z'='iconst_0';
        'oceanRainPuddleAmount:F'='float 0\.5f';'particleRainOpacity:F'='fconst_1';
        'particleSnowOpacity:F'='fconst_1';'particleDustOpacity:F'='fconst_1'}.GetEnumerator()) {
        if ($init -notmatch "$($pair.Value)\s+\d+: putstatic[^\n]*Field $($pair.Key)") { throw "Changed $($pair.Key) default" }
    }
    $particles = (& $Javap -classpath $jar -p -c -constants net.diebuddies.minecraft.weather.WeatherParticle net.diebuddies.minecraft.weather.RainParticle net.diebuddies.minecraft.weather.SnowParticle net.diebuddies.minecraft.weather.DustParticle net.diebuddies.physics.ocean.OceanRippleImpulse) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect precipitation physics" }
    foreach ($value in 'double 0.98d','double 0.999d','float 0.002f','float 0.06f','double 196.0d',
        'float 0.14f','float 0.23f','OceanWorld.spawnRainRipple','FluidState.isSourceOfType',
        'float 0.65f','float 0.18f','float 0.28f','float 0.42f','float 0.38f','float 0.64f') {
        if (!$particles.Contains($value)) { throw "Changed $loader meteorology or impulses $value" }
    }
    foreach ($pair in @{'snowPhysics:Z'='iconst_1';'snowTracks:Z'='iconst_1';'snowQuality:I'='iconst_0';
        'snowTrackDistance:D'='double 48\.0d';'snowTrackEntities:I'='bipush\s+6'}.GetEnumerator()) {
        if ($init -notmatch "$($pair.Value)\s+\d+: putstatic[^\n]*Field $($pair.Key)") { throw "Changed $($pair.Key) default" }
    }
    $snow = (& $Javap -classpath $jar -p -c -constants net.diebuddies.physics.snow.SnowWorld 'net.diebuddies.physics.snow.SnowWorld$1' net.diebuddies.physics.snow.WorldContouring net.diebuddies.physics.snow.IChunk net.diebuddies.physics.snow.math.SDFBoxRound net.diebuddies.physics.snow.thread.SnowChunkCreator) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect snow" }
    foreach ($value in 'SDFBoxRound.setPriority','applyEntitySnowTracks','ConfigClient.snowTrackEntities',
        'ConfigClient.snowTrackDistance','Vector3d.distanceSquared','ChunkContouring.setDataSnowTrack',
        'LivingEntity.yBodyRot','SDF.getDistance','WorldContouring.changeDensity','SnowLayerBlock.LAYERS',
        'Math.remapClamp','double 127.0d','double 0.1d','double 3.0d') {
        if (!$snow.Contains($value)) { throw "Changed $loader snow model $value" }
    }
    foreach ($pair in @{'weatherClearStrength:F'='float 0\.1f';'weatherRainStrength:F'='fconst_1';
        'weatherThunderStrength:F'='float 1\.4f';'weatherRainParticleAmount:I'='iconst_5';
        'weatherThunderParticleAmount:I'='iconst_2'}.GetEnumerator()) {
        if ($init -notmatch "$($pair.Value)\s+\d+: putstatic[^\n]*Field $($pair.Key)") { throw "Changed $($pair.Key) default" }
    }
    $wind[$loader] = (& $Javap -classpath $jar -p -c -constants net.diebuddies.math.PerlinNoise net.diebuddies.physics.wind.WeatherDomain net.diebuddies.minecraft.weather.WindSoundInstance net.diebuddies.physics.sound.SoundParameters) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect wind field" }
    foreach ($value in 'float 0.3333f','double 0.2412d','double 1080.0d','double 200000.0d','double 4000.0d',
        'float 0.9f','float 0.075f','float 0.05f','float 0.12f','float 0.08f','float 6.0f',
        'Vector2d.distanceSquared','SoundParameters.volumeMultiplier','SoundParameters.pitch','normalizeHorizontalHeading') {
        if (!$wind[$loader].Contains($value)) { throw "Changed $loader wind coefficient $value" }
    }
    $weather = (& $Javap -classpath $jar -p -c net.diebuddies.mixins.MixinClientLevel) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect weather emitter" }
    foreach ($value in 'physicsmod$spawnWeatherParticles','weatherRainParticleAmount','weatherThunderParticleAmount',
        'double 0.13d','double 0.2d','double 0.3d') {
        if (!$weather.Contains($value)) { throw "Changed $loader weather emitter $value" }
    }
    foreach ($field in 'oceanPhysics','oceanParticles') {
        if ($init -notmatch "iconst_1\s+\d+: putstatic[^\n]*Field $field\:Z") { throw "Changed $field default" }
    }
    $entity = (& $Javap -classpath $jar -p -c net.diebuddies.mixins.ocean.MixinEntity) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect $loader MixinEntity" }
    foreach ($value in 'double 0.001d','double 0.077d','double 0.0375d','double 0.0625d','OceanWorld.spawnBoatRipple') {
        if (!$entity.Contains($value)) { throw "Changed $loader ripple behavior $value" }
    }
    $entry = ($entity -split 'private void spawnSplashParticles')[1] -split 'private void' | Select-Object -First 1
    $bounds = ([regex]::Matches($entry,'// double (\S+)') | ForEach-Object { $_.Groups[1].Value }) -join ','
    if ($bounds -ne '0.25d,0.1d,2.0d,10.0d,75.0d,0.1d,2.0d,0.075d,0.5d,0.25d' -or
        [regex]::Matches($entry,'Math.remapClamp').Count -ne 2) { throw "Changed $loader impact curve" }
    $ocean = (& $Javap -classpath $jar -p -c net.diebuddies.physics.ocean.OceanWorld) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect $loader OceanWorld" }
    $burst = ($ocean -split 'public static void createWaterSplash')[1]
    $values = ([regex]::Matches($burst,'// double (\S+)') | ForEach-Object { $_.Groups[1].Value }) -join ','
    if ($values -ne '4.0d,6.283185307179586d,0.4d,0.6d,0.11d,0.14d,0.65d,0.55d,1.25d,0.5d,0.3d,0.4d,0.5d,0.3d,0.2d,0.5d,0.3d,0.2d,0.5d,0.3d' -or
        $burst -notmatch 'iconst_3\s+\d+: irem') { throw "Changed $loader burst model" }
    $waves[$loader] = (& $Javap -classpath $jar -p -c -constants net.diebuddies.physics.ocean.WaveFunction) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Cannot inspect $loader WaveFunction" }
    $bandConstants = ([regex]::Matches($waves[$loader], 'public static final \w+ \w+ = (\S+);') |
        ForEach-Object { $_.Groups[1].Value }) -join ','
    if ($bandConstants -ne '13,15,0.048d,0.035d,0.45d,0.75d,6.0d,0.8d,2.0d,1.18d,1.07d,12.0d' -or
        $waves[$loader] -notmatch 'Vector2d.lengthSquared' -or
        [regex]::Matches($waves[$loader], 'Vector2d.div:').Count -ne 2) { throw "Changed wave equation" }
    foreach ($field in 'oceanBaseSpeed','oceanWaveHeightMultiplier','oceanHorizontalWaveScale') {
        if ($init -notmatch "fconst_1\s+\d+: putstatic[^\n]*Field $field\:F") { throw "Changed $field default" }
    }
    if ($init -notmatch 'iconst_0\s+\d+: putstatic[^\n]*Field oceanRenderer:I') { throw "Changed ocean renderer" }
    if ($init -notmatch 'iconst_1\s+\d+: putstatic[^\n]*Field sprintingPhysicsParticles:Z' -or
        $init -notmatch 'double 96\.0d\s+\d+: putstatic[^\n]*Field blockPhysicsRange:D') { throw "Changed sprint defaults" }
    $sprint[$loader] = (& $Javap -classpath $jar -p -c net.diebuddies.mixins.MixinEntity) -join [Environment]::NewLine
    if ($LASTEXITCODE -or $sprint[$loader] -notmatch 'double 0\.20000000298023224d' -or
        $sprint[$loader] -notmatch 'double 0\.1d' -or $sprint[$loader] -notmatch 'EntityDimensions.width') {
        throw "Changed $loader sprint placement"
    }
    $spawner = (& $Javap -classpath $jar -p -c net.diebuddies.minecraft.ParticleSpawner) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw "Missing $loader particle spawner" }
    $fragment = ($spawner -split 'public static void spawnSprintingPhysicsParticle')[1] -split 'public static void' | Select-Object -First 1
    $launch = ($spawner -split 'private static void lambda\$spawnSprintingPhysicsParticle\$0')[1] -split 'private static void' | Select-Object -First 1
    if ($fragment -notmatch 'float 0\.06f' -or $fragment -notmatch 'float 0\.11f' -or
        $launch -notmatch 'float 3\.0f' -or $launch -notmatch 'float 0\.3f' -or
        $launch -notmatch 'Vector3f.normalize' -or $launch -notmatch 'PxRigidDynamic.setLinearVelocity' -or
        [regex]::Matches($launch,'float 0\.4f').Count -ne 3) { throw "Changed $loader sprint launch" }
    $proxy = (& $Javap -classpath $jar -p -c net.diebuddies.physics.ocean.ProxyOceanLayer) -join [Environment]::NewLine
    if ($LASTEXITCODE -or $proxy -notmatch 'WaveFunction.waveHeight' -or $proxy -notmatch 'WaveFunction.waveNormal' -or
        $proxy -notmatch 'double 0\.8888888888888888d' -or $proxy -notmatch 'warpFunction') {
        throw "Changed $loader water surface model"
    }
    if ($init -notmatch 'bipush\s+32\s+\d+: putstatic[^\n]*Field oceanBlockRange:B' -or
        $init -notmatch 'iconst_0\s+\d+: putstatic[^\n]*Field oceanStickyEntities:Z' -or
        $ocean -notmatch 'int 36000' -or $proxy -notmatch 'bilinearInterpolationTexture') {
        throw "Changed ocean range, sticky default, anchor or mask"
    }
    $layer = (& $Javap -classpath $jar -p -c net.diebuddies.physics.ocean.OceanLayer) -join [Environment]::NewLine
    if ($LASTEXITCODE -or $layer -notmatch 'getMaxDepth' -or $layer -notmatch 'SCALE_COLOR_RANGE' -or
        $layer -notmatch 'float 256.0f' -or [regex]::Matches($layer,'Method blur:').Count -ne 2) {
        throw "Changed $loader ocean clearance sweep"
    }
    $motion = ($entity -split 'private void physicsmod\$updateOceanTransformations')[1] -split 'private void' | Select-Object -First 1
    if ([regex]::Matches($motion,'Math.atan2:').Count -ne 2 -or
        [regex]::Matches($motion,'OceanWorld.calculateYOffset:').Count -ne 4) { throw "Changed boat tilt sampling" }
    foreach ($value in '0.24100000000000002','-0.040999999999999995','0.95','0.6','0.075','-0.11','-0.25','75.0','150.0','0.4','130.0','0.2','3.0') {
        if (!$motion.Contains("double ${value}d")) { throw "Changed $loader boat response $value" }
    }
}
if ($constants.fabric -ne $constants.forge) { throw "Splash constants differ between loaders" }
if ($waves.fabric -cne $waves.forge) { throw "WaveFunction differs between loaders" }
if ($sprint.fabric -cne $sprint.forge) { throw "Sprint mixin differs between loaders" }
if ($wind.fabric -cne $wind.forge) { throw "Wind field differs between loaders" }
"Verified both JAR digests, wake trials, impact curves, defaults, waves, shoreline, boat response, sprint debris, wind, weather, snow and ripples."
