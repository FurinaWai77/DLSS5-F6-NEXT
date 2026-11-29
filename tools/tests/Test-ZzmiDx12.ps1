#requires -Version 7.0
[CmdletBinding()]
param([string]$Artifact, [string]$StreamlineDirectory, [string]$OutputRoot,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat')

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$Artifact) { $Artifact = Join-Path $root 'build/out/OptiScaler.dll' }
$hash = (Get-FileHash -LiteralPath $Artifact).Hash
$output = if ($OutputRoot) { [IO.Path]::GetFullPath($OutputRoot) } else { Join-Path $root ('build/zzmi-dx12/dll-host/' + $hash.Substring(0, 12)) }
$null = [IO.Directory]::CreateDirectory($output)
$exe = Join-Path $output 'ZenlessZoneZero.exe'
$dll = Join-Path $output 'OptiScaler.dll'
Copy-Item -LiteralPath $Artifact -Destination $dll -Force
$modAsi = Join-Path (Split-Path -Parent (Get-Item -LiteralPath $Artifact).FullName) 'F6Mod.asi'
$modAsiHash = if (Test-Path -LiteralPath $modAsi -PathType Leaf) {
    $stagedAsi = Join-Path $output 'F6Mod.asi'
    Copy-Item -LiteralPath $modAsi -Destination $stagedAsi -Force
    $digest = (Get-FileHash -LiteralPath $stagedAsi).Hash
    if ($digest -ne (Get-FileHash -LiteralPath $modAsi).Hash) { throw 'Test ASI hash mismatch' }
    $digest
}
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /DZZMI_DLL_HOST /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" "{1}/OptiScaler/mods/zzmi/tests/mesh_warp.cpp" /link d3d12.lib dxgi.lib d3dcompiler.lib user32.lib shell32.lib ole32.lib uuid.lib "{1}/OptiScaler/library/detours/detours.lib"' -f $DevCmd,$root,$exe,$output
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE) { throw "DX12 host compile failed: $output/compile.log" }
$cases = @('borrowed-vb','mesh','scene-restore','modern-ib','material','pipeline-library','no-mod','early-roots','bundled-mi')
if ($StreamlineDirectory) {
    $sdk = Get-Item -LiteralPath $StreamlineDirectory
    if (!(Test-Path -LiteralPath (Join-Path $sdk.FullName 'sl.dlss_g.dll'))) { throw 'Missing Streamline DLSSG plugin' }
    $sdkCopy = Join-Path $output 'OptiScaler/streamline'
    $null = [IO.Directory]::CreateDirectory($sdkCopy)
    Get-ChildItem -LiteralPath $sdk.FullName -File -Filter '*.dll' | Copy-Item -Destination $sdkCopy -Force
    $cases += 'fg-proxy','fg-proxy-wrapped'
}
$runs = foreach ($case in $cases) {
    $stdout = Join-Path $output "$case-stdout.log"
    $stderr = Join-Path $output "$case-stderr.log"
    $start = [Diagnostics.ProcessStartInfo]::new($exe)
    $start.ArgumentList.Add("--$case")
    $start.WorkingDirectory = $output
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $process = [Diagnostics.Process]::Start($start)
    try {
        $readOutput = $process.StandardOutput.ReadToEndAsync()
        $readError = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(90000)) { $process.Kill(); $process.WaitForExit(); throw "Isolated $case host timed out" }
        $text = $readOutput.GetAwaiter().GetResult()
        $errors = $readError.GetAwaiter().GetResult()
        [IO.File]::WriteAllText($stdout, $text)
        [IO.File]::WriteAllText($stderr, $errors)
        $hostPid = $process.Id
        $hostExit = $process.ExitCode
    } finally { $process.Dispose() }
    Write-Host $text
    $runtimeLog = Join-Path $output "$case-runtime.log"
    Copy-Item -LiteralPath (Join-Path $output 'OptiScaler.log') -Destination $runtimeLog -Force
    $proxy = $case.StartsWith('fg-proxy')
    $proxyVerified = $false
    if ($proxy) {
        $log = [IO.File]::ReadAllText($runtimeLog)
        $proxyVerified = $text.Contains('PASS proxy source TEST kept red') -and $log.Contains('Native DX12 game source: FG proxy=') -and
            $log.Contains('F6 DLSSG physical output bound:') -and $log.Contains('sourceBookkeeping=false') -and $log.Contains('FGHooks::FGPresent') -and
            $log.Contains('Spoofing.DxgiFactoryWrapping: ' + $(if ($case -eq 'fg-proxy-wrapped') { 'true' } else { 'false' }))
    }
    $expected = switch ($case) {
        'no-mod' { 'disabled MOD and texture packs preserved original pixels' }
        'early-roots' { 'disabled MI recorded native DX12 roots' }
        'scene-restore' { 'scene replacement preserved adjacent original IB and VB' }
        default { 'match/restoration' }
    }
    if ($hostExit -ne 0 -or !$text.Contains("$expected pid=$hostPid") -or ($proxy -and !$proxyVerified) -or
        ($case -eq 'material' -and !$text.Contains('graphics and compute pixels restored')) -or
        ($case -eq 'pipeline-library' -and !$text.Contains('graphics and stream library loads')) -or
        ($case -eq 'borrowed-vb' -and !$text.Contains('whole transaction preserved'))) {
        throw "Isolated $case host failed: exit=$hostExit proxyVerified=$proxyVerified $errors ($output)"
    }
    [pscustomobject]@{ Case=$case; HostPid=$hostPid; Passed=$true; FgProxyVerified=$proxyVerified }
}
$loadedHash = (Get-FileHash -LiteralPath $dll).Hash
if ($loadedHash -ne $hash) { throw 'Tested DLL hash changed' }
[pscustomobject]@{ Artifact=$dll; Sha256=$loadedHash; ModAsiSha256=$modAsiHash; Cases=$runs; PhysicalDevice=$true; GameTested=$false; Passed=$true } |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'result.json') -Encoding utf8NoBOM
