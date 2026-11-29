#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateCount(1, 8)]
    [ValidateNotNullOrEmpty()]
    [string[]]$Sources
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-NoReparsePoint([string]$Path) {
    for ($component = $Path; $component; $component = [IO.Path]::GetDirectoryName($component)) {
        if ([IO.File]::GetAttributes($component) -band [IO.FileAttributes]::ReparsePoint) {
            throw "Syntax check refuses a reparse point: $component"
        }
    }
}

$root = [IO.Path]::GetFullPath('..', $PSScriptRoot)
if ([IO.Path]::GetPathRoot($root) -ine 'D:\') { throw 'Syntax checks require the F6 worktree on D:.' }
$projectDir = Join-Path $root 'OptiScaler'
$sourcePrefix = "$projectDir\"
$paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($source in $Sources) {
    $fullName = [IO.Path]::GetFullPath($source, $root)
    if (!$fullName.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase) -or
        [IO.Path]::GetExtension($fullName) -ine '.cpp' -or
        $fullName.Substring($sourcePrefix.Length) -match '[<>:"|?*\x00-\x1f]|[. ](?:\\|$)') {
        throw "Syntax check requires a literal OptiScaler .cpp path: $source"
    }
    if (![IO.File]::Exists($fullName)) { throw "Source file not found: $fullName" }
    Assert-NoReparsePoint $fullName
    if (!$paths.Add($fullName)) { throw "Duplicate source file: $fullName" }
}

