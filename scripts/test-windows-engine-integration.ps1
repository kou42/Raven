[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')][string[]]$Configuration = @('Debug','Release'),
    [ValidateSet('EI01','EI02','EI03','EI04','EI05','EI06','EI07','EI08','EI09')][string[]]$Phase = @('EI01','EI02','EI03','EI04','EI05','EI06','EI07','EI08','EI09'),
    [string]$OutputDirectory,
    [switch]$SkipBuild,
    [switch]$SkipPerformance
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
    param([string]$Name, [string]$Config, [string]$Script, [string[]]$Arguments, [string]$Marker)
    $log = Join-Path $output "$Name-$Config.log"
    $start = Get-Date
    $exitCode = -1
    $status = 'blocked'
    try {
        # 独立プロセスを用いて、子scriptのexitや環境変数変更を親へ伝播させない。
        & (Get-Process -Id $PID).Path -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot $Script) @Arguments *> $log
        $exitCode = $LASTEXITCODE
        $status = 'failed'
        if ($exitCode -eq 0 -and (Test-Path -LiteralPath $log) -and
            ([string]::IsNullOrEmpty($Marker) -or (Select-String -LiteralPath $log -SimpleMatch $Marker -Quiet))) {
            $status = 'passed'
        }
    } catch {
        $_ | Out-File -LiteralPath $log -Append
    }
    $results.Add([pscustomobject]@{
        Name = $Name; Configuration = $Config; Status = $status; ExitCode = $exitCode
        Seconds = ((Get-Date) - $start).TotalSeconds; Log = $log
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
        Invoke-Check 'math' $config 'test-windows-math.ps1' @('-Configuration',$config) "$config passed"
    }
    if ($config -eq 'Debug' -and @($Phase | Where-Object { $_ -in 'EI01','EI06','EI08','EI09' }).Count -gt 0) {
        Invoke-Check 'scene' $config 'test-windows-scene.ps1' @('-SkipBuild','-SkipBootstrap') 'Scene regression tests passed.'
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
[pscustomobject]@{
    Commit = $revision; Changes = $changes; Configurations = $Configuration; Phases = $Phase
    SkipBuild = [bool]$SkipBuild; SkipPerformance = [bool]$SkipPerformance
    FullSelection = ($Configuration.Count -eq 2 -and $Phase -contains 'EI09' -and -not $SkipBuild -and -not $SkipPerformance)
    Results = $results
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'summary.json') -Encoding UTF8
if ($Phase -contains 'EI09') {
    $auditLog = Join-Path $output 'include-audit.log'
    & python (Join-Path $PSScriptRoot 'audit-cs0-includes.py') --commit $revision --report (Join-Path $output 'include-audit.md') --json (Join-Path $output 'include-audit.json') *> $auditLog
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Dependency audit failed. See $auditLog"
        exit 1
    }
}
if (@($gpuRows | Where-Object Status -ne 'passed').Count -gt 0 -or
    @($results | Where-Object Status -ne 'passed').Count -gt 0) { exit 1 }
exit 0
