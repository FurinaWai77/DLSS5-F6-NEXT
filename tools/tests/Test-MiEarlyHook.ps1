#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Artifact,
    [string]$OutputRoot,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
if (!$Artifact) { $Artifact = Join-Path $root 'build/out/OptiScaler.dll' }
$dll = (Get-Item -LiteralPath $Artifact).FullName
$expectedHash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash
$output = if ($OutputRoot) { [IO.Path]::GetFullPath($OutputRoot) } else { Join-Path $root 'build/mi-early-hook' }
$null = [IO.Directory]::CreateDirectory($output)
$executable = Join-Path $output 'MiEarlyHookHost.exe'
$sources = @('OptiScaler/mods/gimi/tests/early_hook_host.cpp', 'OptiScaler/mods/gimi/GimiIdentity.cpp', 'OptiScaler/mods/gimi/GimiFormats.cpp',
    'OptiScaler/mods/gimi/GimiConfig.cpp', 'OptiScaler/mods/gimi/GimiHostConfig.cpp')
$quotedSources = ($sources | ForEach-Object { '"' + (Join-Path $root $_) + '"' }) -join ' '
$command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /Fe:"{2}" /Fo:"{3}/" {4} /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib' -f $DevCmd,$root,$executable,$output,$quotedSources
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if ($LASTEXITCODE -ne 0) { throw "MI hook host compilation failed; see $output/compile.log" }
$results = @()
foreach ($timing in @('early', 'late')) {
    foreach ($route in @('native', 'wrapped')) {
        $caseRoot = Join-Path $output "$timing-$route"
        $null = [IO.Directory]::CreateDirectory($caseRoot)
        $caseDll = Join-Path $caseRoot 'OptiScaler.dll'
        Copy-Item -LiteralPath $dll -Destination $caseDll
        $caseExe = Join-Path $caseRoot 'YuanShen.exe'
        Copy-Item -LiteralPath $executable -Destination $caseExe
        $ini = @"
[GIMI]
Enabled=true
[TAA]
Mode=Off
[FrameGen]
Enabled=false
External=false
[DlssNr]
Enabled=false
[HoYoShade]
Enabled=false
[CAS]
Enabled=false
[OutputScaling]
Enabled=false
[Hotfix]
CheckForUpdate=false
[Plugins]
Path=$caseRoot/plugins
LoadAsiPlugins=false
[Spoofing]
DxgiFactoryWrapping=$(if ($route -eq 'wrapped') { 'true' } else { 'false' })
[Log]
LogToFile=true
LogToConsole=false
LogLevel=1
LogAsync=false
LogFileName=./OptiScaler.log
"@
        [IO.File]::WriteAllText((Join-Path $caseRoot 'OptiScaler.ini'), $ini, [Text.UTF8Encoding]::new($false))
        $process = Start-Process -FilePath $caseExe -ArgumentList @($timing, $route) -WorkingDirectory $caseRoot -WindowStyle Hidden -PassThru `
            -RedirectStandardOutput (Join-Path $caseRoot 'stdout.log') -RedirectStandardError (Join-Path $caseRoot 'stderr.log')
        $null = $process.Handle
        $finished = $process.WaitForExit(30000)
        if (!$finished) { $process.Kill(); $process.WaitForExit() }
        $stdout = [IO.File]::ReadAllText((Join-Path $caseRoot 'stdout.log'))
        $caseHash = (Get-FileHash -LiteralPath $caseDll -Algorithm SHA256).Hash
        $passed = $finished -and $process.ExitCode -eq 0 -and $caseHash -eq $expectedHash -and
            $stdout.Contains("PASS MI creation-history controls timing=$timing route=$route registry_pairs=6 pid=$($process.Id)") -and
            $stdout.Contains("loaded=$caseDll")
        $results += [pscustomobject]@{ Timing = $timing; Route = $route; Passed = $passed; Pid = $process.Id;
            ExitCode = $process.ExitCode; TimedOut = !$finished; LoadedPath = $caseDll; Sha256 = $caseHash;
            HostSha256 = (Get-FileHash -LiteralPath $caseExe -Algorithm SHA256).Hash; Directory = $caseRoot }
        Write-Output "$timing/$route passed=$passed pid=$($process.Id) exit=$($process.ExitCode)"
    }
}
[pscustomobject]@{ TimestampUtc = [DateTime]::UtcNow.ToString('O'); Artifact = $dll; Sha256 = $expectedHash;
    RealGame = $false; UsesExplicitFactoryBarrier = $true; ExecutesModCommands = $false; Cases = $results } | ConvertTo-Json -Depth 7 |
    Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
if (@($results | Where-Object { !$_.Passed }).Count) { throw "MI early/late hook controls failed; see $output/results.json" }
