#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$CorePath = 'D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/HoYoShade/ReShade64.dll',
    [string]$OutputDirectory = 'build/genshin-reshade-20261114/real-core-test',
    [ValidateSet('color','depth','launchpad','external-batch','single-external-depth','single-external-mxao','single-external-preview','single-color','single-depth','single-direct-depth','single-mxao','single-mxao-unassisted','single-mxao-depth','single-editor','single-selection','single-backlog','selection-cache','nr-color','nr-depth','nr-launchpad','nr-uncertain')][string]$Mode = 'color',
    [switch]$TypelessInput,
    [switch]$ReversedDepth,
    [switch]$Hardware,
    [ValidateSet(0, 2, 3)][int]$ZenlessRingSlots = 0,
    [string]$RingPreset,
    [switch]$FullRingLibrary,
    [string]$EditorConfig,
    [string]$EditorPreset,
    [string]$AssetRoot = (Split-Path $CorePath -Parent)
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($ZenlessRingSlots -and ($Mode -notin @('single-external-preview','single-external-mxao') -or $TypelessInput -or $ReversedDepth)) {
    throw 'Zenless ring coverage requires external preview or MXAO with the default typed input'
}
if ($RingPreset -and (!$ZenlessRingSlots -or $Mode -ne 'single-external-mxao')) { throw 'A ring preset requires a real MXAO ring test' }
if ($FullRingLibrary -and (!$ZenlessRingSlots -or $Mode -ne 'single-external-mxao')) { throw 'A full library requires a real MXAO ring test' }
if ($Mode -eq 'external-batch') {
    if ($TypelessInput -or $ReversedDepth -or $Hardware -or $EditorConfig -or $EditorPreset) {
        throw 'External-batch mode uses an independent WARP fixture without input or editor overrides'
    }
    $batchArgs = @{}
    if ($PSBoundParameters.ContainsKey('OutputDirectory')) { $batchArgs.OutputDirectory = $OutputDirectory }
    & (Join-Path $PSScriptRoot 'run-external-batch.ps1') @batchArgs
    return
}
if ($TypelessInput -and $Mode.StartsWith('nr-')) { throw 'Typeless input contract is BeforeSR only' }
if ($Hardware -and ($Mode -notin @('single-direct-depth','single-mxao-depth') -or $TypelessInput -or $ReversedDepth)) {
    throw 'Hardware is supported only by the fixed-input depth probes'
}
if ([bool]$EditorConfig -ne [bool]$EditorPreset -or ($EditorConfig -and $Mode -ne 'single-editor')) {
    throw 'Pass both EditorConfig and EditorPreset for a single-editor profile replay'
}
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../../..'))
$output = [IO.Path]::GetFullPath($OutputDirectory, $root)
$buildPrefix = (Join-Path $root 'build') + [IO.Path]::DirectorySeparatorChar
if (!$output.StartsWith($buildPrefix, [StringComparison]::OrdinalIgnoreCase)) { throw 'Use an output subdirectory under build' }
$core = (Get-Item -LiteralPath $CorePath).FullName
if ($output -ieq (Split-Path $core -Parent)) { throw 'The fixture directory must not be the pinned core directory' }
$expected = '3C981B4E0F85441AC3A3E91F8FBEC9CC0526DFC6E4F6AA83FFAE121E14BDA8D3', '0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7'
if ((Get-FileHash -LiteralPath $core -Algorithm SHA256).Hash -notin $expected) { throw 'Pinned core identity differs' }
$null = [IO.Directory]::CreateDirectory($output)
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Probe.fx') -Destination (Join-Path $output 'Probe.fx') -Force
$preset = "Techniques=Probe@Probe.fx`nTechniqueSorting=Probe@Probe.fx`n"
if ($Mode -in @('selection-cache','single-selection')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'CacheProbe.fx') -Destination (Join-Path $output 'CacheProbe.fx') -Force
    $preset = "Techniques=Add@CacheProbe.fx,Scale@CacheProbe.fx`nTechniqueSorting=Add@CacheProbe.fx,Scale@CacheProbe.fx`n"
}
if ($Mode -in @('depth','nr-depth','single-depth','single-external-depth')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'DepthProbe.fx') -Destination (Join-Path $output 'DepthProbe.fx') -Force
    $preset = "Techniques=DepthProbe@DepthProbe.fx`nTechniqueSorting=DepthProbe@DepthProbe.fx`n"
}
if ($Mode -eq 'single-direct-depth') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'DirectDepthProbe.fx') -Destination (Join-Path $output 'DirectDepthProbe.fx') -Force
    $preset = "Techniques=DirectDepthProbe@DirectDepthProbe.fx`nTechniqueSorting=DirectDepthProbe@DirectDepthProbe.fx`n"
}
if ($Mode -eq 'single-external-preview') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'PreviewProbe.fx') -Destination (Join-Path $output 'MartysMods_MXAO.fx') -Force
    $preset = "Techniques=PreviewProbe@MartysMods_MXAO.fx`nTechniqueSorting=PreviewProbe@MartysMods_MXAO.fx`n[MartysMods_MXAO.fx]`nMXAO_DEBUG_VIEW_ENABLE=1`n"
}
$effects = $output
$textures = $output
if ($Mode -in @('launchpad','nr-launchpad','single-mxao','single-mxao-unassisted','single-mxao-depth','single-editor','single-external-mxao')) {
    $shaderRoot = Join-Path $AssetRoot 'reshade-shaders/Shaders/iMMERSE'
    $effects = Join-Path $output 'shaders'
    $null = [IO.Directory]::CreateDirectory($effects)
    foreach ($file in @('MartysMods_LAUNCHPAD.fx','MartysMods_MXAO.fx')) {
        Copy-Item -LiteralPath (Join-Path $shaderRoot $file) -Destination (Join-Path $effects $file) -Force
    }
    Copy-Item -LiteralPath (Join-Path $shaderRoot 'MartysMods') -Destination $effects -Recurse -Force
    $textures = Join-Path $AssetRoot 'reshade-shaders/Textures/**'
    $preset = "Techniques=MartysMods_Launchpad@MartysMods_LAUNCHPAD.fx,MartysMods_MXAO@MartysMods_MXAO.fx`nTechniqueSorting=MartysMods_Launchpad@MartysMods_LAUNCHPAD.fx,MartysMods_MXAO@MartysMods_MXAO.fx`nPreprocessorDefinitions=MXAO_USE_LAUNCHPAD_NORMALS=1`n[MartysMods_LAUNCHPAD.fx]`nNORMALS_MODE=1`nHOYO_NORMAL_RADIUS=1.19`n[MartysMods_MXAO.fx]`nHOYO_NORMAL_BLEND=1`n"
    if ($Mode -in @('single-mxao-unassisted','single-mxao-depth')) {
        $preset = "Techniques=MartysMods_MXAO@MartysMods_MXAO.fx`nTechniqueSorting=MartysMods_MXAO@MartysMods_MXAO.fx`nPreprocessorDefinitions=MXAO_USE_LAUNCHPAD_NORMALS=0`n"
    }
    if ($ZenlessRingSlots) { $preset += "SHADING_RATE=0`nMXAO_DEBUG_VIEW_ENABLE=0`n" }
    if ($RingPreset) { $preset = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $RingPreset).Path) }
}
if ($Mode -eq 'single-editor') {
    $preset = if ($EditorPreset) { [IO.File]::ReadAllText((Resolve-Path -LiteralPath $EditorPreset).Path) } else { "Techniques=`n" }
    Remove-Item -LiteralPath (Join-Path $output 'editor-state/filters/editor-saved.ini') -ErrorAction SilentlyContinue
}
[IO.File]::WriteAllText((Join-Path $output 'preset.ini'), $preset)
$config = @"
[GENERAL]
EffectSearchPaths=$effects
TextureSearchPaths=$textures
PresetPath=$output/preset.ini
PerformanceMode=0
SkipLoadingDisabledEffects=0
[OVERLAY]
TutorialProgress=4
"@
if ($Mode.StartsWith('single-')) {
    $reverse = if ($ReversedDepth -or $Mode -in @('single-direct-depth','single-mxao-depth')) { 1 } else { 0 }
    $flip = if ($Mode -eq 'single-mxao-depth') { 1 } else { 0 }
    $defines = "RESHADE_DEPTH_INPUT_IS_REVERSED=$reverse,RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN=$flip"
    if ($Mode -eq 'single-color') { $defines += ',F6_EXPECT_UNTAGGED_WORK_TARGET=1' }
    $config = $config.Replace('[GENERAL]', "[GENERAL]`nPreprocessorDefinitions=$defines")
    if ($EditorConfig) {
        $source = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $EditorConfig).Path)
        $presetPath = [regex]'(?m)^PresetPath[ \t]*=[^\r\n]*'
        if ($presetPath.Matches($source).Count -ne 1) { throw 'Profile must have one PresetPath' }
        $config = $presetPath.Replace($source, { param($match) "PresetPath=$output/preset.ini" })
    }
    [IO.File]::WriteAllText((Join-Path $output 'ReShade.ini'), $config)
} else {
[IO.File]::WriteAllText((Join-Path $output 'natural.ini'), $config)
# The core gives process-global tutorial state precedence over runtime config.
# Keep this isolated fixture's splash UI out of the exact pixel oracle, even
# when a previous fixture run saved TutorialProgress=0 beside its executable.
[IO.File]::WriteAllText((Join-Path $output 'ReShade.ini'), "[OVERLAY]`nTutorialProgress=4`n")
}
$hostSource = if ($Mode.StartsWith('nr-')) { 'host-before-nr.cpp' } else { 'host.cpp' }
if ($Mode.StartsWith('nr-')) {
    # Compile the actual forwarding method, not a fixture copy of its policy.
    $wrapper = [IO.File]::ReadAllText((Join-Path $root 'OptiScaler/with_dx12/dx11_with_dx12_sc.cpp'))
    $start = $wrapper.IndexOf('HRESULT STDMETHODCALLTYPE Dx11wDx12SC::HookSetColorSpace1(')
    $end = $wrapper.IndexOf('HRESULT STDMETHODCALLTYPE Dx11wDx12SC::ResizeBuffers1(', $start)
    if ($start -lt 0 -or $end -le $start) { throw 'Cannot extract actual color-space forwarding method' }
    [IO.File]::WriteAllText((Join-Path $output 'Dx11wDx12ColorSpace.inl'), $wrapper.Substring($start, $end - $start))
}
$sources = @($hostSource, '../../HoYoShade.cpp', '../../HoYoShadeExternalState.cpp', '../../HoYoShadeOwnedRuntime.cpp', '../../HoYoShadeDepth.cpp', '../../HoYoShadeDepthSemantics.cpp') | ForEach-Object { '"' + [IO.Path]::GetFullPath((Join-Path $PSScriptRoot $_)) + '"' }
$include = @($PSScriptRoot, $output, "$root/OptiScaler", "$root/external/nvngx_dlss_sdk", "$root/OptiScaler/include", "$root/external/streamline/include", "$root/external/simpleini") | ForEach-Object { '/I"' + $_ + '"' }
$fixtureDefines = if ($Mode -eq 'single-mxao-depth') { '/DF6_TEST_MXAO_GATHER' } else { '' }
$batch = @"
@echo off
call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
if errorlevel 1 exit /b %errorlevel%
cl /nologo /utf-8 /std:c++20 /EHsc /MD /Od /MP4 /DNOMINMAX /DHOYOSHADE_STAGE_TEST /DHOYOSHADE_TEST_OWNED_STAGE /DHOYOSHADE_OWNED_RUNTIME_STANDALONE /DHOYOSHADE_OWNED_RUNTIME_TEST $fixtureDefines $($include -join ' ') $($sources -join ' ') /Fe:"$output/host.exe" /Fo:"$output/" /link "${root}/OptiScaler/library/detours/detours.lib" d3d11.lib d3d12.lib d3dcompiler.lib dxgi.lib bcrypt.lib user32.lib advapi32.lib
exit /b %errorlevel%
"@
[IO.File]::WriteAllText((Join-Path $output 'compile.cmd'), $batch.Replace("`r`n", "`n").Replace("`n", "`r`n"))
$previousLocalAppData = $env:LOCALAPPDATA
$previousCorePath = $env:F6_TEST_RESHADE_CORE_PATH
Push-Location $output
try {
    & cmd.exe /d /c (Join-Path $output 'compile.cmd') *> (Join-Path $output 'compile.log')
    if ($LASTEXITCODE -ne 0) { Get-Content (Join-Path $output 'compile.log') -Tail 24; throw 'Host compilation failed' }
    $env:LOCALAPPDATA = [IO.Directory]::CreateDirectory((Join-Path $output 'local-appdata')).FullName
    $env:F6_TEST_RESHADE_CORE_PATH = $core
    $hostArguments = @($output, $Mode)
    if ($Hardware) { $hostArguments += 'hardware' }
    elseif ($ReversedDepth) { $hostArguments += 'typeless-reversed' }
    elseif ($TypelessInput) { $hostArguments += 'typeless' }
    & (Join-Path $output 'host.exe') @hostArguments *> (Join-Path $output 'result.log')
    $hostResult = $LASTEXITCODE
    Get-Content (Join-Path $output 'result.log') -Tail 15
    if ($hostResult -ne 0) { throw "Real-core test failed: $hostResult" }
    if ($Mode -eq 'single-external-preview' -or $ZenlessRingSlots) {
        $zenlessPreset = if ($ZenlessRingSlots -and $Mode -eq 'single-external-preview') { $preset.Replace('MXAO_DEBUG_VIEW_ENABLE=1', 'MXAO_DEBUG_VIEW_ENABLE=0') } else { $preset }
        [IO.File]::WriteAllText((Join-Path $output 'preset.ini'), $zenlessPreset)
        Copy-Item -LiteralPath (Join-Path $output 'host.exe') -Destination (Join-Path $output 'ZenlessZoneZero.exe') -Force
        $stdout = Join-Path $output 'zzz-result.log'
        if ($ZenlessRingSlots) {
            $ringConfig = if ($Mode -eq 'single-external-preview') { $config.Replace('PreprocessorDefinitions=', 'PreprocessorDefinitions=F6_PREVIEW_RING_COLOR=1,') } else { $config }
            if ($FullRingLibrary) { $ringConfig = $ringConfig.Replace("EffectSearchPaths=$effects", 'EffectSearchPaths=' + (Join-Path $AssetRoot 'reshade-shaders/Shaders/**')).Replace('SkipLoadingDisabledEffects=0','SkipLoadingDisabledEffects=1') }
            [IO.File]::WriteAllText((Join-Path $output 'ReShade.ini'), $ringConfig)
            $stderr = Join-Path $output 'zzz-result.err.log'
            $process = Start-Process -FilePath (Join-Path $output 'ZenlessZoneZero.exe') `
                -ArgumentList ('"{0}" {1} ring-{2}' -f $output, $Mode, $ZenlessRingSlots) `
                -WorkingDirectory $output -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
            try {
                if (!$process.WaitForExit($(if ($FullRingLibrary) { 180000 } else { 60000 }))) {
                    $process.Kill()
                    $process.WaitForExit()
                    throw 'Zenless ring fixture timed out (possible GPU queue cycle)'
                }
                $hostResult = $process.ExitCode
            } finally {
                $process.Dispose()
                Get-Content -LiteralPath $stdout, $stderr -Tail 15
            }
        } else {
            & (Join-Path $output 'ZenlessZoneZero.exe') @hostArguments *> $stdout
            $hostResult = $LASTEXITCODE
            Get-Content -LiteralPath $stdout -Tail 15
        }
        if ($hostResult -ne 0) { throw "Zenless real-core test failed: $hostResult" }
    }
    if ($Mode -eq 'single-editor') {
        $hostArguments[1] = 'single-editor-reopen'
        & (Join-Path $output 'host.exe') @hostArguments *> (Join-Path $output 'reopen.log')
        $hostResult = $LASTEXITCODE
        Get-Content (Join-Path $output 'reopen.log') -Tail 12
        if ($hostResult -ne 0) { throw "Saved preset reopen failed: $hostResult" }
    }
    if ($Mode.StartsWith('single-')) {
        $iniFiles = @(Get-ChildItem -LiteralPath $output -Filter 'ReShade*.ini' -File -Recurse)
        if ($iniFiles.Count -ne 1 -or $iniFiles[0].FullName -ne (Join-Path $output 'ReShade.ini')) { throw 'Unexpected second ReShade config' }
    }
    if ($TypelessInput -and $Mode -in @('color','single-color')) {
        & (Join-Path $output 'host.exe') $output $Mode 'typeless-partial' *> (Join-Path $output 'result-partial.log')
        $partialResult = $LASTEXITCODE
        Get-Content (Join-Path $output 'result-partial.log') -Tail 8
        if ($partialResult -ne 0) { throw "Real-core partial-input test failed: $partialResult" }
    }
} finally {
    $env:F6_TEST_RESHADE_CORE_PATH = $previousCorePath
    $env:LOCALAPPDATA = $previousLocalAppData
    Pop-Location
}
