#requires -Version 7.0
[CmdletBinding()]
param([string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat')

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$source = Join-Path $root 'OptiScaler'
$replay = Join-Path $PSScriptRoot 'NrBuildingMotionReplay.cpp'
$fixture = Join-Path $source 'runtime/tests/NrPresentFb16WarpTests.cpp'
$output = Join-Path $root ('build/nr-building-motion-replay/run-' + [Guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($output)
Write-Output "Artifacts: $output"

$inputs = @($PSCommandPath, $replay, $fixture) + @( @(
    'shaders/dlssnr/DlssNr_PresentFb16.h', 'shaders/dlssnr/DlssNr_DetailReuseConstants.h',
    'shaders/dlssnr/precompile/dlssnr_endpoint_cross_Shader.h', 'shaders/dlssnr/precompile/nr_genshin_endpoint.h',
    'shaders/dlssnr/precompile/nr_genshin_explain.h', 'shaders/dlssnr/precompile/nr_tuned_endpoint.h',
    'shaders/dlssnr/precompile/nr_tuned_explain.h', 'dlssnr/NrRejectionTuning.h', 'runtime/GameIdentity.h'
) | ForEach-Object { Join-Path $source $_ })
$before = Get-FileHash -LiteralPath $inputs
$before | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'sources.json')
$legacyHeader = $before | Where-Object { $_.Path.EndsWith('dlssnr_endpoint_cross_Shader.h') }

function Get-DxilHash([string]$Path, [string]$Symbol) {
    $text = Get-Content -LiteralPath $Path -Raw
    $array = [regex]::Match($text, "(?s)$Symbol\[\].*?\{(?<bytes>[^}]+)\}")
    if (!$array.Success) { throw "Missing embedded bytecode: $Path" }
    $bytes = [byte[]]@($array.Groups['bytes'].Value -split ',' | ForEach-Object Trim | Where-Object { $_ } |
        ForEach-Object { [Convert]::ToByte($_, $(if ($_ -like '0x*') { 16 } else { 10 })) })
    if ($bytes.Length -lt 4 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -cne 'DXBC') { throw "Invalid DXIL container: $Path" }
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
}
$candidateHeader = $before | Where-Object { $_.Path.EndsWith('nr_genshin_endpoint.h') }
$shaderHashes = [ordered]@{
    legacy = Get-DxilHash $legacyHeader.Path 'dlssnr_endpoint_cross_cso'
    genshin = Get-DxilHash $candidateHeader.Path 'nr_genshin_endpoint'
}
if ($shaderHashes.legacy -ne 'F5F3C450375175BD57F43AA3FF4D48FE21EECDC21FD0A95A5DD4F262833CCB58') {
    throw 'Legacy endpoint bytecode is not the pinned baseline'
}
$shaderHashes | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'dxil-sha256.json')

$exe = Join-Path $output 'NrBuildingMotionReplay.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && cl /nologo /std:c++20 /W4 /WX /EHsc /O2 /utf-8 /DNOMINMAX /I"{1}" /Fo:"{2}" /Fe:"{3}" "{4}" d3d12.lib dxgi.lib' -f `
    $DevCmd, $source, (Join-Path $output 'NrBuildingMotionReplay.obj'), $exe, $replay
$compileLog = Join-Path $output 'compile.log'
& cmd.exe /d /s /c $command *> $compileLog
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $compileLog; throw 'WARP replay compile failed' }

$receipts = [ordered]@{}
foreach ($variant in 'legacy', 'genshin') {
    $directory = Join-Path $output $variant
    $null = [IO.Directory]::CreateDirectory($directory)
    $stderr = Join-Path $directory 'warp.stderr.txt'
    $process = Start-Process -FilePath $exe -ArgumentList $variant -WorkingDirectory $directory -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $directory 'warp.stdout.txt') -RedirectStandardError $stderr -PassThru
    try {
        if (!$process.WaitForExit(45000)) {
            $process.Kill()
            $null = $process.WaitForExit(1000)
            throw "WARP $variant timed out"
        }
        if ($process.ExitCode -ne 0) { Get-Content -LiteralPath $stderr; throw "WARP $variant failed" }
    } finally { $process.Dispose() }
    $receipts[$variant] = [ordered]@{}
    foreach ($stage in 'raw', 'fresh', 'fused', 'guide', 'actor-mask') {
        $stride = if ($stage -eq 'actor-mask') { 1 } else { 8 }
        $ext = if ($stride -eq 1) { 'u8' } else { 'rgba16f' }
        $path = Join-Path $directory "stage-$stage.$ext"
        if ((Get-Item -LiteralPath $path).Length -ne 35 * 21 * $stride * 62) { throw "Incomplete $variant $stage stream" }
        $receipts[$variant][$stage] = (Get-FileHash -LiteralPath $path).Hash
    }
}
if (Compare-Object $before (Get-FileHash -LiteralPath $inputs) -Property Path, Hash) {
    throw 'WARP replay inputs changed during execution'
}
foreach ($stage in 'raw', 'fresh', 'guide', 'actor-mask') {
    if ($receipts.legacy[$stage] -ne $receipts.genshin[$stage]) { throw "A/B inputs differ: $stage" }
}
$receipts | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $output 'stage-sha256.json')

$actorMask = [IO.File]::ReadAllBytes((Join-Path $output 'legacy/stage-actor-mask.u8'))
$oldPixels = [IO.File]::ReadAllBytes((Join-Path $output 'legacy/stage-fused.rgba16f'))
$newPixels = [IO.File]::ReadAllBytes((Join-Path $output 'genshin/stage-fused.rgba16f'))
$actorNames = @('integer', 'fractional_steep', 'fractional_ramp')
$actorCohorts = @('actor_contour', 'actor_reveal')
$actorDiff = @{}
for ($caseIndex = 0; $caseIndex -lt $actorNames.Count; ++$caseIndex) {
    foreach ($cohort in $actorCohorts) { $actorDiff["$($actorNames[$caseIndex])/$cohort"] = @{ samples = 0; changed = 0 } }
}
for ($pixel = 0; $pixel -lt $actorMask.Length; ++$pixel) {
    $label = $actorMask[$pixel]
    if (!$label) { continue }
    $caseIndex = [int][Math]::Floor($pixel / (35 * 21 * 16))
    if ($caseIndex -ge $actorNames.Count -or $label -gt $actorCohorts.Count) { throw 'Unknown actor mask label' }
    $diff = $actorDiff["$($actorNames[$caseIndex])/$($actorCohorts[$label - 1])"]
    $diff.samples++
    $offset = $pixel * 8
    if ([BitConverter]::ToUInt64($oldPixels, $offset) -ne [BitConverter]::ToUInt64($newPixels, $offset)) { $diff.changed++ }
}
$actorDiff | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'actor-pixel-diff.json')

$legacy = @(Import-Csv -LiteralPath (Join-Path $output 'legacy/metrics.csv'))
$genshin = @(Import-Csv -LiteralPath (Join-Path $output 'genshin/metrics.csv'))
if ($legacy.Count -eq 0 -or $legacy.Count -ne $genshin.Count) { throw 'Different A/B cohort populations' }
$comparison = for ($index = 0; $index -lt $legacy.Count; ++$index) {
    $old = $legacy[$index]
    $new = $genshin[$index]
    if ($old.case -ne $new.case -or $old.cohort -ne $new.cohort -or $old.samples -ne $new.samples -or
        $old.fresh_edit_rmse -ne $new.fresh_edit_rmse -or $old.temporal_samples -ne $new.temporal_samples -or
        $old.fresh_temporal_rms -ne $new.fresh_temporal_rms) { throw 'Different A/B scoring inputs' }
    $actorKey = "$($new.case)/$($new.cohort)"
    $samePixels = $old.fused_fingerprint -ceq $new.fused_fingerprint
    if ($actorDiff.ContainsKey($actorKey)) {
        if ($actorDiff[$actorKey].samples -ne [int]$new.samples) { throw 'Actor mask and metric sample counts differ' }
        $samePixels = $actorDiff[$actorKey].changed -eq 0
    }
    [pscustomobject]@{
        Case = $new.case; Cohort = $new.cohort; Samples = [int]$new.samples
        OldChanged = [int]$old.changed; NewChanged = [int]$new.changed
        FreshRmse = [double]$new.fresh_edit_rmse; OldRmse = [double]$old.fused_edit_rmse; NewRmse = [double]$new.fused_edit_rmse
        TemporalSamples = [int]$new.temporal_samples; FreshTemporalRms = [double]$new.fresh_temporal_rms
        OldTemporalRms = [double]$old.fused_temporal_rms; NewTemporalRms = [double]$new.fused_temporal_rms
        OldMaxLumaDelta = [double]$old.max_luma_delta; NewMaxLumaDelta = [double]$new.max_luma_delta
        NewMaxChromaDelta = [double]$new.max_chroma_delta
        SameFusedPixels = $samePixels
    }
}
$comparison | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $output 'comparison.csv')
$comparison | Where-Object Cohort -in 'building_edge','actor_contour','actor_reveal' |
    Format-Table Case, Cohort, Samples, OldChanged, NewChanged, OldTemporalRms, NewTemporalRms, SameFusedPixels -AutoSize

$failures = [Collections.Generic.List[string]]::new()
foreach ($row in $comparison) {
    if ($row.Cohort -eq 'building_edge') {
        if ($row.TemporalSamples -lt 100 -or $row.NewChanged -lt 0.05 * $row.Samples -or
            $row.NewTemporalRms -gt 0.95 * $row.OldTemporalRms -or $row.NewRmse -ge $row.OldRmse) {
            $failures.Add("$($row.Case): building-edge temporal RMS/edit error or affected coverage did not improve enough")
        }
        if ($row.NewMaxChromaDelta -gt .002) { $failures.Add("$($row.Case): new building-edge chroma shift") }
    }
    if ($row.Cohort -in 'actor_contour','actor_reveal','building_flat' -or $row.Case -eq 'still') {
        if (!$row.SameFusedPixels) { $failures.Add("$($row.Case)/$($row.Cohort): pixels changed outside moving facade edges") }
    }
    if (($row.Cohort -in 'out_of_bounds','actor_contour' -or $row.Case -in 'lighting','no_edit','distrust','no_history','no_payload','reversed_edge' -or
            ($row.Case -eq 'still' -and $row.Cohort -eq 'control')) -and $row.NewChanged -ne 0) {
        $failures.Add("$($row.Case)/$($row.Cohort): expected bit-exact fresh pixels")
    }
}
$gate = [ordered]@{ passed = $failures.Count -eq 0; failures = @($failures); scope = 'synthetic_d3d12_warp_endpoint_only' }
$gate | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'gate.json')
if (!$gate.passed) { throw ($failures -join [Environment]::NewLine) }
