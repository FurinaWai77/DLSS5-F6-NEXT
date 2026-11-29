#requires -Version 7.0

<#
.SYNOPSIS
Checks OptiScaler C++ syntax or reports why the F6 build is blocked.

.DESCRIPTION
No build variant is admitted. The current link emits OptiScaler.dll in the
repository by default. Output, intermediate, and SDK path overrides do not
verify the complete write set, and a hosted Neo cache hit does not verify it
either. Use -WhatIf for the preflight result without running a build, or
Get-Help and -? for read-only help.

.PARAMETER CheckSources
Checks one to eight OptiScaler .cpp files with x64 CL /Zs and no PCH. Paths
are absolute or relative to the repository root. Uses standard Release x64
defines and includes read directly from the project, not imported MSBuild
settings. This can expose include-order issues hidden by PCH and does not
verify linking. Cannot be combined with build options, including -WhatIf.

.EXAMPLE
./build.ps1 -CheckSources OptiScaler/Config.cpp,OptiScaler/menu/menu_common.cpp

.PARAMETER WhatIf
Reports the blocked preflight result without inspecting or writing build paths,
changing the environment, or launching tools. Exits successfully as a report,
not as build approval.

.NOTES
To reopen only standard Release x64, pin the toolchain, effective MSBuild
imports and environment. Verify writes from the main and nested F6Mod builds,
including events, dependency copies, downloads and tool scratch. Link restricted
outputs directly into an explicitly selected fresh slot under the approved
F6-ASI/Lib root. Validate all path components against reparse points and enforce
exclusive reservation, free space and the two-version/SHA256 quota before build
writes. Refuse existing targets; do not clean Lib or use the repo or temp as
staging. Keep unrestricted scratch on D:. Continue to deny unverified variants,
including hosted Neo with its separate archive, patch and shader generation.
#>
[CmdletBinding(DefaultParameterSetName = 'Build')]
param(
    [Parameter(ParameterSetName = 'Build')]
    [switch]$Clean,
    [Parameter(ParameterSetName = 'Build')]
    [switch]$Relink,
    [Parameter(ParameterSetName = 'Build')]
    [ValidateRange(1, 64)]
    [int]$Jobs = [Math]::Min(8, [Environment]::ProcessorCount),
    [Parameter(ParameterSetName = 'Build')]
    [string]$IntermediateRoot,
    [Parameter(ParameterSetName = 'Build')]
    [string]$OutputRoot,
    [Parameter(ParameterSetName = 'Build')]
    [string]$DirectStorageSdkRoot,
    [Parameter(ParameterSetName = 'Build')]
    [string]$NeoBridgeRoot,
    [Parameter(ParameterSetName = 'Build')]
    [switch]$WhatIf,
    [Parameter(Mandatory, ParameterSetName = 'Check')]
    [ValidateCount(1, 8)]
    [ValidateNotNullOrEmpty()]
    [string[]]$CheckSources
)

if ($PSCmdlet.ParameterSetName -eq 'Check') {
    & "$PSScriptRoot/tools/Check-F6Sources.ps1" -Sources $CheckSources
    return
}

$preflightFailure = @'
F6 build preflight denied: Release x64 links restricted OptiScaler.dll to build/out by default, and no build variant has a verified write set. Clean, relink, hosted Neo, and path overrides do not bypass this block. No build or cleanup was started. See Get-Help ./build.ps1 -Full for the requirements to re-enable a release.
'@
if ($WhatIf) { return $preflightFailure }
throw $preflightFailure

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$root = $PSScriptRoot
$build = Join-Path $root 'build'
if ($NeoBridgeRoot) { $build = Join-Path $build 'hosted-neo' }
if ($OutputRoot) { $build = [IO.Path]::GetFullPath($OutputRoot) }
$intermediate = $build
if (![string]::IsNullOrWhiteSpace($IntermediateRoot)) {
    $flavor = if ($NeoBridgeRoot) { 'hosted-neo' } else { 'standard' }
    $intermediate = Join-Path ([IO.Path]::GetFullPath($IntermediateRoot)) $flavor
}
$objDir = Join-Path $intermediate 'obj'
$outDir = Join-Path $build 'out'
$tempDir = Join-Path $intermediate 'temp'
$log = Join-Path $build 'msbuild.log'
$msbuild = 'D:/VS2022BuildTools/MSBuild/Current/Bin/amd64/MSBuild.exe'
$project = Join-Path $root 'OptiScaler/OptiScaler.vcxproj'
$artifact = Join-Path $outDir 'OptiScaler.dll'
$modArtifact = Join-Path $outDir 'F6Mod.asi'

