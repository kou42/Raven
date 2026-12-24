[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')][string[]]$Configuration = @('Debug','Release'),
    [ValidateSet('EI01','EI02','EI03','EI04','EI05','EI06','EI07','EI08','EI09')][string[]]$Phase = @('EI01','EI02','EI03','EI04','EI05','EI06','EI07','EI08','EI09'),
    [string]$OutputDirectory,
    [switch]$SkipBuild,
    [switch]$SkipPerformance,
    [switch]$RagdollContactMatrix,
    [ValidateRange(1, 1440)][int]$TimeoutMinutes = 120
)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion.Major -lt 7) { throw "Run with PowerShell 7 (pwsh)." }
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $repo ('artifacts/engine-integration/run-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
}
if (Test-Path -LiteralPath $OutputDirectory) { throw "Output directory already exists: $OutputDirectory" }
$output = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
$revision = & git -C $repo rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw 'Cannot determine commit.' }
$changes = @(& git -C $repo status --porcelain)
if ($LASTEXITCODE -ne 0) { throw 'Cannot determine modifications.' }
$results = [System.Collections.Generic.List[object]]::new()
function Invoke-Check {
    param([string]$Name, [string]$Config, [string]$Script, [string[]]$Arguments, [string]$Marker, [switch]$Native)
    $log = Join-Path $output "$Name-$Config.log"
    $errorLog = Join-Path $output "$Name-$Config.stderr.log"
    $start = Get-Date
    $exitCode = -1
    $status = 'blocked'
    try {
        # 子プロセスと出力を独立させ、timeoutでも他のsuiteを継続する。
        $info = [System.Diagnostics.ProcessStartInfo]::new()
        $info.FileName = if ($Native) { $Script } else { (Get-Process -Id $PID).Path }
        $info.UseShellExecute = $false
        $info.CreateNoWindow = $true
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $info.WorkingDirectory = if ($Native) { Join-Path $repo 'Root/Root' } else { $repo }
        if (-not $Native) {
            foreach ($arg in '-NoProfile','-ExecutionPolicy','Bypass','-File',(Join-Path $PSScriptRoot $Script)) {
                $info.ArgumentList.Add($arg)
            }
        }
        foreach ($arg in $Arguments) { $info.ArgumentList.Add($arg) }
        $process = [System.Diagnostics.Process]::new()
        $process.StartInfo = $info
        $stdout = [System.IO.File]::Create($log)
        $stderr = [System.IO.File]::Create($errorLog)
        try {
            if (-not $process.Start()) { throw "Unable to start $Name" }
            $stdoutTask = $process.StandardOutput.BaseStream.CopyToAsync($stdout)
            $stderrTask = $process.StandardError.BaseStream.CopyToAsync($stderr)
            if ($process.WaitForExit($TimeoutMinutes * 60000)) {
                $exitCode = $process.ExitCode
                $status = 'failed'
            } else {
                $status = 'timeout'
                $process.Kill($true)
                $process.WaitForExit()
            }
            $stdoutTask.GetAwaiter().GetResult()
            $stderrTask.GetAwaiter().GetResult()
        } finally {
            $stdout.Dispose()
            $stderr.Dispose()
            $process.Dispose()
        }
        if ($exitCode -eq 0 -and
            ([string]::IsNullOrEmpty($Marker) -or (Select-String -LiteralPath $log -SimpleMatch $Marker -Quiet))) {
            $status = 'passed'
        }
    } catch {
        $_ | Out-File -LiteralPath $errorLog -Append
    }
    $results.Add([pscustomobject]@{
        Name = $Name; Configuration = $Config; Status = $status; ExitCode = $exitCode
        Seconds = ((Get-Date) - $start).TotalSeconds; Log = $log; ErrorLog = $errorLog
    })
    $results | Export-Csv -LiteralPath (Join-Path $output 'results.csv') -NoTypeInformation -Encoding UTF8
    Write-Host "$Name $Config $status exit=$exitCode"
}
$phaseScripts = [ordered]@{
    EI01 = 'graph'
    EI02 = 'advanced-numerical'
    EI03 = 'large-scale-optimization'
    EI04 = 'dec'
    EI05 = 'continuum'
    EI06 = 'control'
    EI07 = 'stochastic'
    EI08 = 'advanced-signal'
}
foreach ($config in $Configuration) {
    if (-not $SkipBuild) {
        Invoke-Check 'application' $config 'build-windows.ps1' @('-Configuration',$config,'-Platform','x64','-SkipBootstrap') ''
    }
    foreach ($id in $phaseScripts.Keys) {
        if ($Phase -contains $id -or $Phase -contains 'EI09') {
            $suite = $phaseScripts[$id]
            Invoke-Check $suite $config "test-windows-$suite.ps1" @('-Configuration',$config) "$config passed"
        }
    }
    if ($Phase -contains 'EI02' -or $Phase -contains 'EI09') {
        foreach ($mode in 'LinearSolverBenchmark','LinearSolverAllocationBenchmark') {
            Invoke-Check $mode $config 'test-windows-math.ps1' @('-Configuration',$config,"-$mode") "$config passed"
        }
    }
    if ($Phase -contains 'EI09') {
        $mathArguments = @('-Configuration',$config)
        if ($config -eq 'Debug') {
            $mathArguments += '-TestsOnly'
        }
        Invoke-Check 'math' $config 'test-windows-math.ps1' $mathArguments "$config passed"
    }
    if ($config -eq 'Debug' -and @($Phase | Where-Object { $_ -in 'EI01','EI06','EI08','EI09' }).Count -gt 0) {
        Invoke-Check 'scene' $config 'test-windows-scene.ps1' @('-SkipBuild','-SkipBootstrap') 'Scene regression tests passed.'
    }
    if (@($Phase | Where-Object { $_ -in 'EI06','EI08','EI09' }).Count -gt 0) {
        $nativeApp = Join-Path $repo "Root/x64/$config/Root.exe"
        Invoke-Check 'ragdoll-motor' $config $nativeApp @('--test-ragdoll-joint-motor') 'Ragdoll joint motor self-tests passed.' -Native
        Invoke-Check 'character-velocity' $config $nativeApp @('--test-character-velocity-control') 'Character velocity control self-tests passed.' -Native
        if ($config -eq 'Debug') {
            Invoke-Check 'animation-runtime' $config $nativeApp @('--test-animation-runtime') 'Animation runtime self-tests passed:' -Native
            Invoke-Check 'character-animation' $config $nativeApp @('--test-character-animation') 'Character animation self-tests passed:' -Native
        }
    }
    if ($RagdollContactMatrix) {
        $runner = Join-Path $repo "Root/x64/$config/RavenUIGPUTests.exe"
        Invoke-Check 'ragdoll-contact-matrix' $config $runner @('--integration-asset-matrix') 'RC05 stable=1' -Native
    }
    if (@($Phase | Where-Object { $_ -in 'EI07','EI08','EI09' }).Count -gt 0) {
        Invoke-Check 'gpu' $config 'test-windows-gpu.ps1' @('-Configuration',$config,'-SkipBootstrap') 'GPU integration tests passed.'
    }
}
if (-not $SkipPerformance -and $Configuration -contains 'Release') {
    foreach ($item in @(@{Phase='EI07';Mode='StochasticOnly'},@{Phase='EI08';Mode='SignalOnly'})) {
        if ($Phase -contains $item.Phase -or $Phase -contains 'EI09') {
            Invoke-Check $item.Mode 'Release' 'measure-windows-gpu-compute.ps1' @("-$($item.Mode)",'-Repeats','3','-OutputDirectory',(Join-Path $output $item.Mode)) ''
        }
    }
}
# 行列の終了コードはRC05の判定だけを表す。全期間の速度を含む既存判定は条件別に集計し、未達を隠さない。
$ragdollRows = foreach ($result in $results | Where-Object { $_.Name -eq 'ragdoll-contact-matrix' }) {
    $case = $null
    $stable = $null
    $bounded = $null
    foreach ($line in Get-Content -LiteralPath $result.Log) {
        if ($line -match '^EI605 (free-gravity|supported-zero-gravity) motor=(\d) hz=(\d+) .*max_anchor_m=(\S+) max_speed_m_s=(\S+) max_distance_m=(\S+)') {
            $case = [ordered]@{
                Configuration = $result.Configuration; Condition = $Matches[1]; Motor = $Matches[2]; Hz = $Matches[3]
                Anchor = $Matches[4]; MaximumSpeed = $Matches[5]; MaximumDistance = $Matches[6]
            }
        } elseif ($line -match '^EI605 bounded=(\d)') {
            $bounded = $Matches[1]
        } elseif ($line -match '^RC05 stable=(\d)' -and $null -ne $case) {
            $stable = $Matches[1]
            [pscustomobject]($case + [ordered]@{ Bounded = $bounded; Stable = $stable })
            $case = $null
        }
    }
}
$ragdollStatus = 'not-selected'
if ($RagdollContactMatrix) {
    $ragdollRows | Export-Csv -LiteralPath (Join-Path $output 'ragdoll-contact.csv') -NoTypeInformation -Encoding UTF8
    $stableCount = @($ragdollRows | Where-Object Stable -eq '1').Count
    $boundedCount = @($ragdollRows | Where-Object Bounded -eq '1').Count
    $expectedRagdollCount = 12 * $Configuration.Count
    $ragdollStatus = if ($stableCount -ne $expectedRagdollCount) { 'failed' }
        elseif ($boundedCount -ne $expectedRagdollCount) { 'speed-limit-unmet' } else { 'passed' }
    Write-Host "ragdoll-contact stable=$stableCount/$expectedRagdollCount bounded=$boundedCount/$expectedRagdollCount $ragdollStatus"
}
$gpuRows = foreach ($result in $results | Where-Object { $_.Name -eq 'gpu' }) {
    foreach ($backend in 'opengl','vulkan','dx12') {
        foreach ($family in 'Stochastic OU','Advanced Signal') {
            $marker = "[PASS] GPU $family $backend"
            [pscustomobject]@{
                Configuration = $result.Configuration; Backend = $backend; Family = $family
                Status = if (Select-String -LiteralPath $result.Log -SimpleMatch $marker -Quiet) {'passed'} else {'unverified'}
            }
        }
    }
}
$gpuRows | Export-Csv -LiteralPath (Join-Path $output 'gpu-backends.csv') -NoTypeInformation -Encoding UTF8
$auditStatus = 'not-selected'
if ($Phase -contains 'EI09') {
    $auditLog = Join-Path $output 'include-audit.log'
    $auditJson = Join-Path $output 'include-audit.json'
    & python (Join-Path $PSScriptRoot 'audit-cs0-includes.py') --commit $revision --report (Join-Path $output 'include-audit.md') --json $auditJson *> $auditLog
    $auditStatus = 'failed'
    if ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath $auditJson)) {
        $audit = Get-Content -LiteralPath $auditJson -Raw -Encoding UTF8 | ConvertFrom-Json -AsHashtable
        $violations = @($audit.rules.Values | Where-Object { $_.direct.Count -ne 0 -or $_.path.Count -ne 0 })
        if ($violations.Count -eq 0 -and $audit.project_cycles.Count -eq 0) {
            $auditStatus = 'passed'
        }
    }
}
$measurementStatus = 'passed'
foreach ($result in $results | Where-Object Name -in 'SignalOnly','StochasticOnly') {
    $csv = if ($result.Name -eq 'SignalOnly') { 'signal.csv' } else { 'stochastic.csv' }
    $expectedCount = if ($result.Name -eq 'SignalOnly') { 54 } else { 36 }
    $csvPath = Join-Path (Join-Path $output $result.Name) $csv
    if (-not (Test-Path -LiteralPath $csvPath) -or @(Import-Csv -LiteralPath $csvPath).Count -ne $expectedCount) {
        $measurementStatus = 'failed'
    }
}
$isSuccessful = (@($gpuRows | Where-Object Status -ne 'passed').Count -eq 0 -and
    @($results | Where-Object Status -ne 'passed').Count -eq 0 -and
    $ragdollStatus -ne 'failed' -and
    $auditStatus -ne 'failed' -and $measurementStatus -ne 'failed')
[pscustomobject]@{
    Commit = $revision; Changes = $changes; Configurations = $Configuration; Phases = $Phase
    SkipBuild = [bool]$SkipBuild; SkipPerformance = [bool]$SkipPerformance
    FullSelection = ($Configuration.Count -eq 2 -and $Phase -contains 'EI09' -and -not $SkipBuild -and -not $SkipPerformance)
    Succeeded = $isSuccessful; RagdollContact = $ragdollStatus; RagdollCases = @($ragdollRows); Audit = $auditStatus; Measurements = $measurementStatus
    Results = $results; GPUBackends = @($gpuRows)
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'summary.json') -Encoding UTF8
if (-not $isSuccessful) { exit 1 }
exit 0