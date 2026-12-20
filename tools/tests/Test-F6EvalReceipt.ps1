#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Artifact,
    [Parameter(Mandatory)][string]$DlssRuntime,
    [ValidateSet('interop','interop-r10','release','skip','native','before-sr','before-sr-typeless','before-sr-auto','before-sr-default','before-sr-preloaded','before-sr-managed','before-sr-managed-default','before-sr-managed-cas','before-sr-managed-off','before-sr-managed-missing','before-sr-managed-bad','before-sr-off','before-sr-other','legacy-shutdown','before-sr-caller-srgb','before-sr-caller-unknown','before-sr-caller-linear','before-sr-caller-pq','before-sr-caller-wrong-view','before-sr-caller-wrong-color','before-sr-caller-wrong-extent','before-sr-caller-closed-scope','before-sr-neo-unknown','before-sr-neo-guide-reject','before-sr-neo-srgb','before-sr-neo-gamma-reject','before-sr-neo-mxao','before-sr-neo-mxao-signature','before-sr-neo-mxao-flip-y','before-sr-neo-mxao-flip-y-reverse-z','before-sr-neo-mxao-native-flip-y','before-sr-neo-mxao-off','before-sr-neo-mxao-gamma-reject','before-sr-neo-mxao-source-values','before-sr-neo-mxao-native-source-values','before-sr-neo-mxao-reload-source-values','before-sr-neo-mxao-transition-source-values')][string[]]$Cases = @('interop','skip','native','before-sr','before-sr-typeless','before-sr-auto','before-sr-default','before-sr-off','before-sr-other'),
    [switch]$IncludeShutdown,
    [string]$OutputDirectory,
    [string]$CorePath = 'D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/HoYoShade/ReShade64.dll',
    [string]$NeoRoot,
    [string]$NeoArtifact,
    [switch]$HostedNeo,
    [switch]$NeoCpuBench,
    [switch]$IsolateManagedConfig,
    [switch]$DllRelativeHoYoShade,
    [switch]$LauncherHoYoShade,
    [string]$ExtractedHoYoShadeBundle,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$testPackagedCas = [bool]$ExtractedHoYoShadeBundle
if ($HostedNeo -or $NeoCpuBench) { $IsolateManagedConfig = $true }
if ($testPackagedCas) {
    if ($Artifact -or $IsolateManagedConfig -or $PSBoundParameters.ContainsKey('Cases')) {
        throw 'The extracted bundle supplies its own DLL, configuration and CAS case'
    }
    $ExtractedHoYoShadeBundle = (Resolve-Path -LiteralPath $ExtractedHoYoShadeBundle).Path
    $Artifact = Join-Path $ExtractedHoYoShadeBundle 'OptiScaler.dll'
    $Cases = @('before-sr-managed-cas')
    $DllRelativeHoYoShade = $true
} elseif ($DllRelativeHoYoShade -and ($IsolateManagedConfig -or @($Cases | Where-Object { $_ -notin 'before-sr-managed','before-sr-managed-default' }).Count)) {
    throw 'DLL-relative fixtures support before-sr-managed and before-sr-managed-default without a config override'
} elseif ($Cases -contains 'before-sr-managed-cas') {
    throw 'The CAS case requires -ExtractedHoYoShadeBundle'
}
if ($LauncherHoYoShade -and ($DllRelativeHoYoShade -or $IsolateManagedConfig -or @($Cases | Where-Object {
    $_ -notin 'before-sr-managed','before-sr-neo-mxao-source-values','before-sr-neo-mxao-native-source-values','before-sr-neo-mxao-transition-source-values'
}).Count)) {
    throw 'Launcher library cases require the managed probe or a Neo MXAO source-values case without any config override'
}
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$Artifact) { $Artifact = Join-Path $root 'build/out/OptiScaler.dll' }
$artifactPath = (Get-Item -LiteralPath $Artifact).FullName
$runtimePath = (Get-Item -LiteralPath $DlssRuntime).FullName
$runRoot = if ($OutputDirectory) { [IO.Path]::GetFullPath($OutputDirectory, $root) }
    else { Join-Path $root ('build/f6-eval-v1-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff')) }
