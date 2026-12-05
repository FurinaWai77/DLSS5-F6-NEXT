#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputDirectory,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'build/f6-online-auth-tests' }
$output = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
$exe = Join-Path $output 'MiAuthorizationTests.exe'
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fo:"{2}/" /Fe:"{3}" "{1}/OptiScaler/mods/tests/MiAuthorizationTests.cpp"' -f $DevCmd,$root,$output,$exe
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) {
    Get-Content -LiteralPath (Join-Path $output 'compile.log')
    throw 'F6 authorization test compilation failed'
}
& $exe
if ($LASTEXITCODE -ne 0) { throw 'F6 authorization tests failed' }
