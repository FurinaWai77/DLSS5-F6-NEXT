#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [switch]$Hardware,
    [string]$CandidateDll,
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedCandidateSha256
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($ExpectedCandidateSha256 -and !$CandidateDll) { throw 'An expected candidate hash requires -CandidateDll' }
$candidateHash = $null
if ($CandidateDll) {
    $CandidateDll = (Resolve-Path -LiteralPath $CandidateDll).Path
    $candidateHash = (Get-FileHash -LiteralPath $CandidateDll).Hash
    if ($ExpectedCandidateSha256 -and $candidateHash -ne $ExpectedCandidateSha256) {
        throw "Unexpected candidate SHA256: $candidateHash"
    }
}
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = Join-Path $root ('build/nr-present-fb16-dispatch/run-' + [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff') + '-' + $PID)
$null = [IO.Directory]::CreateDirectory($output)
$source = Join-Path $root 'OptiScaler/runtime/tests/NrPresentFb16WarpTests.cpp'
$precompile = Join-Path $root 'OptiScaler/shaders/dlssnr/precompile'
$endpointHeaders = @('dlssnr_endpoint_cross_Shader.h', 'nr_tuned_endpoint.h', 'nr_tuned_explain.h',
    'nr_genshin_endpoint.h', 'nr_genshin_explain.h') | ForEach-Object { Join-Path $precompile $_ }
$guideHeader = Join-Path $root 'OptiScaler/motion/OpticalFlow_FinishedGuide_Dxil.h'
$motionSources = @('OpticalFlow_Dx12.cpp', 'SceneCut_Dx12.cpp', 'TrustMask_Dx12.cpp') | ForEach-Object {
    Join-Path $root "OptiScaler/motion/$_"
}
$motionHeaders = @('OpticalFlow_TunedGuide_Dxil.h', 'OpticalFlow_Smooth_Dxil.h', 'OpticalFlow_FinishedGuide.hlsl',
    'OpticalFlow_Dx12.h', 'SceneCut_Dx12.h', 'TrustMask_Dx12.h', 'DepthShaderCapabilities.h') | ForEach-Object {
    Join-Path $root "OptiScaler/motion/$_"
}
$inputs = $endpointHeaders + $motionSources + $motionHeaders + @( $guideHeader, $source,
    (Join-Path (Split-Path -Parent $source) 'NrGenshinStaticFb16WarpCases.inl'),
    (Join-Path $root 'OptiScaler/native/F5LowShaderBytecode.h'),
    (Join-Path $precompile 'dlssnr_endpoint_cross.hlsl'),
    (Join-Path $precompile 'dlssnr_endpoint_rejection.hlsli'),
    (Join-Path $precompile 'dlssnr_genshin_building.hlsli'),
    (Join-Path $root 'OptiScaler/dlssnr/NrRejectionTuning.h'),
    (Join-Path $root 'OptiScaler/dlssnr/NrRejectionReasons.inc'),
    (Join-Path $root 'OptiScaler/upscalers/GameRoutePolicy.h'),
    (Join-Path $root 'OptiScaler/runtime/NrPresentationOutput.h'),
    (Join-Path $root 'OptiScaler/shaders/dlssnr/DlssNr_ColourEncoding.h'),
    (Join-Path $root 'OptiScaler/shaders/dlssnr/DlssNr_ZzzFinishedResidual.h'),
    (Join-Path $root 'OptiScaler/shaders/dlssnr/DlssNr_DetailReuseConstants.h'),
    (Join-Path $root 'OptiScaler/shaders/dlssnr/DlssNr_PresentFb16.h') )
$before = Get-FileHash -LiteralPath $inputs
$before | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'sources.json')
$fixture = Join-Path $output 'NrPresentFb16WarpTests.exe'
$quotedSources = (@($source) + $motionSources | ForEach-Object { '"' + $_ + '"' }) -join ' '
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && cl /nologo /std:c++20 /W4 /WX /EHsc /O2 /utf-8 /DNOMINMAX /I"{1}" /Fe:"{2}" {3} d3d12.lib dxgi.lib' -f `
    $DevCmd, (Join-Path $root 'OptiScaler'), $fixture, $quotedSources
$compileLog = Join-Path $output 'compile.log'
$scratch = Join-Path $output 'scratch'
$null = [IO.Directory]::CreateDirectory($scratch)
$oldTemp, $oldTmp, $oldTmpDir = $env:TEMP, $env:TMP, $env:TMPDIR
Push-Location -LiteralPath $scratch
try {
    $env:TEMP = $env:TMP = $env:TMPDIR = $scratch
    & cmd.exe /d /s /c $command *> $compileLog
    $compileCode = $LASTEXITCODE
} finally {
    Pop-Location
    $env:TEMP, $env:TMP, $env:TMPDIR = $oldTemp, $oldTmp, $oldTmpDir
}
Get-Content -LiteralPath $compileLog
if ($compileCode -ne 0) { throw "MSVC compile failed: $compileCode" }
Write-Output "Artifacts: $output"

$argsByAdapter = [ordered]@{ warp = @() }
if ($Hardware) { $argsByAdapter.hardware = @('--hardware') }
foreach ($test in $argsByAdapter.GetEnumerator()) {
    $stdout = Join-Path $output ($test.Key + '.stdout.txt')
    $stderr = Join-Path $output ($test.Key + '.stderr.txt')
    try {
        $env:TEMP = $env:TMP = $env:TMPDIR = $scratch
        $process = Start-Process -FilePath $fixture -ArgumentList $test.Value -WorkingDirectory $output `
            -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
    } finally { $env:TEMP, $env:TMP, $env:TMPDIR = $oldTemp, $oldTmp, $oldTmpDir }
    try {
        if ($process.WaitForExit(120000)) { $runCode = $process.ExitCode }
        else {
            $process.Kill()
            $null = $process.WaitForExit(1000)
            $runCode = 124
        }
    } finally { $process.Dispose() }
    Get-Content -LiteralPath $stdout, $stderr
    if ($runCode -ne 0) { throw "Production fb16 fixture ($($test.Key)) failed/timed out: $runCode" }
}

$after = Get-FileHash -LiteralPath $inputs
if (Compare-Object $before $after -Property Path, Hash) { throw 'Fixture or production inputs changed during this test' }
if ($CandidateDll) {
    $dllBytes = [IO.File]::ReadAllBytes($CandidateDll)
    if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($dllBytes)) -ne $candidateHash) {
        throw 'Candidate DLL changed during this test'
    }
    $encoding = [Text.Encoding]::Latin1
    $dllData = $encoding.GetString($dllBytes)
    $report = @("dll=$CandidateDll", "dll_sha256=$candidateHash")
    $tunedGuideHeader = Join-Path $root 'OptiScaler/motion/OpticalFlow_TunedGuide_Dxil.h'
    foreach ($header in ($endpointHeaders + $guideHeader + $tunedGuideHeader)) {
        $source = Get-Content -LiteralPath $header -Raw
        $array = [regex]::Match($source, '(?s)(?:_cso|Bytecode|nr_(?:tuned|genshin)_(?:endpoint|explain|guide))\[\].*?\{(?<bytes>[^}]+)\}')
        if (!$array.Success) { throw "Unable to extract shader byte array from $header" }
        $elements = $array.Groups['bytes'].Value -split ',' | ForEach-Object Trim | Where-Object { $_ }
        $bytes = [byte[]]@($elements | ForEach-Object { [Convert]::ToByte($_, $(if ($_ -like '0x*') {16} else {10})) })
        $data = $encoding.GetString($bytes)
        $offset = $dllData.IndexOf($data, [StringComparison]::Ordinal)
        if ($offset -lt 0) { throw "Tested shader blob missing from candidate DLL: $header" }
        $scope = if ($header -eq $guideHeader) { 'embedding-only' } else { 'fixture-dispatched' }
        $report += "scope=$scope embedded_offset=$offset sha256=$([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))) source=$header"
    }
    $report | Tee-Object -FilePath (Join-Path $output 'embedding.log')
}
