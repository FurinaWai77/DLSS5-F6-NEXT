#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory)][string]$Assets,
    [Parameter(Mandatory)][string]$GimiHostRoot,
    [Parameter(Mandatory)][string]$GimiModsRoot,
    [string]$MaterialHost,
    [string]$ComparisonDdsHost,
    [string]$MutationHost,
    [switch]$BuildMutationHost,
    [ValidateSet('hardware','warp')][string]$MutationDriver='warp',
    [ValidateSet('observe','legacy','fixed')][string]$MutationExpectation='observe',
    [string]$ModAsi,
    [string]$DevCmd='D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$dll = (Get-Item -LiteralPath $Artifact).FullName
$output = [IO.Path]::GetFullPath($OutputRoot)
if (Test-Path -LiteralPath $output) { throw 'Select a fresh OutputRoot' }
$assetsPath = (Get-Item -LiteralPath $Assets).FullName
$hostRoot = (Get-Item -LiteralPath $GimiHostRoot).FullName
$modsRoot = (Get-Item -LiteralPath $GimiModsRoot).FullName
if (!$MaterialHost -and !$ComparisonDdsHost -and !$MutationHost -and !$BuildMutationHost) { throw 'Supply at least one offline host' }
if ($MutationHost -and $BuildMutationHost) { throw 'Select either MutationHost or BuildMutationHost' }
$dllSha = (Get-FileHash -LiteralPath $dll).Hash
$null = [IO.Directory]::CreateDirectory($output)
if ($BuildMutationHost) {
    $root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
    $MutationHost = Join-Path $output 'SrmiMaterialMutation.exe'
    $compile = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" "{1}/OptiScaler/mods/gimi/tests/srmi_material_mutation.cpp" /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib shell32.lib ole32.lib uuid.lib "{1}/OptiScaler/library/detours/detours.lib"' -f $DevCmd, $root, $MutationHost, $output
    $compileLog = Join-Path $output 'mutation-compile.log'
    & cmd.exe /d /s /c $compile *> $compileLog
    if ($LASTEXITCODE) { Get-Content -LiteralPath $compileLog -Tail 20; throw 'SRMI mutation host compilation failed' }
}
$localDll = Join-Path $output 'OptiScaler.dll'
Copy-Item -LiteralPath $dll -Destination $localDll
if ((Get-FileHash -LiteralPath $localDll).Hash -ne $dllSha) { throw 'Snapshot hash mismatch' }
if (!$ModAsi) { $ModAsi = Join-Path (Split-Path -Parent $dll) 'F6Mod.asi' }
$asiSha = if (Test-Path -LiteralPath $ModAsi -PathType Leaf) {
    (Get-FileHash -LiteralPath $ModAsi).Hash
}
$primaryIni = Join-Path $assetsPath 'Robin•Summeretto_SFW.ini'
$namespace = [IO.Path]::GetRelativePath((Split-Path -Parent $hostRoot), $primaryIni).ToLowerInvariant()
$inputHashes = @(Get-FileHash -LiteralPath @($primaryIni, $hostRoot, (Join-Path $assetsPath 'Robin•SummerettoBodyCMaterialMap.dds')))
$preset = [ordered]@{
    fullsuit=1; socks=1; cuffs=1; skirt=1; skirthem=1; belt=1; sleeves=1; navelpiercing=1
    legringl=1; legringr=1; armstraps=2
}

$cases = @()
if ($MaterialHost) {
    $cases += [pscustomobject]@{Name='ordinary'; Host=$MaterialHost; Mode='ordinary5'; Expected=12; UpdatePolicy=-1}
    $cases += [pscustomobject]@{Name='stripped'; Host=$MaterialHost; Mode='stripped5'; Expected=12; UpdatePolicy=-1}
}
if ($ComparisonDdsHost) {
    $cases += [pscustomobject]@{Name='comparison-dds'; Host=$ComparisonDdsHost; Mode='stripped5'; Expected=2; UpdatePolicy=-1}
}
if ($MutationHost) {
    $cases += [pscustomobject]@{Name='mutation'; Host=$MutationHost; Mode=$MutationDriver; Expected=1; UpdatePolicy=0}
    $cases += [pscustomobject]@{Name='update-policy-refusal'; Host=$MutationHost; Mode=$MutationDriver; Expected=1; UpdatePolicy=1}
}

