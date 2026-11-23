#requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='Start')]
param(
    [Parameter(Mandatory,ParameterSetName='Start')][switch]$Start,
    [Parameter(Mandatory,ParameterSetName='Stop')][switch]$Stop,
    [Parameter(Mandatory)][string]$OutputRoot,
    [Parameter(Mandatory,ParameterSetName='Start')][ValidateSet('Genshin','StarRail','ZZZ')][string]$Game,
    [Parameter(Mandatory,ParameterSetName='Start')][ValidateSet('Unmodified','BaselineNoMod','CandidateNoMod','BaselineMod','CandidateMod','BackgroundDds','DirectStorage')][string]$Scenario,
    [Parameter(Mandatory,ParameterSetName='Start')][ValidateSet('Cold','Warm','Traversal')][string]$Phase,
    [Parameter(Mandatory,ParameterSetName='Start')][string]$Route,
    [Parameter(ParameterSetName='Start')][string]$Artifact,
    [Parameter(ParameterSetName='Start')][string]$Bridge,
    [Parameter(ParameterSetName='Stop')][int]$GamePid,
    [Parameter(ParameterSetName='Stop')][string]$ClosedLog
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$false
$root=[IO.Path]::GetFullPath($OutputRoot)
$receipt=Join-Path $root 'trace.json'
$etl=Join-Path $root 'texture-route.etl'

if($Start){
    if(Test-Path -LiteralPath $root){throw 'Choose a new trace directory for each run'}
    if($Scenario -ne 'Unmodified' -and !$Artifact){throw 'Pass the exact F6 DLL used for this scenario'}
    $session='F6Texture-'+[guid]::NewGuid().ToString('N')
    $details=[ordered]@{schema=2;game=$Game;scenario=$Scenario;phase=$Phase;route=$Route;wprInstance=$session;status='starting';
        identities=@(foreach($candidate in @($Artifact,$Bridge)){
            if($candidate){$hash=Get-FileHash -LiteralPath $candidate -Algorithm SHA256; @{path=$hash.Path;sha256=$hash.Hash}}
        }); loadedIdentityVerified=$false; timingsMeasured=$false}
    $null=[IO.Directory]::CreateDirectory($root)
    $details | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receipt -Encoding utf8NoBOM
    $output=& wpr.exe -start CPU -start FileIO -start DiskIO -start GPU -filemode -recordtempto $root -instancename $session 2>&1
    if($LASTEXITCODE){
        $details.status='startFailed'
        $details.error=($output -join "`n")
        $details | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receipt -Encoding utf8NoBOM
        throw "WPR could not start (ETW may need administrator rights or a recording may already exist): $output"
    }
    $details.status='recording'
    $details.startUtc=[DateTimeOffset]::UtcNow.ToString('O')
    $details | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receipt -Encoding utf8NoBOM
    Write-Output 'Recording; manually run the fixed route, then call -Stop with this OutputRoot.'
}else{
    if(!(Test-Path -LiteralPath $receipt) -or (Test-Path -LiteralPath $etl)){
        throw 'No unfinished recording from this tool at the selected root'
    }
    $details=Get-Content -LiteralPath $receipt -Raw | ConvertFrom-Json -AsHashtable
    if($details.schema -ne 2 -or $details.status -ne 'recording' -or $details.wprInstance -notmatch '^F6Texture-[0-9a-f]{32}$'){
        throw 'No unfinished named recording from this tool at the selected root'
    }
    if($ClosedLog){$identity=Get-FileHash -LiteralPath $ClosedLog -Algorithm SHA256; $details.closedLog=@{path=$identity.Path;sha256=$identity.Hash}}
    if($GamePid -gt 0){$details.reportedGamePid=$GamePid}
    $details.wprStatus=((& wpr.exe -status collectors -instancename $details.wprInstance 2>&1) -join "`n")
    $output=& wpr.exe -stop $etl "F6 $($details.game) $($details.scenario) $($details.phase)" -skipPdbGen -instancename $details.wprInstance 2>&1
    if($LASTEXITCODE -or !(Test-Path -LiteralPath $etl)){throw "WPR did not produce a trace: $output"}
    $details.stopUtc=[DateTimeOffset]::UtcNow.ToString('O')
    $details.status='recorded'
    $details.trace=$etl
    $details | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receipt -Encoding utf8NoBOM
    Write-Output $etl
}
