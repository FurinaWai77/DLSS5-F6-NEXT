#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$CandidateSourceRoot,
    [string]$CandidateCso,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat',
    [string]$Python = 'python'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($CandidateCso -and !$CandidateSourceRoot) { throw '-CandidateCso requires -CandidateSourceRoot' }
$DevCmd = (Resolve-Path -LiteralPath $DevCmd).Path
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$frozen = Join-Path $root 'build/zzz-reshade-58084'
$baselineSource = Join-Path $frozen 'src/OptiScaler'
$baselineDll = Join-Path $frozen 'ab-10359A561706/OptiScaler.dll'
$baselineCso = Join-Path $frozen 'nr-algorithm-validation/genshin.cso'
$output = Join-Path $root ('build/nr-stairs-62212/replay-' + [Guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($output)
Write-Output "Artifacts: $output"
$scorer = Join-Path $PSScriptRoot 'score_nr_stairs.py'
$replay = Join-Path $PSScriptRoot 'NrStairsReplay.cpp'
$timings = [ordered]@{}

function Get-Identity([string]$Source, [string[]]$IdentityArgs) {
    $result = & $Python $scorer identify $Source @IdentityArgs
    if ($LASTEXITCODE -ne 0) { throw "Could not bind endpoint identity: $Source" }
    $result | Out-String | ConvertFrom-Json -AsHashtable
}

function Invoke-Replay([string]$Name, [string]$Source, [string[]]$IdentityArgs, [string[]]$Modes) {
    $run = Join-Path $output $Name
    $null = [IO.Directory]::CreateDirectory($run)
    $before = Get-Identity $Source $IdentityArgs | ConvertTo-Json
    $exe = Join-Path $run 'NrStairsReplay.exe'
    $command = 'call "{0}" -no_logo -arch=x64 -host_arch=x64 >nul && cl /nologo /std:c++20 /W4 /WX /EHsc /O2 /utf-8 /DNOMINMAX /I"{1}" /Fo:"{2}" /Fe:"{3}" "{4}" d3d12.lib dxgi.lib' -f `
        $DevCmd, $Source, (Join-Path $run 'NrStairsReplay.obj'), $exe, $replay
    Push-Location -LiteralPath $run
    try {
        & cmd.exe /d /s /c $command *> 'compile.log'
        if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath 'compile.log'; throw "Compile failed: $Name" }
        foreach ($mode in $Modes) {
            $modeDir = Join-Path $run $mode
            $null = [IO.Directory]::CreateDirectory($modeDir)
            $stderr = Join-Path $modeDir 'warp.stderr.txt'
            $wall = [Diagnostics.Stopwatch]::StartNew()
            $process = Start-Process -FilePath $exe -ArgumentList $mode -WorkingDirectory $modeDir -WindowStyle Hidden -PassThru `
                -RedirectStandardOutput (Join-Path $modeDir 'warp.stdout.txt') -RedirectStandardError $stderr
            try {
                if (!$process.WaitForExit(60000)) {
                    $process.Kill()
                    $null = $process.WaitForExit(1000)
                    throw "WARP replay timeout: $Name/$mode"
                }
                if ($process.ExitCode -ne 0) {
                    Get-Content -LiteralPath $stderr
                    throw "WARP replay failed: $Name/$mode"
                }
            } finally { $process.Dispose() }
            $timings["$Name/$mode"] = $wall.ElapsedMilliseconds
        }
    } finally { Pop-Location }
    $after = Get-Identity $Source $IdentityArgs | ConvertTo-Json
    if ($after -cne $before) { throw "Endpoint inputs changed during replay: $Name" }
    $before | Set-Content -LiteralPath (Join-Path $run 'identity.json')
    $run
}

$testSources = Get-FileHash -LiteralPath $replay, $scorer, $PSCommandPath
$baseline = Invoke-Replay 'baseline' $baselineSource @('--dll', $baselineDll, '--cso', $baselineCso) @('A')
$scoreArgs = @((Join-Path $baseline 'A'), $output)
if ($CandidateSourceRoot) {
    $candidateSource = (Resolve-Path -LiteralPath $CandidateSourceRoot).Path
    $identityArgs = if ($CandidateCso) { @('--cso', (Resolve-Path -LiteralPath $CandidateCso).Path) } else { @() }
    $candidate = Invoke-Replay 'candidate' $candidateSource $identityArgs @('A', 'B')
    $scoreArgs += @('--candidate-a', (Join-Path $candidate 'A'), '--candidate-b', (Join-Path $candidate 'B'))
}
if (Compare-Object $testSources (Get-FileHash -LiteralPath $replay, $scorer, $PSCommandPath) -Property Path, Hash) {
    throw 'Shared test sources changed during replay'
}
$testSources | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'test-sources.json')
$timings | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'warp-process-wall-ms.json')
& $Python $scorer score @scoreArgs
if ($LASTEXITCODE -ne 0) { throw 'WARP replay scoring failed' }
