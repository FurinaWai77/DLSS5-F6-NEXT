#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][string]$DlssRuntime,
    [Parameter(Mandatory)][string]$NrModel,
    [Parameter(Mandatory)][string]$NrForwarder,
    [Parameter(Mandatory)][string]$PixelInput,
    [Parameter(Mandatory)][string]$OutputRoot
)
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$output=[IO.Path]::GetFullPath($OutputRoot)
$runtime=Join-Path $output 'runtime'
$null=[IO.Directory]::CreateDirectory($runtime)
$inputs=@(@($NrModel,'nvngx_dlssnr.dll'),@($NrForwarder,'nvngx.dll_dlssnr.dll'))
foreach($entry in $inputs) {
    $source=(Get-Item -LiteralPath $entry[0]).FullName
    $target=Join-Path $runtime $entry[1]
    if(!(Test-Path -LiteralPath $target)) {$null=New-Item -ItemType HardLink -Path $target -Target $source}
    if((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $source).Hash) {throw 'Fixture runtime identity mismatch'}
}
$artifactHash=(Get-FileHash -LiteralPath $Artifact).Hash
$plan=@(@{Mask=$true;Values=@(1..20)},@{Mask=$false;Values=@(1,2,5,10,20)})
$receipts=@()
foreach($group in $plan) {
    foreach($value in $group.Values) {
        if((Get-FileHash -LiteralPath $Artifact).Hash -ne $artifactHash) {throw 'Artifact changed during skin sweep'}
        $maskName=if($group.Mask){'on'}else{'off'}
        $name="mask-$maskName-$value"
        $path=Join-Path $output $name
        & (Join-Path $PSScriptRoot 'Test-TaaHook.ps1') -Artifact $Artifact -DlssRuntime $DlssRuntime `
            -NrRuntimeDirectory $runtime -Backend dlss_12 -Cases pixel-source-nr -ModelPixelInput $PixelInput `
            -ModelSkinStructure $value -ModelAutoMask $group.Mask -OutputRoot $path *> (Join-Path $output "$name.log")
        if(!$?) {throw "Skin sweep failed: $name"}
        $receipt=Get-Content -LiteralPath (Join-Path $path 'pixel-source-nr/receipt.json') -Raw | ConvertFrom-Json
        if(!$receipt.Pass) {throw "Skin sweep receipt failed: $name"}
        $receipts+=[pscustomobject]@{Value=$value;AutoMask=$group.Mask;Path=$receipt.Path;ArtifactSHA256=$artifactHash;PID=$receipt.PID;Pass=$receipt.Pass}
        Write-Output "Completed model skin=$value AutoMask=$($group.Mask), actual parameter readback and full pixels saved"
    }
}
$receipts | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $output 'sweep-receipts.json') -Encoding utf8