$results = foreach ($case in $cases) {
    $path = Join-Path $output $case.Name
    $null = [IO.Directory]::CreateDirectory($path)
    $null = New-Item -ItemType HardLink -Path (Join-Path $path 'OptiScaler.dll') -Target $localDll
    if ($asiSha) {
        $asi = Join-Path $path 'F6Mod.asi'
        Copy-Item -LiteralPath $ModAsi -Destination $asi
        if ((Get-FileHash -LiteralPath $asi).Hash -ne $asiSha) { throw 'Fixture ASI hash mismatch' }
    }
    $exe = Join-Path $path 'StarRail.exe'
    Copy-Item -LiteralPath $case.Host -Destination $exe
    $hostSha = (Get-FileHash -LiteralPath $exe).Hash
    if ($hostSha -ne (Get-FileHash -LiteralPath $case.Host).Hash) { throw 'Fixture host hash mismatch' }
    $mutationCase = $case.UpdatePolicy -ge 0
    $runIni = $assetsPath
    $runHost = $hostRoot
    $runMods = $modsRoot
    if ($mutationCase) {
        $runMods = Join-Path $path 'Mods'
        $runIni = Join-Path $runMods 'MaterialFixture'
        $runHost = Join-Path $path 'fixture-host.ini'
    } else {
        $localData = Join-Path $path 'fixture-local-data/HoYoShadeHub/F6/GIMI/StarRail'
        $null = [IO.Directory]::CreateDirectory($localData)
        $state = @('; F6 GIMI independent persistent state v1', '[F6.GIMI.Persistent.v1]') + @(foreach ($key in $preset.Keys) {
            '$\{0}\{1} = {2}' -f $namespace, $key, $preset[$key]
        }) + '[F6.GIMI.Commit.v1]'
        $state | Set-Content -LiteralPath (Join-Path $localData 'persist-v1.ini') -Encoding utf8NoBOM
    }
    @"
[Upscalers]
Dx11Upscaler=dlss_12
[GIMI]
Enabled=true
Ini=$runIni
Component=
Trigger=ps
HostRoot=$runHost
ModsRoot=$runMods
Libraries=
[TAA]
Mode=Discover
Profile=auto
[Libraries]
OptiDllPath=$path
NvngxDlssPath=$path
[FrameGen]
Enabled=false
External=false
FGInput=nofg
FGOutput=nofg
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
Path=$path/plugins
LoadAsiPlugins=false
[Spoofing]
DxgiFactoryWrapping=false
[Log]
LogToFile=true
LogToConsole=false
LogLevel=1
LogAsync=false
LogFileName=./OptiScaler.log
"@ | Set-Content -LiteralPath (Join-Path $path 'OptiScaler.ini') -Encoding utf8NoBOM
    $stdoutPath = Join-Path $path 'stdout.log'
    $stderrPath = Join-Path $path 'stderr.log'
    $arguments = @('f6', ('"{0}"' -f $assetsPath), $case.Mode)
    if ($mutationCase) { $arguments += @($case.UpdatePolicy, $MutationExpectation) }
    $process = Start-Process -FilePath $exe -ArgumentList $arguments `
        -WorkingDirectory $path -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdoutPath -RedirectStandardError $stderrPath
    $null = $process.Handle
    $finished = $process.WaitForExit(60000)
    if (!$finished) { $process.Kill(); $process.WaitForExit() }
    $stdout = [IO.File]::ReadAllText($stdoutPath)
    $stderr = [IO.File]::ReadAllText($stderrPath)
    $loaded = $stdout.IndexOf(('loaded={0}' -f (Join-Path $path 'OptiScaler.dll')), [StringComparison]::OrdinalIgnoreCase) -ge 0
    $snapshotVerified = (Get-FileHash -LiteralPath (Join-Path $path 'OptiScaler.dll')).Hash -eq $dllSha
    $material = [regex]::Matches($stdout, '(?m)^\S+ part=[A-D] .*? diffs=0 isolatedCoverage=[1-9]\d* observedCoverage=[1-9]\d* materialControl=[1-9]\d* restore=1\s*$').Count
    $uv = [regex]::Matches($stdout, '(?m)^uv-check .*? diffs=0 ownershipControl=[1-9]\d* channelControl=\d+ coverageDiff=0 restore=1\s*$').Count
    $comparison = [regex]::Matches($stdout, '(?m)^comparison DDS control t0 uv=\d coverage=0 restore=1\s*$').Count
    $mutation = [regex]::Matches($stdout, '(?m)^SRMI material mutation completed\s*$').Count
    $runtime = Join-Path $path 'OptiScaler.log'
    $comparisonRefusal = $false
    $policyRefusal = $case.Name -eq 'update-policy-refusal' -and $stderr.Contains('F6 host requires rendering.track_texture_updates=0')
    $contended = [regex]::Match($stdout, '(?m)^contended-update: (qualified-packet|original-fallback) physical=(\d+) mi=(\d+) execute=(\d+) prepare=(\d+) action=(\d+)\s*$')
    $outcome = if ($contended.Success) { $contended.Groups[1].Value }
    $execution = if ($contended.Success) { [int]$contended.Groups[4].Value }
    $prepare = if ($contended.Success) { [int]$contended.Groups[5].Value }
    $firstLoss = $false
    $firstLossDraw = $null
    if ($case.Name -eq 'comparison-dds' -and (Test-Path -LiteralPath $runtime)) {
        $comparisonRefusal = [IO.File]::ReadAllText($runtime) -match 'stage=executor error=\d+ slot=0 reason=pixel-comparison-resource-format detail=99\b'
    }
    if ($mutationCase -and (Test-Path -LiteralPath $runtime)) {
        $trace = [IO.File]::ReadAllText($runtime)
        $firstLoss = $trace -match ('MI selected binding refused: pid={0} [^\r\n]+\bdraw=(\d+)[^\r\n]+\bconsumed=false\b[^\r\n]+\bslot=ps-t4 reason=check-metadata-provider\b' -f $process.Id)
        if ($firstLoss) {
            $firstLossDraw = $Matches[1]
            $firstLoss = $trace -match ('MI shader resource check refused: pid={0} [^\r\n]+\bdraw={1} slot=ps-t4 [^\r\n]+\bsrvFormat=29 [^\r\n]+\bmapped=false coverageUnknown=true creationHashKnown=true\b' -f $process.Id,$firstLossDraw)
        }
    }
    $matched = if ($case.Name -eq 'comparison-dds') {
        if ($comparisonRefusal) { $comparison } else { 0 }
    } elseif ($case.Name -eq 'update-policy-refusal') {
        [int]$policyRefusal
    } elseif ($mutationCase) {
        if (($outcome -eq 'original-fallback' -and $prepare -eq 5) -or
            ($outcome -eq 'qualified-packet' -and $prepare -eq 0 -and !$firstLoss)) { $mutation } else { 0 }
    } else {
        [Math]::Min($material, $uv)
    }
    $exitExpected = if ($case.Name -eq 'update-policy-refusal') { 1 } else { 0 }
    [pscustomobject]@{
        Name=$case.Name; Pid=$process.Id; ExitCode=$process.ExitCode; Finished=$finished; LoadedPathVerified=$loaded; SnapshotVerified=$snapshotVerified
        HostSha256=$hostSha; Driver=if ($mutationCase) { $MutationDriver } else {'hardware'}
        TrackTextureUpdates=$case.UpdatePolicy; PolicyRefused=$policyRefusal; FirstLoss=$firstLoss; FirstLossDraw=$firstLossDraw
        MutationOutcome=$outcome; MutationExecution=$execution; MutationPrepare=$prepare
        MaterialMatches=$material; UvMatches=$uv; ComparisonControls=$comparison; ComparisonFormatRefusal=$comparisonRefusal
        Matched=$matched; Expected=$case.Expected; Passed=$finished -and $loaded -and $snapshotVerified -and ($process.ExitCode -eq $exitExpected) -and ($matched -eq $case.Expected)
        Stdout=$stdoutPath; Stderr=$stderrPath; RuntimeLog=$runtime
    }
}

$receipt = [pscustomobject]@{
    Utc=[DateTime]::UtcNow; Artifact=$dll; Sha256=$dllSha; F6ModSha256=$asiSha; RealGame=$false
    Assets=$assetsPath; GimiHostRoot=$hostRoot; GimiModsRoot=$modsRoot; InputHashes=$inputHashes; FixturePreset=$preset; Cases=$results
}
$receipt | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
$results | Format-Table Name,ExitCode,MaterialMatches,UvMatches,ComparisonControls,Matched,Expected,Passed
if ($results.Where({ !$_.Passed }).Count) { throw "SRMI material control failed: $output" }
