#requires -Version 7.2
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../runtime/Invoke-F6ZzzQueueTrace.ps1')
$build = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../build'))
$fixture = (New-Item -ItemType Directory -Path (Join-Path $build ('zzz-wpr-fixture-' + [guid]::NewGuid().ToString('N')))).FullName
$instance = 'F6ZZZ_fixture'
$commands = [Collections.Generic.List[string]]::new()
$checks = 0

function Check($Condition, [string]$Label) {
    if (-not $Condition) { throw $Label }
    ++$script:checks
}

function Get-TraceProcessStart([int]$TargetPid) {
    Check ($TargetPid -eq 33912) 'Target was not pinned.'
    if ($scenario -eq 'reused') { return '199' }
    return '123'
}

function Wait-TraceInterval([double]$Duration) {
    Check ($Duration -gt 0 -and $Duration -le 30) 'Unexpected duration.'
    if ($scenario -eq 'interrupt') { throw 'mock interrupt' }
}

function Invoke-TraceCommand([string]$Name, [string[]]$Arguments, [string]$Scratch) {
    $action = $Arguments[0]
    $commands.Add($action)
    if ($action -eq 'query' -and $Name -eq 'logman.exe') {
        if ($scenario -eq 'busy') { return "-----heading-----`n----------`nWPR_initiated_someone_else System Trace Running" }
        if ($commands.Contains('-start') -and $scenario -in 'interrupt','partialstart','stopfail') { return "----------`nWPR_initiated_${instance}_WPR Event Collector Trace Running" }
        if ($commands.Contains('-start') -and $scenario -eq 'startfail') { return "----------`nWPR_initiated_${instance}foreign_WPR Event Collector Trace Running" }
        return "----------`nOSLogger Trace Running"
    }
    Check ($Name -eq 'wpr.exe') 'Unexpected binary.'
    if ($action -eq '-status') {
        if ($scenario -eq 'unknown') { return 'Unrecognized status.' }
        return 'WPR is not recording'
    }
    Check ($Arguments[-2] -ceq '-instancename' -and $Arguments[-1] -ceq $instance) 'A global or foreign WPR command was attempted.'
    Check ($Scratch -ceq (Join-Path $directory 'scratch')) 'Wrong WPR scratch location.'
    switch ($action) {
        '-start' {
            Check (($Arguments[0..4] -join ' ') -ceq '-start GPU.Light -start CPU.Verbose -recordtempto' -and $Arguments[5] -ceq $Scratch -and $Arguments.Count -eq 8) 'Invalid memory profiles or temp location.'
            if ($scenario -in 'startfail','partialstart') { throw 'mock start failure' }
        }
        '-stop' {
            Check ($Arguments[1] -ceq (Join-Path $directory 'gpu.etl') -and $Arguments[2] -ceq '-skipPdbGen') 'Wrong ETL output.'
            if ($scenario -in 'stopfail','failmerge') { throw 'mock stop failure' }
            $text = if ($scenario -eq 'empty') { '' } else { 'fake etl only' }
            [IO.File]::WriteAllText($Arguments[1], $text)
        }
        '-cancel' { Check ($Arguments.Count -eq 3) 'Unexpected cancellation options.' }
        default { throw "Unexpected WPR action: $action" }
    }
}

$profileText = "Profile : CPU.Verbose.Memory, GPU.Light.Memory`nSystem Stacks`n`tCSwitch`n`tReadyThread`n`nProviders`n`tMicrosoft-Windows-DxgKrnl: masks"
Check (Test-TraceProfiles $profileText) 'Valid profiles rejected.'
Check (-not (Test-TraceProfiles ($profileText.Replace('System Stacks', 'System Keywords')))) 'CPU events alone are not CPU stacks.'
Check (-not (Test-TraceProfiles ($profileText.Replace('DxgKrnl', 'misc')))) 'Accepted missing GPU provider.'
foreach ($scenario in 'success','busy','unknown','reused','startfail','partialstart','interrupt','stopfail','failmerge','empty') {
    $commands.Clear()
    $directory = (New-Item -ItemType Directory -Path (Join-Path $fixture $scenario)).FullName
    $receipt = [ordered]@{Pid=33912; ProcessStartFileTimeUtc='123'; Status='NOT_SAVED'}
    $failed = $false
    try { Save-TraceWindow $directory $instance 30 $receipt } catch { $failed = $true }
    Check ($failed -eq ($scenario -ne 'success')) "Unexpected result: $scenario"
    $mutations = @($commands | Where-Object { $_ -in '-start','-stop','-cancel' }) -join ' '
    $expected = switch ($scenario) {
        'reused' { '' }; 'busy' { '' }; 'unknown' { '' }; 'startfail' { '-start' }
        'partialstart' { '-start -cancel' }; 'interrupt' { '-start -cancel' }; 'stopfail' { '-start -stop -cancel' }; default { '-start -stop' }
    }
    Check ($mutations -ceq $expected) "Wrong owner lifecycle in ${scenario}: $mutations"
    $saved = Join-Path $directory 'capture.json'
    Check ((Test-Path -LiteralPath $saved) -eq ($scenario -eq 'success')) "False saved receipt: $scenario"
    if ($scenario -eq 'success') {
        $result = Get-Content -LiteralPath $saved -Raw | ConvertFrom-Json -AsHashtable
        Check ($result.Status -ceq 'TRACE_SAVED' -and $result.TraceSha256 -ceq (Get-FileHash -LiteralPath (Join-Path $directory 'gpu.etl')).Hash) 'Missing trace hash or bad status.'
    }
}
"PASS: $checks offline capture checks; no WPR or game access."
