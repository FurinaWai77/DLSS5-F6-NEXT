#requires -Version 7.0

<#
.SYNOPSIS
Builds standard Release x64 into a fresh project lib candidate, or checks C++ syntax.

.PARAMETER Candidate
Explicit new Candidate-<8 hex> directory in D:\CODE\DLSS5_NEXT-workers\f6-rewrite\lib. The suffix must match
the first eight characters of a clean HEAD. An existing slot is never reused.

.PARAMETER Jobs
Number of compiler workers (default: up to four).

.PARAMETER WhatIf
With -Candidate, checks admission without writing or invoking MSBuild. Without
-Candidate, reports that the legacy/default build is blocked.

.PARAMETER CheckSources
Checks one to eight OptiScaler .cpp files with x64 CL /Zs and no PCH. Paths
are absolute or relative to the repository root. Does not verify linking.

.EXAMPLE
./build.ps1 -Candidate Candidate-66e5b041 -WhatIf

.EXAMPLE
./build.ps1 -Candidate Candidate-66e5b041 -Jobs 4

.EXAMPLE
./build.ps1 -CheckSources OptiScaler/Config.cpp,OptiScaler/menu/menu_common.cpp

.NOTES
Only OptiScaler.dll and F6Mod.asi are linked into the candidate. Logs, version
header and all other outputs stay in a unique D: worktree build directory.
There is no cleanup, download, packaging or deployment. A failed build may
leave the reserved slot and partial outputs for manual review. Hosted Neo,
Clean, Relink and SDK or output path overrides are not supported.
#>
[CmdletBinding(DefaultParameterSetName = 'Build')]
param(
    [Parameter(ParameterSetName = 'Build')]
    [ValidatePattern('^Candidate-[0-9a-fA-F]{8}$')]
    [string]$Candidate,
    [Parameter(ParameterSetName = 'Build')]
    [ValidateRange(1, 64)]
    [int]$Jobs = [Math]::Min(4, [Environment]::ProcessorCount),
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

if (!$Candidate) {
    $message = 'F6 build preflight denied: explicitly select a fresh Lib slot with -Candidate Candidate-<8 hex HEAD>. Legacy outputs are disabled. No build or cleanup was started.'
    if ($WhatIf) { return $message }
    throw $message
}

& "$PSScriptRoot/tools/Build-F6LibRelease.ps1" -Candidate $Candidate -Jobs $Jobs -WhatIf:$WhatIf
