#requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='Vector')]
param(
    [Parameter(Mandatory, ParameterSetName='Vector')] [string]$Vector,
    [Parameter(ParameterSetName='Vector')] [switch]$ProbeOnline,
    [Parameter(Mandatory, ParameterSetName='Offline')] [switch]$OfflineWorker,
    [string]$OutputDirectory,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$OfflineWorker) { $testVector = (Get-Item -LiteralPath $Vector).FullName }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'build/f6-online-auth-tests' }
$output = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
$vendor = Join-Path $root 'OptiScaler/mods/third_party/monocypher'
$exe = Join-Path $output 'MiAuthorizationTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"{1}/external/nlohmann" /Fo:"{2}/" /Fe:"{3}" "{1}/OptiScaler/mods/tests/MiAuthorizationTests.cpp" "{4}/monocypher.c" "{4}/monocypher-ed25519.c" /link winhttp.lib bcrypt.lib ncrypt.lib advapi32.lib' -f $DevCmd,$root,$output,$exe,$vendor
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) {
    Get-Content -LiteralPath (Join-Path $output 'compile.log')
    throw 'F6 authorization test compilation failed'
}
& $exe --offline-worker
if ($LASTEXITCODE -ne 0) { throw 'F6 offline grant worker tests failed' }
if ($OfflineWorker) { return }
$testArgs = @($testVector)
if ($ProbeOnline) { $testArgs += '--probe-online' }
& $exe @testArgs
if ($LASTEXITCODE -ne 0) { throw 'F6 authorization tests failed' }
$credentialSuffix = [Guid]::NewGuid().ToString('N')
try {
    foreach ($operation in @('--missing-test', '--store-test', '--read-test')) {
        & $exe $operation $credentialSuffix
        if ($LASTEXITCODE -ne 0) { throw "Windows Credential Manager test failed ($operation)" }
    }
} finally {
    & $exe --remove-test $credentialSuffix
    if ($LASTEXITCODE -ne 0) { throw 'Windows Credential Manager test cleanup failed' }
}
& $exe --missing-test $credentialSuffix
if ($LASTEXITCODE -ne 0) { throw 'Test credential is still present' }
Write-Host 'PASS Windows Credential Manager key persisted across processes and was removed'
