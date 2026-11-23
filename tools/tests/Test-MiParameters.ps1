#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$OutputRoot,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{Join-Path $root 'build/mi-parameter-tests'}
$null=[IO.Directory]::CreateDirectory($output)
$exe=Join-Path $output 'MiParameters.exe'
$sources=@('tests/parameter_pages.cpp','GimiConfig.cpp','GimiHostConfig.cpp','GimiPlan.cpp',
    'GimiCommands.cpp','GimiResources.cpp','GimiFormats.cpp','GimiIdentity.cpp','GimiDds.cpp','GimiDebugOverlay.cpp') |
    ForEach-Object { '"{0}/OptiScaler/mods/gimi/{1}"' -f $root,$_ }
# C4389 is retained in the existing authenticated overlay source comparator.
$command='call "{0}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /wd4389 /O2 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I"{1}/OptiScaler" /I"{1}/OptiScaler/include" /Fe:"{2}" /Fo:"{3}/" {4} /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib' -f $DevCmd,$root,$exe,$output,($sources -join ' ')
& cmd.exe /d /s /c $command *> (Join-Path $output 'compile.log')
if($LASTEXITCODE -ne 0){Get-Content -LiteralPath (Join-Path $output 'compile.log') -Tail 30;throw 'MI parameter fixture compilation failed'}
$results=@()
foreach($driver in @('warp','hardware')){
    $case=Join-Path $output $driver
    $null=[IO.Directory]::CreateDirectory($case)
    $process=Start-Process -FilePath $exe -ArgumentList @($driver) -WorkingDirectory $case -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput (Join-Path $case 'stdout.log') -RedirectStandardError (Join-Path $case 'stderr.log')
    $null=$process.Handle
    $finished=$process.WaitForExit(60000)
    if(!$finished){$process.Kill();$process.WaitForExit()}
    $stdout=[IO.File]::ReadAllText((Join-Path $case 'stdout.log'))
    $passed=$finished -and $process.ExitCode -eq 0 -and $stdout.Contains("PASS MI parameter versions driver=$driver images=4100 batches=65")
    $results+=[pscustomobject]@{Driver=$driver;Passed=$passed;Pid=$process.Id;ExitCode=$process.ExitCode;TimedOut=!$finished;Output=$stdout.Trim();Directory=$case}
    Write-Output "$driver passed=$passed $($stdout.Trim())"
}
[pscustomobject]@{Utc=[DateTime]::UtcNow.ToString('O');ProductionSource=$root;HostSha256=(Get-FileHash -LiteralPath $exe).Hash;
    ActualDll=$false;RealGame=$false;Cases=$results} | ConvertTo-Json -Depth 6 |
    Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8NoBOM
if(@($results | Where-Object{!$_.Passed}).Count){throw 'MI parameter GPU fixture failed'}
