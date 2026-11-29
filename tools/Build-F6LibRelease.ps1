#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('^Candidate-[0-9a-fA-F]{8}$')]
    [string]$Candidate,
    [ValidateRange(1, 64)]
    [int]$Jobs = [Math]::Min(4, [Environment]::ProcessorCount),
    [switch]$WhatIf
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$root = [IO.Path]::GetFullPath('..', $PSScriptRoot)
$buildRoot = Join-Path $root 'build'
$libRoot = 'D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\Lib'
$candidateDir = Join-Path $libRoot $Candidate
$vsRoot = 'D:\VS2022BuildTools'
$msbuild = "$vsRoot\MSBuild\Current\Bin\amd64\MSBuild.exe"
$vcTargets = "$vsRoot\MSBuild\Microsoft\VC\v170"
$vcVersion = '14.44.35207'
$vcTools = "$vsRoot\VC\Tools\MSVC\$vcVersion"
$vcBin = "$vcTools\bin\Hostx64\x64"
$sdkVersion = '10.0.26100.0'
$sdkRoot = (Get-ItemPropertyValue -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -Name KitsRoot10).TrimEnd('\')
$sdkBin = "$sdkRoot\bin\$sdkVersion\x64"
$windows = [Environment]::GetFolderPath('Windows')
$projects = @(
    @{ Name = 'F6Mod'; Ext = '.asi'; Path = "$root\OptiScaler\mods\F6Mod.vcxproj" },
    @{ Name = 'OptiScaler'; Ext = '.dll'; Path = "$root\OptiScaler\OptiScaler.vcxproj" }
)
$outputNames = @($projects | ForEach-Object { $_.Name + $_.Ext })
$freeBytesRequired = 12GB

function Get-PathAttributes([string]$Path) {
    try { [IO.File]::GetAttributes($Path) }
    catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { $null }
}

function Assert-PlainPath([string]$Path, [switch]$File, [switch]$InstalledFile) {
    for ($component = $Path; $component; $component = [IO.Path]::GetDirectoryName($component)) {
        $attributes = Get-PathAttributes $component
        $wantDirectory = !$File -or $component -ne $Path
        if ($null -eq $attributes -or ($attributes -band [IO.FileAttributes]::ReparsePoint) -or
            [bool]($attributes -band [IO.FileAttributes]::Directory) -ne $wantDirectory) {
            throw "Missing, unexpected type, or reparse point: $component"
        }
    }
    if ($File -and !$InstalledFile -and (Get-Item -LiteralPath $Path -Force).LinkType) {
        throw "Linked file refused: $Path"
    }
}

function Assert-Absent([string]$Path) {
    if ($null -ne (Get-PathAttributes $Path)) { throw "Refusing to reuse existing path: $Path" }
}

function Assert-FreeSpace {
    $drive = [IO.DriveInfo]::new('D:\')
    if ($drive.DriveType -ne [IO.DriveType]::Fixed -or $drive.AvailableFreeSpace -lt $freeBytesRequired) {
        throw "D: must be a fixed drive with at least $($freeBytesRequired / 1GB) GiB available."
    }
}

function Get-LibInventory([switch]$IgnoreReservedSlot) {
    Assert-PlainPath $libRoot
    $inventory = @{}
    foreach ($name in $outputNames) { $inventory[$name] = [Collections.Generic.List[object]]::new() }
    $directories = [Collections.Generic.Stack[string]]::new()
    $directories.Push($libRoot)
    while ($directories.Count) {
        $directory = $directories.Pop()
        foreach ($entry in [IO.Directory]::EnumerateFileSystemEntries($directory)) {
            if ($IgnoreReservedSlot -and $entry -ieq $candidateDir) { continue }
            $attributes = Get-PathAttributes $entry
            if ($null -eq $attributes) { throw "Lib inventory changed during preflight: $entry" }
            $name = [IO.Path]::GetFileName($entry)
            if ($attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Lib inventory refuses a reparse point: $entry"
            }
            if ($attributes -band [IO.FileAttributes]::Directory) {
                Assert-PlainPath $entry
                $directories.Push($entry)
            } elseif ($inventory.ContainsKey($name)) {
                Assert-PlainPath $entry -File
                $inventory[$name].Add([pscustomobject]@{
                    Path = $entry
                    SHA256 = (Get-FileHash -LiteralPath $entry -Algorithm SHA256).Hash
                })
            }
        }
    }
    foreach ($name in $outputNames) {
        $limit = if ($name -ieq 'F6Mod.asi') { 1 } else { 2 }
        if ($inventory[$name].Count -ge $limit) {
            $copies = ($inventory[$name] | ForEach-Object { "$($_.Path) [$($_.SHA256)]" }) -join [Environment]::NewLine
            throw "No quota for a new $name (limit $limit including the candidate):`n$copies"
        }
    }
    $inventory
}

function Invoke-Tool([string]$Executable, [string[]]$Arguments, [string]$WorkingDirectory,
                     [hashtable]$EnvironmentOverrides, [switch]$Capture) {
    $start = [Diagnostics.ProcessStartInfo]::new($Executable)
    $start.WorkingDirectory = $WorkingDirectory
    $start.UseShellExecute = $false
    $start.Environment.Clear()
    foreach ($name in $EnvironmentOverrides.Keys) { $start.Environment[$name] = $EnvironmentOverrides[$name] }
    foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
    $start.RedirectStandardOutput = $Capture
    $start.RedirectStandardError = $Capture
    $start.StandardOutputEncoding = if ($Capture) { [Text.Encoding]::UTF8 } else { $null }
    $start.StandardErrorEncoding = if ($Capture) { [Text.Encoding]::UTF8 } else { $null }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    try {
        $null = $process.Start()
        if ($Capture) {
            $stdout = $process.StandardOutput.ReadToEndAsync()
            $stderr = $process.StandardError.ReadToEndAsync()
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) {
            $diagnostics = if ($Capture) { "`n$($stdout.GetAwaiter().GetResult())`n$($stderr.GetAwaiter().GetResult())" }
            throw "$Executable exited $($process.ExitCode).$diagnostics"
        }
        if ($Capture) { $stdout.GetAwaiter().GetResult().Trim() }
    } finally {
        $process.Dispose()
    }
}

$systemEnvironment = @{
    SystemRoot = $windows
    windir = $windows
    SystemDrive = [IO.Path]::GetPathRoot($windows).TrimEnd('\')
    ComSpec = "$windows\System32\cmd.exe"
    PATHEXT = '.COM;.EXE;.BAT;.CMD'
    Path = "$windows\System32;$windows"
}
$git = (Get-Command git.exe -CommandType Application | Select-Object -First 1).Source
$gitEnvironment = $systemEnvironment.Clone()
$gitEnvironment.GIT_OPTIONAL_LOCKS = '0'
$gitEnvironment.GIT_CONFIG_NOSYSTEM = '1'
$gitEnvironment.GIT_CONFIG_GLOBAL = 'NUL'
$gitEnvironment.Path = "$([IO.Path]::GetDirectoryName($git));$($systemEnvironment.Path)"

function Get-CleanHead {
    $head = Invoke-Tool $git @('rev-parse', '--verify', 'HEAD^{commit}') $root $gitEnvironment -Capture
    if ($head -cnotmatch '^[0-9a-f]{40}$' -or $Candidate -ine "Candidate-$($head.Substring(0, 8))") {
        throw "Candidate must match current HEAD: $head"
    }
    $status = Invoke-Tool $git @('-c', 'core.fsmonitor=false', 'status', '--porcelain=v1', '--untracked-files=normal', '--ignore-submodules=none') $root $gitEnvironment -Capture
    if ($status) { throw "Release requires a clean worktree and index:`n$status" }
    $head
}

function Assert-ProjectGraph($Project, [string]$Preprocessed) {
    $text = [IO.File]::ReadAllText($Preprocessed)
    $annotations = [regex]::Matches($text, '(?m)^(?<path>(?:[A-Za-z]:\\|\\\\)[^\r\n]+)\r?\n=+\r?$')
    $imports = @($annotations | ForEach-Object { $_.Groups['path'].Value })
    if ($imports.Count -lt 2 -or $imports[0] -ine $Project.Path -or
        "$vcTargets\Microsoft.Cpp.targets" -inotin $imports) {
        throw "Cannot verify the evaluated import list: $Preprocessed"
    }
    foreach ($import in ($imports | Select-Object -Unique)) {
        $fullPath = [IO.Path]::GetFullPath($import)
        if ($fullPath -ine $Project.Path -and
            !$fullPath.StartsWith("$vsRoot\", [StringComparison]::OrdinalIgnoreCase) -and
            !$fullPath.StartsWith("$sdkRoot\DesignTime\", [StringComparison]::OrdinalIgnoreCase) -and
            $fullPath -ine "$windows\Microsoft.NET\Framework\v4.0.30319\Microsoft.Xaml.targets") {
            throw "Unexpected MSBuild import: $fullPath"
        }
        Assert-PlainPath $fullPath -File -InstalledFile:($fullPath -ine $Project.Path)
    }
}

if ([IO.Path]::GetPathRoot($root) -ine 'D:\' -or "$root;$libRoot;$sdkRoot" -match '[%$&`''"|<>?*\x00-\x1f]' -or
    $root -match ';' -or $sdkRoot -match ';') {
    throw 'The standard Release requires safe literal paths and a worktree on D:.'
}
Assert-PlainPath $root
Assert-PlainPath $libRoot
if ($null -ne (Get-PathAttributes $buildRoot)) { Assert-PlainPath $buildRoot }
Assert-Absent $candidateDir
Assert-FreeSpace
$existing = Get-LibInventory
$head = Get-CleanHead
foreach ($file in $msbuild, "$vcBin\cl.exe", "$vcBin\link.exe", "$sdkBin\rc.exe", "$sdkBin\mt.exe") {
    Assert-PlainPath $file -File -InstalledFile
}
foreach ($project in $projects) { Assert-PlainPath $project.Path -File }
if ($WhatIf) {
    "F6 Release x64 preflight passed (read-only; effective MSBuild imports are checked before linking): $candidateDir"
    return
}

if (!('F6Build.NativeDirectories' -as [type])) {
    Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
namespace F6Build {
    public static class NativeDirectories {
        [DllImport("kernel32.dll", EntryPoint = "CreateDirectoryW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        public static extern bool Create(string path, System.IntPtr attributes);
    }
}
'@
}

function New-ExclusiveDirectory([string]$Path) {
    Assert-PlainPath ([IO.Path]::GetDirectoryName($Path))
    if (![F6Build.NativeDirectories]::Create($Path, [IntPtr]::Zero)) {
        $code = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        throw "Could not reserve new directory: $Path (Win32 $code)"
    }
    Assert-PlainPath $Path
}

$mutex = [Threading.Mutex]::new($false, 'Global\OptiScaler-F6-ASI-LibRelease')
$locked = $false
try {
    try { $locked = $mutex.WaitOne(0) }
    catch [Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { throw 'Another F6 Lib Release builder holds the admission lock.' }

    Assert-Absent $candidateDir
    if ((Get-CleanHead) -cne $head) { throw 'HEAD changed during admission.' }
    $null = [IO.Directory]::CreateDirectory($buildRoot)
    Assert-PlainPath $buildRoot
    $work = Join-Path $buildRoot "f6-lib-release-$($head.Substring(0, 8))-$([Guid]::NewGuid().ToString('N').Substring(0, 12))"
    New-ExclusiveDirectory $work
    foreach ($directory in 'temp', 'version', 'profile', 'profile\appdata', 'profile\local', 'packages') {
        New-ExclusiveDirectory (Join-Path $work $directory)
    }
    $date = [DateTime]::UtcNow.ToString('yyyyMMdd_HHmmss_fffffff', [Globalization.CultureInfo]::InvariantCulture)
    $shortHead = $head.Substring(0, 8)
    [IO.File]::WriteAllLines("$work\version\f6_lib_build_version.h", @(
        "#define VER_BUILD_DATE `"$date`"",
        "#define VER_BUILD_COMMIT `"$shortHead`""
    ), [Text.Encoding]::ASCII)

    $environment = $systemEnvironment.Clone()
    $environment.Path = "$vcBin;$sdkBin;$($systemEnvironment.Path)"
    $environment.TEMP = "$work\temp"
    $environment.TMP = $environment.TEMP
    $environment.TMPDIR = $environment.TEMP
    $environment.USERPROFILE = "$work\profile"
    $environment.HOME = $environment.USERPROFILE
    $environment.APPDATA = "$work\profile\appdata"
    $environment.LOCALAPPDATA = "$work\profile\local"
    $environment.NUGET_PACKAGES = "$work\packages"
    $environment.MSBUILDDISABLENODEREUSE = '1'
    $environment.VSLANG = '1033'

    $common = @(
        '-nologo', '-noAutoResponse', '-m:1', '-nodeReuse:false',
        '-p:Configuration=Release', '-p:Platform=x64', '-p:F6LibRelease=true',
        "-p:SolutionDir=$root\", "-p:F6VersionInclude=$work\version",
        "-p:CL_MPCount=$Jobs", "-p:F6LinkThreads=$([Math]::Min(8, $Jobs))", '-p:UseMultiToolTask=false',
        "-p:VCTargetsPath=$vcTargets\", "-p:VCToolsVersion=$vcVersion", "-p:VCToolsInstallDir=$vcTools\",
        "-p:WindowsTargetPlatformVersion=$sdkVersion", "-p:WindowsSdkDir=$sdkRoot\",
        "-p:CLToolPath=$vcBin\", "-p:LinkToolPath=$vcBin\", "-p:RCToolPath=$sdkBin\",
        '-p:PreBuildEventUseInBuild=false', '-p:PreLinkEventUseInBuild=false', '-p:PostBuildEventUseInBuild=false',
        '-p:VcpkgEnabled=false', '-p:VcpkgEnableManifest=false', '-p:VcpkgApplocalDeps=false',
        '-p:ImportDirectoryBuildProps=false', '-p:ImportDirectoryBuildTargets=false',
        '-p:ImportProjectExtensionProps=false', '-p:ImportProjectExtensionTargets=false',
        "-p:MSBuildUserExtensionsPath=$work\profile\local", '-p:LinkIncremental=false'
    )
    foreach ($project in $projects) {
        $projectWork = Join-Path $work $project.Name
        New-ExclusiveDirectory $projectWork
        New-ExclusiveDirectory "$projectWork\obj"
        New-ExclusiveDirectory "$projectWork\out"
        $target = Join-Path $candidateDir ($project.Name + $project.Ext)
        $project.Arguments = @($project.Path) + $common + @(
            "-p:IntDir=$projectWork\obj\", "-p:OutDir=$projectWork\out\", "-p:TargetPath=$target",
            "-p:BaseIntermediateOutputPath=$projectWork\obj\", "-p:IntermediateOutputPath=$projectWork\obj\",
            "-p:MSBuildProjectExtensionsPath=$projectWork\obj\", "-p:BaseOutputPath=$projectWork\out\",
            "-p:TargetName=$($project.Name)", "-p:TargetExt=$($project.Ext)"
        )
        $pp = "$projectWork\imports.xml"
        Invoke-Tool $msbuild ($project.Arguments + "-pp:$pp") $work $environment
        Assert-ProjectGraph $project $pp
        $expected = @{
            Configuration = 'Release'; Platform = 'x64'; PlatformToolset = 'v143'; ConfigurationType = 'DynamicLibrary'
            TargetPath = $target; IntDir = "$projectWork\obj\"; OutDir = "$projectWork\out\"
            WindowsTargetPlatformVersion = $sdkVersion; VCToolsVersion = $vcVersion
        }
        $properties = '-getProperty:' + ($expected.Keys -join ',')
        $evaluated = Invoke-Tool $msbuild ($project.Arguments + $properties) $work $environment -Capture | ConvertFrom-Json -AsHashtable
        foreach ($name in $expected.Keys) {
            if ($evaluated.Properties[$name] -ine $expected[$name]) {
                throw "Unexpected evaluated $name in $($project.Path): $($evaluated.Properties[$name])"
            }
        }
    }

    if ((Get-CleanHead) -cne $head) { throw 'HEAD changed during MSBuild validation.' }
    Assert-FreeSpace
    $existing = Get-LibInventory
    New-ExclusiveDirectory $candidateDir
    Write-Host "Building Release x64 with up to $Jobs compiler workers. Candidate: $candidateDir; work: $work"
    foreach ($project in $projects) {
        Assert-PlainPath $candidateDir
        $name = $project.Name + $project.Ext
        $artifact = Join-Path $candidateDir $name
        Assert-Absent $artifact
        $log = "$work\$($project.Name)\msbuild.log"
        Invoke-Tool $msbuild ($project.Arguments + @('-t:Build', '-v:minimal', '-fl', "-flp:LogFile=$log;Verbosity=normal;Encoding=UTF-8")) $work $environment
        Assert-PlainPath $artifact -File
    }

    if ((Get-CleanHead) -cne $head) { throw 'Source changed during compilation; candidate is not approved.' }
    $artifacts = @(Get-ChildItem -LiteralPath $candidateDir -Force)
    if ($artifacts.Count -ne $outputNames.Count -or @($artifacts | Where-Object { $_.Name -notin $outputNames }).Count) {
        throw "Unexpected output in candidate: $candidateDir"
    }
    $existing = Get-LibInventory -IgnoreReservedSlot
    $receipt = foreach ($artifact in $artifacts) {
        Assert-PlainPath $artifact.FullName -File
        if (!$artifact.Length) { throw "Output is empty: $($artifact.FullName)" }
        $hash = (Get-FileHash -LiteralPath $artifact.FullName -Algorithm SHA256).Hash
        if ($hash -in @($existing[$artifact.Name] | ForEach-Object { $_.SHA256 })) {
            throw "Candidate output duplicates an existing Lib SHA256; review manually: $($artifact.FullName) [$hash]"
        }
        [ordered]@{ Path = $artifact.FullName; SHA256 = $hash; Bytes = $artifact.Length }
    }
    $receiptPath = "$work\release-receipt.json"
    [ordered]@{
        Status = 'BUILT_NOT_DEPLOYED'; Commit = $head; BuildUtc = $date; Candidate = $candidateDir; Artifacts = $receipt
    } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $receiptPath -Encoding utf8
    $receipt | ForEach-Object { "Artifact: $($_.Path) SHA256=$($_.SHA256)" }
    "Receipt: $receiptPath"
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
