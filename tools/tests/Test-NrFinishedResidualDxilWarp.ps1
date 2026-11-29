#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$Shader,
    [string]$ExpectedShaderSha256,
    [string]$CandidateDll,
    [string]$InspectorShader,
    [string]$ExpectedInspectorShaderSha256
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output = Join-Path $root ('build/nr-zzz-mode101-preview-tests/dxil-runtime/run-' +
    [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff') + '-' + $PID)
$null = [IO.Directory]::CreateDirectory($output)
if (!$Shader) { $Shader = Join-Path $root 'OptiScaler/shaders/dlssnr/precompile/dlssnr_finished_residual_Shader.cso' }
$Shader = (Resolve-Path -LiteralPath $Shader).Path
$sha = (Get-FileHash -LiteralPath $Shader).Hash
if ($ExpectedShaderSha256 -and $sha -ne $ExpectedShaderSha256) { throw "Unexpected shader SHA256: $sha" }
$inspectorSha = $null
if ($ExpectedInspectorShaderSha256 -and !$InspectorShader) { throw 'An expected inspector hash requires -InspectorShader' }
if ($InspectorShader) {
    $InspectorShader = (Resolve-Path -LiteralPath $InspectorShader).Path
    $inspectorSha = (Get-FileHash -LiteralPath $InspectorShader).Hash
    if ($ExpectedInspectorShaderSha256 -and $inspectorSha -ne $ExpectedInspectorShaderSha256) {
        throw "Unexpected inspector shader SHA256: $inspectorSha"
    }
}

$source = Join-Path $root 'OptiScaler/runtime/tests/NrFinishedResidualDxilWarpTests.cpp'
$fixture = Join-Path $output 'NrFinishedResidualDxilWarpTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && cl /nologo /std:c++20 /W4 /WX /EHsc /O2 /utf-8 /I"{1}" /Fo:"{2}" /Fe:"{3}" "{4}" d3d12.lib dxgi.lib' -f `
    $DevCmd, (Join-Path $root 'OptiScaler'), (Join-Path $output 'NrFinishedResidualDxilWarpTests.obj'), $fixture, $source
$compileLog = Join-Path $output 'compile.log'
& cmd.exe /d /s /c $command *> $compileLog
$compileCode = $LASTEXITCODE
Get-Content -LiteralPath $compileLog
if ($compileCode -ne 0) { throw "MSVC build failed: $compileCode" }
Write-Output "Artifacts: $output"

$runLog = Join-Path $output 'run.log'
$stdout = Join-Path $output 'run.stdout.txt'
$stderr = Join-Path $output 'run.stderr.txt'
$fixtureArguments = @('"' + $Shader + '"')
if ($InspectorShader) { $fixtureArguments += ('"' + $InspectorShader + '"') }
$process = Start-Process -FilePath $fixture -ArgumentList $fixtureArguments -WorkingDirectory $output `
    -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
try {
    if ($process.WaitForExit(30000)) {
        $runCode = $process.ExitCode
    } else {
        $process.Kill()
        $null = $process.WaitForExit(1000)
        $runCode = 124
    }
} finally {
    $process.Dispose()
}
$after = (Get-FileHash -LiteralPath $Shader).Hash
$report = @("input=$Shader", "input_sha256=$sha", "input_sha256_after=$after", 'outer_timeout_ms=30000', "exit=$runCode")
$inspectorAfter = $null
if ($InspectorShader) {
    $inspectorAfter = (Get-FileHash -LiteralPath $InspectorShader).Hash
    $report += @("inspector_input=$InspectorShader", "inspector_input_sha256=$inspectorSha", "inspector_input_sha256_after=$inspectorAfter")
}
$report | Set-Content -LiteralPath $runLog
Get-Content -LiteralPath $stdout,$stderr | Add-Content -LiteralPath $runLog
Get-Content -LiteralPath $runLog
if ($after -ne $sha) { throw 'Shader changed during the run' }
if ($inspectorAfter -ne $inspectorSha) { throw 'Inspector shader changed during the run' }
if ($runCode -ne 0) { throw "D3D12 WARP fixture failed or timed out: $runCode" }

if ($CandidateDll) {
    $CandidateDll = (Resolve-Path -LiteralPath $CandidateDll).Path
    $dllBytes = [IO.File]::ReadAllBytes($CandidateDll)
    $dllData = [Text.Encoding]::Latin1.GetString($dllBytes)
    $dllSha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($dllBytes))
    $embedding = Join-Path $output 'embedding.log'
    @("dll=$CandidateDll", "dll_sha256=$dllSha") | Set-Content -LiteralPath $embedding
    $inputs = @(@{ Path = $Shader; Sha = $sha; Prefix = '' })
    if ($InspectorShader) { $inputs += @{ Path = $InspectorShader; Sha = $inspectorSha; Prefix = 'inspector_' } }
    $allUnique = $true
    foreach ($inputShader in $inputs) {
        $shaderBytes = [IO.File]::ReadAllBytes($inputShader.Path)
        $matchedShaderSha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($shaderBytes))
        if ($matchedShaderSha -ne $inputShader.Sha) { throw "Shader changed before DLL verification: $($inputShader.Path)" }
        $shaderData = [Text.Encoding]::Latin1.GetString($shaderBytes)
        $offset = $dllData.IndexOf($shaderData, [StringComparison]::Ordinal)
        $isUnique = $offset -ge 0 -and $dllData.IndexOf($shaderData, $offset + 1, [StringComparison]::Ordinal) -eq -1
        $allUnique = $allUnique -and $isUnique
        $prefix = $inputShader.Prefix
        @("${prefix}tested_shader_sha256=$matchedShaderSha", "${prefix}shader_bytes=$($shaderBytes.Length)",
            "${prefix}embedded_offset=$offset", "${prefix}embedded_exact_unique_match=$isUnique") | Add-Content -LiteralPath $embedding
    }
    Get-Content -LiteralPath $embedding
    if (!$allUnique) { throw 'Expected one byte-identical embedding of each tested shader in the candidate DLL' }
}
