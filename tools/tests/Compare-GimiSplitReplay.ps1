#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputRoot,
    [string]$ModelFixture = 'build/gs10112-walk/mod',
    [string]$ControlFixture = 'build/v53-mi-asi/final-genshin',
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][string]$ExpectedDll,
    [string]$Asi,
    [string]$ExpectedAsi,
    [string]$CoreDirectory,
    [string]$ReplayHost,
    [string]$ExpectedHost,
    [ValidateSet('vodyanitsa-package-outfit-model','vodyanitsa-package-pair','disabled','package-unrelated-draw')]
    [string[]]$Cases = @('vodyanitsa-package-outfit-model','vodyanitsa-package-pair','disabled','package-unrelated-draw'),
    [ValidateSet('before','after')][string]$CreationWindow
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$model = Get-Item -LiteralPath $ModelFixture
$control = Get-Item -LiteralPath $ControlFixture
$output = [IO.Path]::GetFullPath($OutputRoot)
if (Test-Path -LiteralPath $output) { throw "Refusing to reuse a replay directory: $output" }
function Assert-Hash([string]$File, [string]$Expected) {
    if (!$Expected -or (Get-FileHash -LiteralPath $File).Hash -ne $Expected) { throw "Unexpected input: $File" }
}
$manifest = Get-Content -Raw -LiteralPath (Join-Path $model 'results.json') | ConvertFrom-Json
$hostFile = Join-Path $model 'MiRasterHost.exe'
$hostHash = '90E248193503C3275A25FBEB8A1F11DD447C4FC66C9265CE45960CFE3F2CCC6B'
if ([bool]$ReplayHost -ne [bool]$ExpectedHost) { throw 'An alternate fixture host requires its expected hash' }
if ($ReplayHost) { $hostFile=$ReplayHost; $hostHash=$ExpectedHost }
if ($CreationWindow -and (!$ReplayHost -or $Cases.Count -ne 1 -or $Cases[0] -ne 'package-unrelated-draw')) { throw 'CreationWindow requires the timing-enabled host and visibility case' }
Assert-Hash $hostFile $hostHash
Assert-Hash $Artifact $ExpectedDll
if ([bool]$Asi -ne [bool]$ExpectedAsi) { throw 'An ASI and its expected hash must be supplied together' }
if ($Asi) { Assert-Hash $Asi $ExpectedAsi }
foreach ($inputFile in $manifest.AuthenticModInputs) { Assert-Hash $inputFile.Path $inputFile.SHA256 }
$inputHashes = @{}
foreach ($inputFile in $manifest.AuthenticModInputs) { $inputHashes[[IO.Path]::GetFileName($inputFile.Path)] = $inputFile.SHA256 }
$null = [IO.Directory]::CreateDirectory($output)
$results = foreach ($case in $Cases) {
    $realPackage = $case.StartsWith('vodyanitsa-')
    $template = Join-Path $(if ($realPackage) { $model } else { $control }) "native-$case"
    $caseDir = Join-Path $output "native-$case"
    $null = [IO.Directory]::CreateDirectory($caseDir)
    foreach ($file in Get-ChildItem -LiteralPath $template -File) {
        if ($file.Extension -notin '.ib','.buf','.dds','.ini' -or $file.Name -eq 'OptiScaler.ini') { continue }
        if ($realPackage) { Assert-Hash $file.FullName $inputHashes[$file.Name] }
        Copy-Item -LiteralPath $file.FullName -Destination $caseDir
    }
    if (Test-Path -LiteralPath "$template/Mods") { Copy-Item -LiteralPath "$template/Mods" -Destination $caseDir -Recurse }
    $settings = [IO.File]::ReadAllText("$template/OptiScaler.ini").Replace($template,$caseDir)
    if ($CoreDirectory -and $realPackage) {
        $core = Get-Item -LiteralPath $CoreDirectory
        $coreTarget = Join-Path $caseDir 'MiCore/GIMI'
        $null = [IO.Directory]::CreateDirectory($coreTarget)
        Copy-Item -LiteralPath (Join-Path $core 'd3dx.ini'),(Join-Path $core 'Core') -Destination $coreTarget -Recurse
        $settings = [regex]::Replace($settings,'(?m)^HostRoot=[^\r\n]*',"HostRoot=$coreTarget\d3dx.ini")
    }
    [IO.File]::WriteAllText("$caseDir/OptiScaler.ini",$settings)
    Copy-Item -LiteralPath $Artifact -Destination "$caseDir/OptiScaler.dll"
    Copy-Item -LiteralPath $hostFile -Destination "$caseDir/YuanShen.exe"
    if ($Asi) { Copy-Item -LiteralPath $Asi -Destination "$caseDir/F6Mod.asi"; Assert-Hash "$caseDir/F6Mod.asi" $ExpectedAsi }
    Assert-Hash "$caseDir/OptiScaler.dll" $ExpectedDll
    Assert-Hash "$caseDir/YuanShen.exe" $hostHash
    $arguments = @($case,'native')
    if ($CreationWindow) { $arguments += "create-$CreationWindow-capture" }
    $process = Start-Process -FilePath "$caseDir/YuanShen.exe" -ArgumentList $arguments -WorkingDirectory $caseDir -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseDir/stdout.log" -RedirectStandardError "$caseDir/stderr.log"
    $null = $process.Handle
    $timedOut = !$process.WaitForExit(45000)
    if ($timedOut) { $process.Kill(); $process.WaitForExit() }
    $stdout = [IO.File]::ReadAllText("$caseDir/stdout.log")
    $passed = !$timedOut -and $process.ExitCode -eq 0 -and $stdout.Contains("loaded=$caseDir\OptiScaler.dll") -and $stdout.Contains("PASS MI raster mode=$case route=native frames=4 pid=$($process.Id)")
    [pscustomobject]@{ Case=$case; Args=$arguments; Pid=$process.Id; Exit=$process.ExitCode; TimedOut=$timedOut; Passed=$passed; Directory=$caseDir }
}
$receipt = [ordered]@{ Utc=[datetime]::UtcNow; RealGame=$false; Host=$hostHash; Dll=$ExpectedDll; Asi=$ExpectedAsi; CoreDirectory=$CoreDirectory; Sources=$manifest.AuthenticModInputs; Results=$results }
$receipt | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath "$output/replay.json" -Encoding utf8NoBOM
$results | Format-Table Case,Pid,Exit,TimedOut,Passed
if ($results.Passed -contains $false) { exit 1 }