foreach ($required in @($project, (Join-Path $root 'external'), $msbuild)) {
    if (!(Test-Path -LiteralPath $required)) { throw "Missing required path: $required" }
}

if ($Clean) {
    # These are the selected absolute intermediate folders and build output.
    foreach ($directory in @($objDir, $outDir, $tempDir)) {
        if (Test-Path -LiteralPath $directory) {
            $item = Get-Item -LiteralPath $directory -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Refusing to clean a linked build directory: $directory"
            }
            Remove-Item -LiteralPath $item.FullName -Recurse -Force
        }
    }
}
foreach ($directory in @($objDir, $outDir, $tempDir)) {
    $null = [IO.Directory]::CreateDirectory($directory)
}

$savedEnvironment = @{}
foreach ($name in @('TEMP', 'TMP', '_CL_', 'VSLANG')) {
    $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
$savedEncoding = [Console]::OutputEncoding
$buildExit = -1
$timer = [Diagnostics.Stopwatch]::StartNew()
try {
    $env:TEMP = $tempDir
    $env:TMP = $tempDir
    $env:_CL_ = "/MP$Jobs /FS"
    # English native diagnostics avoid GBK/UTF-8 decoding mismatches. The file
    # logger writes UTF-8 directly, independently of shell console decoding.
    $env:VSLANG = '1033'
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $buildArguments = @(
        $project,
        '/nologo', '/t:Build', '/p:Configuration=Release', '/p:Platform=x64',
        '/m:1', '/verbosity:minimal',
        "/p:SolutionDir=$root/", "/p:IntDir=$objDir/", "/p:OutDir=$outDir/",
        '/p:PostBuildEventUseInBuild=false',
        '/fileLogger', "/fileLoggerParameters:LogFile=$log;Verbosity=normal;Encoding=UTF-8"
    )
    if ($Relink) { $buildArguments += '/p:Link_MinimalRebuildFromTracking=false' }
    if ($NeoBridgeRoot) {
        $source = & "$root/tools/Prepare-F6Neo.ps1" -Repository $NeoBridgeRoot -BuildDirectory $build
        $buildArguments += "/p:F6NeoSource=$source"
    }
    if ($DirectStorageSdkRoot) {
        $storageHeaders = Join-Path ([IO.Path]::GetFullPath($DirectStorageSdkRoot)) 'native/include'
        if (!(Test-Path -LiteralPath (Join-Path $storageHeaders 'dstorage.h') -PathType Leaf)) { throw 'DirectStorage SDK 1.3: native/include/dstorage.h not found' }
        $buildArguments += "/p:MiDirectStorageInclude=$storageHeaders"
    }
    Write-Host "Building Release x64 with $Jobs compiler workers"
    Push-Location -LiteralPath $root
    try {
        & $msbuild @buildArguments
        $buildExit = $LASTEXITCODE
    } finally {
        Pop-Location
    }
} finally {
    $timer.Stop()
    foreach ($name in $savedEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process')
    }
    [Console]::OutputEncoding = $savedEncoding
}

Write-Host ("MSBuild exit {0} after {1:hh\:mm\:ss}" -f $buildExit, $timer.Elapsed)
if ($buildExit -ne 0) { exit $buildExit }
if (!(Test-Path -LiteralPath $artifact -PathType Leaf)) {
    throw "Build reported success but the DLL is missing: $artifact"
}
if (!(Test-Path -LiteralPath $modArtifact -PathType Leaf)) {
    throw "Build reported success but the Mod ASI is missing: $modArtifact"
}
$dll = Get-Item -LiteralPath $artifact
$newerLinkInputs = @(Get-ChildItem -LiteralPath $objDir -File |
    Where-Object { $_.Extension -in '.obj', '.res' -and $_.LastWriteTimeUtc -gt $dll.LastWriteTimeUtc })
if ($newerLinkInputs.Count -gt 0) {
    throw "The DLL predates $($newerLinkInputs.Count) compiled link inputs. Run again with -Relink to refresh linker tracking."
}
Write-Host "Artifact: $($dll.FullName)"
Write-Host "  size: $($dll.Length) bytes"
Write-Host "  mtime UTC: $($dll.LastWriteTimeUtc.ToString('O'))"
Write-Host "Artifact: $modArtifact"
Write-Host "Log: $log"
exit 0