$projectFile = Join-Path $projectDir 'OptiScaler.vcxproj'
Assert-NoReparsePoint $projectFile
$project = [xml]::new()
$reader = [Xml.XmlReader]::Create($projectFile, [Xml.XmlReaderSettings]::new())
try { $project.Load($reader) } finally { $reader.Dispose() }
$namespaces = [Xml.XmlNamespaceManager]::new($project.NameTable)
$namespaces.AddNamespace('ms', 'http://schemas.microsoft.com/developer/msbuild/2003')
$release = '''$(Configuration)|$(Platform)''==''Release|x64'''
$configuration = $project.SelectSingleNode("/ms:Project/ms:PropertyGroup[@Condition=`"$release`" and @Label='Configuration']", $namespaces)
$compile = $project.SelectSingleNode("/ms:Project/ms:ItemDefinitionGroup[@Condition=`"$release`"`]/ms:ClCompile", $namespaces)
$includePath = $project.SelectSingleNode("/ms:Project/ms:PropertyGroup[@Condition=`"$release`"`]/ms:IncludePath", $namespaces)
if (!$configuration -or !$compile -or !$includePath -or
    $configuration.ConfigurationType -cne 'DynamicLibrary' -or $configuration.CharacterSet -cne 'Unicode' -or
    $configuration.PlatformToolset -cne 'v143') {
    throw 'Syntax check requires the standard Unicode v143 Release x64 DLL configuration.'
}

function Get-SourceSetting($Item, [string]$Name) {
    if (!$Item) { return }
    foreach ($setting in $Item.SelectNodes("ms:$Name", $namespaces)) {
        switch ($setting.GetAttribute('Condition')) {
            { $_ -in '', $release } { $setting.InnerText }
            '''$(F6PresentationProbe)''==''true''' { }
            '''$(MiDirectStorageInclude)'' != ''''' { }
            default { throw "Unsupported syntax-check condition for ${Name}: $_" }
        }
    }
}

function Get-IncludeDirectories([string[]]$Values) {
    foreach ($entry in ($Values -split ';')) {
        $entry = $entry.Trim()
        if ($entry -in '', '$(IncludePath)', '%(AdditionalIncludeDirectories)') { continue }
        $expanded = $entry.Replace('$(SolutionDir)', "$root\").Replace('$(ProjectDir)', $sourcePrefix)
        if ($expanded -match '[<>"|?*%;\x00-\x1f]|\$\(') { throw "Unsupported syntax-check include: $entry" }
        $directory = [IO.Path]::GetFullPath($expanded, $projectDir)
        if (!$directory.StartsWith("$root\", [StringComparison]::OrdinalIgnoreCase)) {
            throw "Syntax-check project include escapes the worktree: $entry"
        }
        $directory
    }
}

$vsRoot = 'D:\VS2022BuildTools'
$versionFile = "$vsRoot\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
Assert-NoReparsePoint $versionFile
$vcVersion = [IO.File]::ReadAllText($versionFile).Trim()
if ($vcVersion -notmatch '^14\.\d+\.\d+$') { throw "Invalid pinned MSVC version: $vcVersion" }
$vcRoot = "$vsRoot\VC\Tools\MSVC\$vcVersion"
$cl = "$vcRoot\bin\Hostx64\x64\cl.exe"
Assert-NoReparsePoint $cl
if (![IO.File]::Exists($cl)) { throw "Pinned x64 compiler not found: $cl" }
$kits = (Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$sdkInclude = Get-ChildItem -LiteralPath (Join-Path $kits 'Include') -Directory |
    Where-Object { $_.Name -match '^10\.0\.\d+\.\d+$' } |
    Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (!$sdkInclude) { throw 'Windows 10/11 SDK headers not found.' }
$systemIncludes = @("$vcRoot\include") + @(foreach ($part in 'ucrt', 'shared', 'um', 'winrt', 'cppwinrt') {
    Join-Path $sdkInclude.FullName $part
})
foreach ($directory in $systemIncludes) {
    if (![IO.Directory]::Exists($directory)) { throw "Compiler include directory missing: $directory" }
}

$languageFlags = @{ stdcpp14 = '/std:c++14'; stdcpp20 = '/std:c++20'; stdcpplatest = '/std:c++latest' }
$inputs = foreach ($path in $paths) {
    $relative = [IO.Path]::GetRelativePath($projectDir, $path)
    $item = @($project.SelectNodes('/ms:Project/ms:ItemGroup/ms:ClCompile[@Include]', $namespaces) |
        Where-Object { $_.GetAttribute('Include').Replace('/', '\') -ieq $relative })
    if ($item.Count -gt 1) { throw "Multiple compiler entries for $relative" }
    $item = $item | Select-Object -First 1
    if ((Get-SourceSetting $item 'ForcedIncludeFiles') -or (Get-SourceSetting $compile 'ForcedIncludeFiles') -or
        (Get-SourceSetting $item 'ExcludedFromBuild') -eq 'true') {
        throw "Unsupported syntax-check settings for $relative"
    }
    $language = (Get-SourceSetting $item 'LanguageStandard') ?? (Get-SourceSetting $compile 'LanguageStandard')
    $conformance = (Get-SourceSetting $item 'ConformanceMode') ?? (Get-SourceSetting $compile 'ConformanceMode')
    if (!$language -or !$languageFlags.ContainsKey($language) -or $conformance -notin 'true', 'false') {
        throw "Unsupported C++ language settings for $relative"
    }
    $flags = @('/nologo', '/Zs', '/Y-', '/TP', '/MD', '/EHsc', '/utf-8', $languageFlags[$language])
    $flags += if ($conformance -eq 'true') { '/permissive-' } else { '/permissive' }
    $baseDefines = (Get-SourceSetting $compile 'PreprocessorDefinitions').Replace('%(PreprocessorDefinitions)', '_WINDLL;_UNICODE;UNICODE')
    $defines = (Get-SourceSetting $item 'PreprocessorDefinitions') ?? $baseDefines
    foreach ($define in ($defines.Replace('%(PreprocessorDefinitions)', $baseDefines) -split ';')) {
        if (!$define) { continue }
        if ($define -notmatch '^\w+(=[A-Za-z0-9_]+)?$') { throw "Unsupported syntax-check define: $define" }
        $flags += "/D$define"
    }
    $extraIncludes = (Get-SourceSetting $item 'AdditionalIncludeDirectories') ?? '%(AdditionalIncludeDirectories)'
    $baseIncludes = (Get-SourceSetting $compile 'AdditionalIncludeDirectories') ?? ''
    $includes = @(Get-IncludeDirectories @($extraIncludes.Replace('%(AdditionalIncludeDirectories)', $baseIncludes), $includePath.InnerText))
    @{ Path = $path; Flags = $flags; Includes = ($includes + $systemIncludes) -join ';' }
}

$build = Join-Path $root 'build'
Assert-NoReparsePoint $root
if (!(Get-Item -LiteralPath $build -Force -ErrorAction SilentlyContinue)) { $null = [IO.Directory]::CreateDirectory($build) }
Assert-NoReparsePoint $build
$scratch = Join-Path $build ('syntax-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $scratch
try {
    Assert-NoReparsePoint $scratch
    foreach ($inputFile in $inputs) {
        $start = [Diagnostics.ProcessStartInfo]::new($cl)
        $start.WorkingDirectory = $scratch
        $start.UseShellExecute = $false
        $start.Environment.Clear()
        $start.Environment['SystemRoot'] = [IO.Path]::GetDirectoryName([Environment]::SystemDirectory)
        $start.Environment['PATH'] = "$vcRoot\bin\Hostx64\x64;$([Environment]::SystemDirectory)"
        $start.Environment['INCLUDE'] = $inputFile.Includes
        foreach ($name in 'TEMP', 'TMP', 'TMPDIR') { $start.Environment[$name] = $scratch }
        foreach ($argument in ($inputFile.Flags + $inputFile.Path)) { $start.ArgumentList.Add($argument) }
        Write-Host "Checking syntax: $($inputFile.Path)"
        $compiler = [Diagnostics.Process]::Start($start)
        try {
            $compiler.WaitForExit()
            if ($compiler.ExitCode -ne 0) { throw "Syntax check failed (CL exit $($compiler.ExitCode)): $($inputFile.Path)" }
        } finally { $compiler.Dispose() }
    }
} finally {
    Assert-NoReparsePoint $scratch
    if (@([IO.Directory]::EnumerateFileSystemEntries($scratch)).Count -eq 0) {
        [IO.Directory]::Delete($scratch)
    } else {
        throw "Syntax-check scratch was not empty; files were preserved: $scratch"
    }
}