$null = [IO.Directory]::CreateDirectory($runRoot)
$binaryRoot = Join-Path $runRoot 'inputs'
$null = [IO.Directory]::CreateDirectory($binaryRoot)
# Freeze each immutable binary once; every case links within this same volume.
# Separate fixture INIs and outputs remain independent.
$fixtureArtifact = Join-Path $binaryRoot 'OptiScaler.dll'
$fixtureRuntime = Join-Path $binaryRoot 'nvngx_dlss.dll'
Copy-Item -LiteralPath $artifactPath -Destination $fixtureArtifact
Copy-Item -LiteralPath $runtimePath -Destination $fixtureRuntime
$fixtureCore = Join-Path $binaryRoot 'ReShade64.dll'
$exe = Join-Path $runRoot 'F6EvalReceiptHost.exe'
$hostSnapshot = Join-Path $runRoot 'host-source'
$hostInputs = @()
foreach ($relative in @('F6EvalReceiptV1.h','NeoBeforeSrV1.h','tests/F6EvalReceiptHost.cpp',
    'tests/NeoBeforeSrCallerFixture.h','tests/NeoBeforeSrCallerFixture.cpp','tests/F6NeoBeforeSrHost.inl','tests/F6NeoMxaoHost.inl')) {
    $original = Join-Path $root "OptiScaler/inputs/$relative"
    $target = Join-Path $hostSnapshot "OptiScaler/inputs/$relative"
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
    Copy-Item -LiteralPath $original -Destination $target
    $hash = (Get-FileHash -LiteralPath $target).Hash
    if ($hash -ne (Get-FileHash -LiteralPath $original).Hash) { throw "F6 host source changed during freeze: $relative" }
    $hostInputs += [pscustomobject]@{Path="OptiScaler/inputs/$relative"; SHA256=$hash}
}
$hostInputs | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runRoot 'host-source.json') -Encoding utf8
$source = Join-Path $hostSnapshot 'OptiScaler/inputs/tests/F6EvalReceiptHost.cpp'
$sdk = Join-Path $root 'external/nvngx_dlss_sdk'
$compileLog = Join-Path $runRoot 'compile.log'
$realNeo = @($Cases | Where-Object { $_.StartsWith('before-sr-neo-') }).Count -ne 0
if ($HostedNeo -and ($NeoArtifact -or !$realNeo -or $LauncherHoYoShade -or $DllRelativeHoYoShade -or @($Cases | Where-Object { !$_.StartsWith('before-sr-neo-') }).Count)) {
    throw 'Hosted Neo requires only Neo cases, fixture-local configuration and no external bridge DLL'
}
if ($NeoCpuBench -and ($Cases.Count -ne 1 -or $Cases[0] -ne 'before-sr-neo-unknown')) { throw 'CPU bench requires only before-sr-neo-unknown' }
$needsCaller = @($Cases | Where-Object { $_.StartsWith('before-sr-caller-') }).Count -ne 0
$callerDll = Join-Path $binaryRoot 'NeoBeforeSrCallerFixture.dll'
if ($realNeo -or $needsCaller) {
    if (!$NeoRoot) { throw 'Production-query caller cases require -NeoRoot (Neo checkout directory)' }
    if ($IncludeShutdown) { throw 'Caller cases do not exercise vendor Shutdown1' }
    $neoSource = (Get-Item -LiteralPath (Join-Path $NeoRoot 'Dx11FsrBridge')).FullName
    $neoSnapshot = Join-Path $runRoot 'neo-source'
    $manifest = @()
    # Freeze the unmodified producer query and its local header closure before
    # compiling; parallel bridge development cannot change this test's inputs.
    foreach ($file in (Get-ChildItem -LiteralPath $neoSource -Recurse -File | Where-Object {
        $_.Extension -in @('.h','.hpp','.inl') -or $_.FullName -eq (Join-Path $neoSource 'ngx/BeforeSr.cpp')
    })) {
        $relative = [IO.Path]::GetRelativePath($neoSource, $file.FullName)
        $target = Join-Path $neoSnapshot $relative
        $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
        Copy-Item -LiteralPath $file.FullName -Destination $target
        $hash = (Get-FileHash -LiteralPath $target).Hash
        if ($hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) { throw "Neo source changed during freeze: $relative" }
        $manifest += [pscustomobject]@{Path=$relative; SHA256=$hash}
    }
    $manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runRoot 'neo-source.json') -Encoding utf8
    if ($needsCaller) {
        $callerSource = Join-Path $hostSnapshot 'OptiScaler/inputs/tests/NeoBeforeSrCallerFixture.cpp'
        $querySource = Join-Path $neoSnapshot 'ngx/BeforeSr.cpp'
        $command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od /LD /I"{1}" /I"{2}" /Fe:"{3}" /Fo:"{4}/" "{5}" "{6}" /link d3d11.lib' -f $DevCmd,$sdk,$neoSnapshot,$callerDll,$runRoot,$callerSource,$querySource
        & cmd.exe /d /s /c $command *> (Join-Path $runRoot 'compile-caller.log')
        if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath (Join-Path $runRoot 'compile-caller.log'); throw 'Neo production-query caller compilation failed' }
    }
}
$neoCompile = ''
if ($realNeo) {
    if (!$HostedNeo) {
        if (!$NeoArtifact) { throw 'Actual Neo case requires -NeoArtifact' }
        Copy-Item -LiteralPath $NeoArtifact -Destination (Join-Path $binaryRoot 'Dx11FsrBridge.dll')
    }
    $neoCompile = '/DF6_NEO_BEFORE_SR_HOST /I"' + $neoSnapshot + '" /external:I"' + (Join-Path $root 'OptiScaler') + '" /external:W0'
    if ($HostedNeo) { $neoCompile += ' /DF6_HOSTED_NEO_FIXTURE' }
    if ($NeoCpuBench) { $neoCompile += ' /DF6_NEO_CPU_BENCH' }
}
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od {5} /I"{1}" /Fe:"{2}" /Fo:"{3}/" "{4}" /link d3d11.lib d3dcompiler.lib user32.lib dxgi.lib' -f $DevCmd,$sdk,$exe,$runRoot,$source,$neoCompile
& cmd.exe /d /s /c $command *> $compileLog
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $compileLog; throw 'F6 V1 host compilation failed' }
$mxaoInputs = $null
if (@($Cases | Where-Object { $_.StartsWith('before-sr-neo-mxao') }).Count) {
    $sourceEffects = Join-Path (Split-Path $CorePath -Parent) 'reshade-shaders/Shaders/iMMERSE'
    $fixtureEffects = Join-Path $binaryRoot 'mxao'
    $null = [IO.Directory]::CreateDirectory($fixtureEffects)
    foreach ($asset in @('MartysMods_LAUNCHPAD.fx','MartysMods_MXAO.fx','MartysMods')) {
        Copy-Item -LiteralPath (Join-Path $sourceEffects $asset) -Destination $fixtureEffects -Recurse
    }
    $sourceTextures = Join-Path (Split-Path $CorePath -Parent) 'reshade-shaders/Textures/iMMERSE'
    foreach ($asset in @('iMMERSE_bluenoise_opt.png','iMMERSE_bluenoise_temporal.png')) {
        Copy-Item -LiteralPath (Join-Path $sourceTextures $asset) -Destination $fixtureEffects
    }
    $mxaoInputs = @(Get-ChildItem -LiteralPath $fixtureEffects -Recurse -File | ForEach-Object {
        [pscustomobject]@{ Path=[IO.Path]::GetRelativePath($fixtureEffects,$_.FullName); SHA256=(Get-FileHash -LiteralPath $_.FullName).Hash }
    })
    $mxaoInputs | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runRoot 'mxao-shaders.json') -Encoding utf8
}
$rows = @()
function Get-FixtureSelection([string]$Directory, [string]$ConfigName, [string]$PresetName)
{
    # Compare authored values, allowing the core to add defaults and normalize
    # path spelling. Byte hashes would mistake these changes for lost settings.
    $values = @{}
    foreach ($name in @($ConfigName,$PresetName)) {
        $section = ''
        foreach ($line in [IO.File]::ReadAllLines((Join-Path $Directory $name))) {
            if ($line -match '^\s*\[([^]]+)\]\s*$') { $section = $Matches[1]; continue }
            if ($line -match '^\s*([^;=]+?)\s*=(.*)$') {
                $values["${name}/${section}/$($Matches[1].Trim())"] = $Matches[2].Trim()
            }
        }
    }
    [ordered]@{
        EffectSearchPaths = if ($values["$ConfigName/GENERAL/EffectSearchPaths"]) {
            [IO.Path]::GetFullPath($values["$ConfigName/GENERAL/EffectSearchPaths"], $Directory)
        }
        PresetPath = [IO.Path]::GetFullPath($values["$ConfigName/GENERAL/PresetPath"], $Directory)
        TutorialProgress = $values["$ConfigName/OVERLAY/TutorialProgress"]
        PreprocessorDefinitions = [string]$values["$ConfigName/GENERAL/PreprocessorDefinitions"]
        PresetDefinitions = [string]$values["$PresetName//PreprocessorDefinitions"]
        Techniques = $values["$PresetName//Techniques"]
        TechniqueSorting = $values["$PresetName//TechniqueSorting"]
    } | ConvertTo-Json -Compress
}
foreach ($case in $Cases)
{
    $path = Join-Path $runRoot $case
    $null = [IO.Directory]::CreateDirectory($path)
    $launcherRoot = Join-Path $path 'Launcher library'
    $moduleDir = if ($LauncherHoYoShade) { Join-Path $launcherRoot 'cache/games/hk4e_cn/OptiRuntime/fixture/OptiScaler' }
        elseif ($DllRelativeHoYoShade) { Join-Path $path 'moved, F6' } else { $path }
    $bundleDir = if ($LauncherHoYoShade) { Join-Path $launcherRoot 'HoYoShade' } else { Join-Path $moduleDir 'HoYoShade' }
    $null = [IO.Directory]::CreateDirectory($moduleDir)
    $modulePath = Join-Path $moduleDir 'OptiScaler.dll'
    $null = New-Item -ItemType HardLink -Path $modulePath -Target $fixtureArtifact
    $null = New-Item -ItemType HardLink -Path (Join-Path $path 'nvngx_dlss.dll') -Target $fixtureRuntime
    $callerFixture = $case.StartsWith('before-sr-caller-')
    $neoFixture = $case.StartsWith('before-sr-neo-')
    $mxaoFixture = $case.StartsWith('before-sr-neo-mxao')
    $nativeMxao = $case.StartsWith('before-sr-neo-mxao-native-')
    $reloadMxao = $case -eq 'before-sr-neo-mxao-reload-source-values'
    $transitionMxao = $case -eq 'before-sr-neo-mxao-transition-source-values'
    $sourceValues = $mxaoFixture -and $case.EndsWith('-source-values')
    $managedFixture = $neoFixture -or $callerFixture -or $case.StartsWith('before-sr-managed')
    $configName = if ($managedFixture -and $IsolateManagedConfig) { 'BeforeSr.ini' } else { 'ReShade.ini' }
    $configRoot = if ($DllRelativeHoYoShade) { $bundleDir } else { $path }
    $configPath = Join-Path $configRoot $configName
    $presetName = if ($testPackagedCas) { 'Presets/BeforeSR-Default.ini' } else { 'preset.ini' }
    $mxaoTransform = switch ($case) {
        { $_ -in @('before-sr-neo-mxao-flip-y','before-sr-neo-mxao-native-flip-y') } { 2 }
        'before-sr-neo-mxao-flip-y-reverse-z' { 3 }
        default { 0 }
    }
    $mxaoExpected = $sourceValues -or $mxaoTransform -ne 0 -or $case -in @('before-sr-neo-mxao','before-sr-neo-mxao-signature')
    $expectsAdmission = $testPackagedCas -or ($mxaoExpected -and !$nativeMxao -and !$sourceValues) -or $case -in @('before-sr-typeless','before-sr-auto','before-sr-default','before-sr-preloaded','before-sr-managed','before-sr-managed-default','before-sr-caller-srgb','before-sr-neo-srgb','before-sr-neo-mxao-off')
    if ($testPackagedCas) {
        Copy-Item -LiteralPath (Join-Path $ExtractedHoYoShadeBundle 'HoYoShade') -Destination $moduleDir -Recurse
        $defaultPreset = Join-Path $bundleDir $presetName
        if ([IO.File]::ReadAllText($defaultPreset).Trim() -ne 'Techniques=') { throw 'Expected a disabled package preset' }
        [IO.File]::WriteAllText($defaultPreset, "Techniques=ContrastAdaptiveSharpen@CAS.fx`n")
    } elseif ($expectsAdmission -or $managedFixture) {
        $coreHash = (Get-FileHash -LiteralPath $CorePath -Algorithm SHA256).Hash
        if ($coreHash -notin '3C981B4E0F85441AC3A3E91F8FBEC9CC0526DFC6E4F6AA83FFAE121E14BDA8D3','0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7') {
            throw 'Typeless receipt host requires the pinned ReShade core'
        }
        $null = [IO.Directory]::CreateDirectory($bundleDir)
        if ($case -eq 'before-sr-managed-bad') {
            [IO.File]::WriteAllText((Join-Path $path 'HoYoShade/ReShade64.dll'), 'wrong core identity fixture')
        } elseif ($case -ne 'before-sr-managed-missing') {
            if (!(Test-Path -LiteralPath $fixtureCore)) { Copy-Item -LiteralPath $CorePath -Destination $fixtureCore }
            $null = New-Item -ItemType HardLink -Path (Join-Path $bundleDir 'ReShade64.dll') -Target $fixtureCore
        }
        if ($managedFixture) {
            if ($mxaoFixture) {
                $order = 'MartysMods_Launchpad@MartysMods_LAUNCHPAD.fx,MartysMods_MXAO@MartysMods_MXAO.fx'
                $techniques = if ($case -eq 'before-sr-neo-mxao-off') { '' } else { $order }
                $effectsRoot = $fixtureEffects
                $reversed = [int]($mxaoTransform -ne 3)
                $flipped = [int]($mxaoTransform -ne 0)
                $definitions = "PreprocessorDefinitions=RESHADE_DEPTH_INPUT_IS_REVERSED=$reversed,RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN=$flipped`n"
                $preset = "Techniques=$techniques`nTechniqueSorting=$order`nPreprocessorDefinitions=MXAO_USE_LAUNCHPAD_NORMALS=1`n[MartysMods_LAUNCHPAD.fx]`nNORMALS_MODE=1`nHOYO_NORMAL_RADIUS=1.19`n[MartysMods_MXAO.fx]`nHOYO_NORMAL_BLEND=1`n"
                if ($LauncherHoYoShade) {
                    # Match a launcher-generated game INI with neither search paths nor depth defines.
                    $definitions = ''
                    $shaderDir = Join-Path $bundleDir 'reshade-shaders/Shaders/iMMERSE'
                    $textureDir = Join-Path $bundleDir 'reshade-shaders/Textures/iMMERSE'
                    $null = [IO.Directory]::CreateDirectory($shaderDir)
                    $null = [IO.Directory]::CreateDirectory($textureDir)
                    foreach ($asset in Get-ChildItem -LiteralPath $fixtureEffects) {
                        $destination = if ($asset.Extension -eq '.png') { $textureDir } else { $shaderDir }
                        Copy-Item -LiteralPath $asset.FullName -Destination $destination -Recurse
                    }
                }
            } elseif ($DllRelativeHoYoShade -or $LauncherHoYoShade) {
                $effectsRoot = Join-Path $bundleDir 'reshade-shaders/Shaders/probe'
                $textureRoot = Join-Path $bundleDir 'reshade-shaders/Textures/probe'
                $null = [IO.Directory]::CreateDirectory($effectsRoot)
                $null = [IO.Directory]::CreateDirectory($textureRoot)
                Copy-Item -LiteralPath (Join-Path $root 'OptiScaler/integration/tests/before-sr/Probe.fx') -Destination $effectsRoot
                # 1x1 uncompressed RGB BMP, red = 32. The GPU pixel check needs this file.
                [IO.File]::WriteAllBytes((Join-Path $textureRoot 'bundle-probe.bmp'), [Convert]::FromHexString(
                    '424D3A00000000000000360000002800000001000000010000000100180000000000040000000000000000000000000000000000000000002000'))
                $effectsRoot = 'reshade-shaders/Shaders/**'
                $definitions = "PreprocessorDefinitions=F6_DLL_RELATIVE_PROBE=1`n"
                $preset = "Techniques=Probe@Probe.fx`nTechniqueSorting=Probe@Probe.fx`n"
            } else {
                Copy-Item -LiteralPath (Join-Path $root 'OptiScaler/integration/tests/before-sr/Probe.fx') -Destination $path
                $effectsRoot = $path
                $definitions = ''
                $preset = "Techniques=Probe@Probe.fx`nTechniqueSorting=Probe@Probe.fx`n"
            }
            [IO.File]::WriteAllText((Join-Path $configRoot $presetName), $preset)
            $colorPolicy = if ($sourceValues) { "[F6_BEFORE_SR]`nUnknownTransfer=SourceValues`n" } else { '' }
            $effectSearch = $effectsRoot
            if ($reloadMxao) {
                Copy-Item -LiteralPath (Join-Path $root 'OptiScaler/integration/tests/before-sr/ReloadProbe.fx') `
                    -Destination (Join-Path $path 'ReloadProbe.fx.disabled')
                $effectSearch += ",$path"
            }
            $textureSearch = if ($DllRelativeHoYoShade) { 'reshade-shaders/Textures/**' } else { $effectsRoot }
            $seedPath = if ($DllRelativeHoYoShade) { 'preset.ini' } else { "$path/preset.ini" }
            $searchConfig = if (!$LauncherHoYoShade) { "EffectSearchPaths=$effectSearch`nTextureSearchPaths=$textureSearch`n" }
            [IO.File]::WriteAllText($configPath, "[GENERAL]`n$definitions${searchConfig}PresetPath=$seedPath`n[OVERLAY]`nTutorialProgress=4`n$colorPolicy")
            if ($IsolateManagedConfig) {
                [IO.File]::WriteAllText((Join-Path $path 'ReShade.ini'), "[OVERLAY]`nTutorialProgress=4`n")
            }
        }
    }
    $backend = if ($case -eq 'native' -or $nativeMxao) { 'dlss' } else { 'dlss_12' }
    $skip = if ($case -eq 'skip') { '2' } else { 'auto' }
    $enabledLine = switch ($case) {
        { $_.StartsWith('before-sr-caller-') -or $_.StartsWith('before-sr-neo-') } { 'Enabled=true' }
        'before-sr-managed-cas' { 'Enabled=true' }
        { $_ -in @('before-sr-default','before-sr-managed-default') } { '' } # Absent key, not an explicit false.
        'before-sr-auto' { 'Enabled=auto' }
        { $_ -in @('before-sr','before-sr-typeless','before-sr-preloaded','before-sr-other','before-sr-managed','before-sr-managed-missing','before-sr-managed-bad') } { 'Enabled=true' }
        default { 'Enabled=false' }
    }
    $stage = if ($case -eq 'before-sr-other') { 2 } else { 1 }
    $benchObservation = if ($NeoCpuBench) { 'NativeDepthFinder=true' } else { '' }
    # Only this disposable host's settings. No installed profile is read or
    # changed; all feature DLL lookup paths remain within this fixture.
    $sharpening = if ($case -eq 'interop-r10') {
        @"
[InitFlags]
AutoExposure=true
[Sharpness]
Shader=da
OverrideSharpness=true
Sharpness=0.35
[CAS]
Enabled=true
MotionSharpnessEnabled=true
[Dx11withDx12]
OutputCopyTrace=true
"@
    } else { "[CAS]`nEnabled=false" }
    $ini = @"
[Upscalers]
Dx11Upscaler=$backend
[FrameGen]
Enabled=false
[DlssNr]
Enabled=false
$benchObservation
[HoYoShade]
$enabledLine
Stage=$stage
$sharpening
[OutputScaling]
Enabled=false
[Plugins]
Path=$path/plugins
LoadAsiPlugins=false
[Libraries]
OptiDllPath=$path
NvngxDlssPath=$path
[Hotfix]
SkipFirstFrames=$skip
[Log]
LogToFile=true
LogToConsole=false
LogToNGX=true
LogLevel=1
LogAsync=false
LogFileName=$path/OptiScaler.log
"@
    [IO.File]::WriteAllText((Join-Path $moduleDir 'OptiScaler.ini'), $ini, [Text.UTF8Encoding]::new($false))
    $hostArguments = @('"' + $modulePath + '"', $case)
    if ($callerFixture) {
        $null = New-Item -ItemType HardLink -Path (Join-Path $path 'NeoBeforeSrCallerFixture.dll') -Target $callerDll
        $hostArguments += 'NeoBeforeSrCallerFixture.dll'
    }
    if ($neoFixture -and !$HostedNeo) {
        $null = New-Item -ItemType HardLink -Path (Join-Path $path 'Dx11FsrBridge.dll') -Target (Join-Path $binaryRoot 'Dx11FsrBridge.dll')
    }
    if ($IncludeShutdown) { $hostArguments += 'shutdown' }
    $selectionBefore = if ($managedFixture) { Get-FixtureSelection $configRoot $configName $presetName } else { $null }
    $caseExe = $exe
    if ($managedFixture) {
        $caseExe = if ($HostedNeo -or $NeoCpuBench) { Join-Path $path 'YuanShen.exe' }
            elseif ($DllRelativeHoYoShade -or $LauncherHoYoShade) { Join-Path $path ('F6PortableFixture-' + [Guid]::NewGuid().ToString('N') + '.exe') }
            else { Join-Path $path 'F6EvalReceiptHost.exe' }
        Copy-Item -LiteralPath $exe -Destination $caseExe
    }
    $savedOverride = $env:F6_BEFORE_SR_CONFIG
    try {
        $env:F6_BEFORE_SR_CONFIG = if ($managedFixture -and $IsolateManagedConfig) { $configPath } else { $null }
        $process = Start-Process -FilePath $caseExe -ArgumentList $hostArguments -WorkingDirectory $path `
            -RedirectStandardOutput (Join-Path $path 'stdout.log') -RedirectStandardError (Join-Path $path 'stderr.log') `
            -WindowStyle Hidden -PassThru
    } finally {
        $env:F6_BEFORE_SR_CONFIG = $savedOverride
    }
    $null = $process.Handle
    $complete = $process.WaitForExit(60000)
    if (!$complete) { $process.Kill(); $process.WaitForExit() }
    $stdout = [IO.File]::ReadAllText((Join-Path $path 'stdout.log'))
    $passed = $complete -and $process.ExitCode -eq 0 -and $stdout.Contains('PASS actual F6 V1 ABI')
    if ($case -eq 'interop-r10') {
        $log = Join-Path $path 'OptiScaler.log'
        $passed = $passed -and (Select-String -LiteralPath $log -Pattern 'RCAS_Dx12::Dispatch .*Start!' -Quiet) -and
            (Select-String -LiteralPath $log -SimpleMatch 'Sharpness.Shader: da' -Quiet) -and
            (Select-String -LiteralPath $log -SimpleMatch 'input=23 srv=24 output=23 uav=24 extent=3840x2160' -Quiet)
    }
    $admission = @()
    if ($expectsAdmission) {
        # SR pixels alone do not prove that BeforeSR admitted this input. The
        # isolated host has no natural ReShade donor; verify the production
        # admission separately without claiming that effects executed.
        $logPath = Join-Path $path 'OptiScaler.log'
        if (Test-Path -LiteralPath $logPath) {
            $admission = @(Get-Content -LiteralPath $logPath | Where-Object {
                $_ -match 'HoYoShade BeforeSR input .*source_format=27 .*input_query=current-input input_view=28 .*producer_storage=27 .*producer_color=producer-sdr .*sdr=true '
            })
        }
        $passed = $passed -and $(if ($managedFixture) { $admission.Count -ge 6 } else { $admission.Count -eq 6 })
    }
    $effects = @()
    $nativeWarmup = $null
    if ($testPackagedCas -or $case -eq 'before-sr-neo-srgb' -or $mxaoExpected) {
        $submissionPattern = if ($nativeMxao) {
            $domain = if ($sourceValues) { 'source_values=true ' } else { '' }
            'HoYoShade BeforeSR native executed ' + $domain + ".*techniques=2 .*depth_bound=true depth_transform=$mxaoTransform"
        } elseif ($mxaoExpected) {
            $depthTransformEvidence = if ($mxaoTransform) { "depth_transform=$mxaoTransform " } else { '' }
            'HoYoShade stage owned render submitted stage=before-sr .*techniques=2 .*effects_executed=true depth_bound=true ' + $depthTransformEvidence
        } else { 'HoYoShade stage owned render submitted .*techniques=1 .*effects_executed=true' }
        $logPath = Join-Path $path 'OptiScaler.log'
        $submissions = @(Select-String -LiteralPath $logPath -Pattern $submissionPattern)
        $effects = @($submissions | ForEach-Object Line)
        # Production execution logs are sampled; all six filtered outputs are
        # independently checked by the host, so one real submission proves the path.
        $passed = $passed -and $effects.Count -ge 1
        if ($nativeMxao) {
            $nativeWarmup = Select-String -LiteralPath $logPath `
                -Pattern 'HoYoShade BeforeSR native warmup submitted stream=\d+ frame=\d+ techniques=2\s*$' |
                Select-Object -First 1
            $passed = $passed -and $null -ne $nativeWarmup -and $nativeWarmup.LineNumber -lt $submissions[0].LineNumber
        }
    } elseif ($case -eq 'before-sr-neo-mxao-off') {
        $passed = $passed -and !(Select-String -LiteralPath (Join-Path $path 'OptiScaler.log') `
            -Pattern 'HoYoShade stage owned render submitted .*effects_executed=true' -Quiet)
    }
    $sourceValuesOutput = @()
    if ($sourceValues -and !$nativeMxao) {
        $logPath = Join-Path $path 'OptiScaler.log'
        $admitted = Select-String -LiteralPath $logPath -Pattern 'input_query=current-input .*input_transfer=0 .*producer_color=source-values .*sdr=false ' -Quiet
        $sourceValuesOutput = @(Select-String -LiteralPath $logPath -Pattern 'BeforeSR DLSS output delivered .*techniques=2 depth_bound=true' | ForEach-Object Line)
        $passed = $passed -and $admitted -and $sourceValuesOutput.Count -ge 1
    }
    $reloadEvidence = $null
    if ($reloadMxao) {
        $log = [IO.File]::ReadAllText((Join-Path $path 'OptiScaler.log'))
        $receipts = [regex]::Matches($log, 'F6 evaluate receipt v1 request=(\d+) handle=(\S+) .*?provider_frame=(\d+) status=(\d+) result=(\w+)')
        $continuous = $receipts.Count -ge 7
        for ($i = 0; $i -lt $receipts.Count; ++$i) {
            $r = $receipts[$i].Groups
            $continuous = $continuous -and [int]$r[1].Value -eq ($i + 1) -and
                $r[2].Value -eq $receipts[0].Groups[2].Value -and [int]$r[3].Value -eq ($i + 1) -and
                $r[4].Value -eq '2' -and $r[5].Value -eq '1'
        }
        $restored = [regex]::Match($log, '(?m)HoYoShade BeforeSR selection changed during render; source color restored frame=\d+ fence_value=\d+')
        $reloadEvidence = [pscustomobject]@{ Receipts=$receipts.Count; Continuous=$continuous; Restored=$restored.Value }
        $passed = $passed -and $continuous -and $restored.Success -and
            $stdout.Contains('neo reload: expired=1 resumed_depth_scored=3')
    }
    $rejection = @()
    if (($neoFixture -or $callerFixture) -and !$expectsAdmission -and !$nativeMxao -and !$sourceValues) {
        $logPath = Join-Path $path 'OptiScaler.log'
        if (Test-Path -LiteralPath $logPath) {
            $reason = switch ($case) {
                { $_ -in @('before-sr-caller-linear','before-sr-caller-pq') } { 'current-input .*producer_color=producer-transfer-unsupported' }
                { $_ -in @('before-sr-caller-wrong-color','before-sr-caller-closed-scope') } { 'no-current-match .*producer_color=legacy-input' }
                'before-sr-caller-wrong-extent' { 'invalid-description .*producer_color=invalid-producer-description' }
                default { 'current-input .*producer_color=producer-transfer-unknown' }
            }
            $rejection = @(Select-String -LiteralPath $logPath -Pattern ('HoYoShade BeforeSR input .*input_query=' + $reason + ' .*sdr=false ') | ForEach-Object Line)
            $executed = Select-String -LiteralPath $logPath -Pattern 'HoYoShade stage owned render submitted .*effects_executed=true' -Quiet
            $expectedReports = if ($NeoCpuBench) { 8 } else { 6 }
            $passed = $passed -and $rejection.Count -eq $expectedReports -and !$executed
        } else { $passed = $false }
    }
    $transitionEvidence = $null
    $acceptedBench = @()
    if ($NeoCpuBench) {
        $receipts = @(Select-String -LiteralPath (Join-Path $path 'OptiScaler.log') -Pattern 'F6 evaluate receipt v1 request=(\d+) handle=(\S+) .*provider_frame=(\d+) status=2 result=1\s*$' |
            ForEach-Object { $_.Matches[0] })
        $passed = $passed -and $receipts.Count -eq 46
        for ($index = 6; $index -lt $receipts.Count; ++$index) {
            $groups = $receipts[$index].Groups
            $passed = $passed -and [int]$groups[1].Value -eq ($index+1) -and $groups[2].Value -eq $receipts[5].Groups[2].Value -and [int]$groups[3].Value -eq ($index-3)
        }
        $acceptedBench = @([regex]::Matches($stdout, '(?m)^neo accepted: round=(\d+) cpu_us=([\d.]+) dx11_queue_us=([\d.]+) pixel=\w+ current=1\r?$') | ForEach-Object {
            [pscustomobject]@{ Round=[int]$_.Groups[1].Value; CpuUs=[double]$_.Groups[2].Value; Dx11QueueUs=[double]$_.Groups[3].Value }
        })
        $passed = $passed -and $acceptedBench.Count -eq 32
    }
    if ($transitionMxao) {
        $log = [IO.File]::ReadAllText((Join-Path $path 'OptiScaler.log'))
        $ownedGenerations = @([regex]::Matches($log, 'HoYoShade runtime observed generation=(\d+)') |
            ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
        $receipts = [regex]::Matches($log, 'F6 evaluate receipt v1 request=(\d+) .*?status=(\d+) result=(\w+)')
        $continuous = $receipts.Count -ge 6
        for ($i = 0; $i -lt $receipts.Count; ++$i) {
            $r = $receipts[$i].Groups
            $continuous = $continuous -and [int]$r[1].Value -eq ($i + 1) -and $r[2].Value -eq '2' -and $r[3].Value -eq '1'
        }
        # The host scores moving AO pixels in both scenes; delivery log lines are sampled.
        $transitionEvidence = [pscustomobject]@{ OwnedGenerations=$ownedGenerations; Receipts=$receipts.Count; Continuous=$continuous }
        $passed = $passed -and $ownedGenerations.Count -ge 2 -and $continuous
    }
    $configCount = $null
    $selectionPreserved = $null
    if ($managedFixture) {
        $configs = @(Get-ChildItem -LiteralPath $path -Filter 'ReShade*.ini' -File -Recurse)
        $configCount = $configs.Count
        $selectionPreserved = $selectionBefore -eq (Get-FixtureSelection $configRoot $configName $presetName)
        $expectedIni = Join-Path $configRoot 'ReShade.ini'
        $passed = $passed -and $configCount -eq 1 -and $configs[0].FullName -eq $expectedIni -and $selectionPreserved
        if ($DllRelativeHoYoShade) {
            $passed = $passed -and (Select-String -LiteralPath (Join-Path $path 'OptiScaler.log') `
                -SimpleMatch 'unknown_transfer=reject asset_layout=dll-relative' -Quiet)
        }
        if ($IsolateManagedConfig -and $case -notin @('before-sr-managed-missing','before-sr-managed-bad','before-sr-managed-off')) {
            $passed = $passed -and (Select-String -LiteralPath (Join-Path $path 'OptiScaler.log') `
                -SimpleMatch "main_ini=$configPath ownership=f6" -Quiet)
        }
        if ($case -in @('before-sr-managed-missing','before-sr-managed-bad')) {
            $passed = $passed -and (Select-String -LiteralPath (Join-Path $path 'OptiScaler.log') `
                -SimpleMatch 'result=core-disk-identity-rejected accepted=false' -Quiet)
        }
    }
    $rows += [pscustomobject]@{
        Case=$case; Path=$path; PID=$process.Id; Exit=$process.ExitCode; Timeout=(!$complete); Pass=$passed
        TypelessSdrAdmissions=$admission.Count
        MainIniCount=$configCount; AuthoredSelectionPreserved=$selectionPreserved
        AdmissionEvidence=$admission
        EffectsExecuted=$effects.Count; EffectsEvidence=$effects
        SourceValuesDlssOutput=$sourceValuesOutput
        ReloadEvidence=$reloadEvidence
        TransitionEvidence=$transitionEvidence
        NativeWarmupEvidence=$(if ($null -ne $nativeWarmup) { $nativeWarmup.Line })
        VendorShutdownExercised=([bool]$IncludeShutdown -or $case -eq 'legacy-shutdown')
        ArtifactSHA256=(Get-FileHash -LiteralPath $modulePath).Hash
        CallerSHA256=$(if ($callerFixture) { (Get-FileHash -LiteralPath $callerDll).Hash } else { $null })
        HostedNeo=[bool]$HostedNeo
        NeoCpuBench=[bool]$NeoCpuBench
        AcceptedBench=$acceptedBench
        NeoSHA256=$(if ($neoFixture -and !$HostedNeo) { (Get-FileHash -LiteralPath (Join-Path $path 'Dx11FsrBridge.dll')).Hash } else { $null })
        RejectionEvidence=$rejection
        RuntimeSHA256=(Get-FileHash -LiteralPath (Join-Path $path 'nvngx_dlss.dll')).Hash
        IniSHA256=(Get-FileHash -LiteralPath (Join-Path $moduleDir 'OptiScaler.ini')).Hash
        Evidence=@($stdout -split '\r?\n' | Where-Object { $_ -match '^(receipt |target |before_sr |neo |PASS |FAIL:)' })
    }
    $process.Dispose()
    $rows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $runRoot 'result.json') -Encoding utf8
    $rows[-1] | Select-Object Case,PID,Exit,Timeout,Pass
}
Write-Output "Receipt: $runRoot/result.json"
if (@($rows | Where-Object { !$_.Pass }).Count) { exit 1 }
