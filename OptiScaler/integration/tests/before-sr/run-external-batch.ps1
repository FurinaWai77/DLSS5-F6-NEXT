#requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('admission', 'replay', 'independent-domains', 'preparation')][string[]]$Case = @('admission', 'replay', 'independent-domains', 'preparation'),
    [string]$OutputDirectory = 'build/before-sr-external-batch'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../../..'))
$output = [IO.Path]::GetFullPath($OutputDirectory, $root)
$buildPrefix = (Join-Path $root 'build') + [IO.Path]::DirectorySeparatorChar
if (!$output.StartsWith($buildPrefix, [StringComparison]::OrdinalIgnoreCase)) { throw 'Use an output subdirectory under build' }
$null = [IO.Directory]::CreateDirectory($output)
$source = Join-Path $PSScriptRoot 'ExternalBatchProbe.cpp'
$include = Join-Path $root 'OptiScaler'
foreach ($path in @($source, $include)) {
    if ($path -match '["%\r\n]') { throw "Unsupported compiler path: $path" }
}
$compile = 'call "D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /std:c++20 /EHsc /utf-8 /DNOMINMAX /I"{0}" "{1}" /Fe:external-batch-probe.exe /link d3d12.lib dxgi.lib' -f $include, $source
Push-Location -LiteralPath $output
try {
    & cmd.exe /d /s /c $compile *> compile.log
    if ($LASTEXITCODE) {
        Get-Content -LiteralPath compile.log -Tail 25
        throw "External-batch probe compilation failed: $LASTEXITCODE"
    }
    $failures = foreach ($scenario in $Case) {
        $stdout = Join-Path $output "$scenario.log"
        $stderr = Join-Path $output "$scenario.err.log"
        $process = Start-Process -FilePath (Join-Path $output 'external-batch-probe.exe') -ArgumentList $scenario `
            -WorkingDirectory $output -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
        try {
            if (!$process.WaitForExit(30000)) {
                $process.Kill()
                $process.WaitForExit()
                "$scenario timed out"
            } elseif ($process.ExitCode) {
                "$scenario exited $($process.ExitCode)"
            }
            Get-Content -LiteralPath $stdout, $stderr -Tail 20 | Write-Host
        } finally { $process.Dispose() }
    }
    if ($failures) { throw ($failures -join '; ') }
} finally { Pop-Location }
