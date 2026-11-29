[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",
    [ValidateRange(1, 200)]
    [int]$Samples = 30,
    [ValidateRange(0, 50)]
    [int]$Warmups = 2,
    [string]$OutputDirectory,
    [switch]$EnableCounters
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$repo = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$workingDirectory = Join-Path $repo "Root/Root"
$buildDirectory = Join-Path $repo "Root/x64/$Configuration"
$executable = (Resolve-Path (Join-Path $buildDirectory "Root.exe")).Path
$commit = & git -C $repo rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw "Could not read the Git commit." }
$changes = @(& git -C $repo status --porcelain)
if ($LASTEXITCODE -ne 0) { throw "Could not read the Git working tree." }

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $buildDirectory ("gpu-fluid-" + (Get-Date -Format "yyyyMMdd-HHmmss-fff"))
}
$output = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
$binaryHash = (Get-FileHash -LiteralPath $executable -Algorithm SHA256).Hash
$invariant = [Globalization.CultureInfo]::InvariantCulture
$tests = [ordered]@{ sph = "--test-gpu-sph"; grid = "--test-gpu-sdf-fluid"; render = "--test-gpu-sph-render" }
$particlePasses = @("clear", "build", "density", "force", "integrate")
$passes = @{
    fixed = $particlePasses
    adaptive = $particlePasses + @("cfl_begin", "cfl_reduce", "cfl_choose")
    grid = @("grid_update", "particle_update")
}
$cpuPhases = @("dispatch", "barrier", "gl_flush", "readback_request", "readback_wait",
    "draw", "draw_query_wait", "gl_finish", "swap_buffers")
$caseCpuPhases = @("dispatch", "barrier", "gl_flush", "readback_request", "readback_wait", "gl_finish")
$cpuScenarios = @{ sph = "sph_test"; grid = "grid_fluid_test"; render = "sph_render_test" }

function Get-Fields([string]$Line) {
    $fields = @{}
    foreach ($pair in ($Line.Substring($Line.IndexOf(" ") + 1) -split ', (?=[a-z_]+=)')) {
        $key, $value = $pair -split '=', 2
        $fields[$key] = $value
    }
    return $fields
}

function New-TimingRow($Context, [int]$Run, [string]$Suite, [string]$Mode, [string]$Scenario,
    [string]$Phase, [string]$Scope, [string]$Settings, [string]$CallCount, [string]$Timing) {
    $value = 0.0
    $status = "missing"
    $milliseconds = $null
    if ($CallCount -eq "0") {
        $status = "not_executed"
    }
    elseif ([double]::TryParse($Timing, [Globalization.NumberStyles]::Float, $invariant, [ref]$value) -and
        -not [double]::IsNaN($value) -and -not [double]::IsInfinity($value) -and $value -ge 0) {
        $status = "ready"
        $milliseconds = $value
    }
    return [pscustomobject][ordered]@{
        Run = $Run
        Backend = $Context.backend
        GPU = $Context.gpu
        Driver = $Context.driver
        Configuration = $Configuration
        Commit = $commit
        Dirty = ($changes.Count -ne 0)
        BinarySHA256 = $binaryHash
        Counters = [bool]$EnableCounters
        CPUProfiling = $true
        GPUPassProfiling = $true
        Warmups = $Warmups
        Suite = $Suite
        Mode = $Mode
        Scenario = $Scenario
        Phase = $Phase
        Scope = $Scope
        Settings = $Settings
        Calls = $CallCount
        Status = $status
        Milliseconds = $milliseconds
    }
}

$environment = @{
    RAVEN_GPU_FLUID_BENCHMARK = "1"
    RAVEN_GPU_FLUID_CPU_PROFILE = "1"
    RAVEN_GPU_SPH_PROFILE = "1"
    RAVEN_GPU_GRID_FLUID_PROFILE = "1"
    RAVEN_GPU_FLUID_COUNTERS = $(if ($EnableCounters) { "1" } else { "0" })
}
$saved = @{}
$rows = [Collections.Generic.List[object]]::new()
Push-Location -LiteralPath $workingDirectory
try {
    foreach ($name in $environment.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $environment[$name])
    }
    foreach ($run in (1..($Warmups + $Samples))) {
        $isWarmup = $run -le $Warmups
        foreach ($suite in $tests.Keys) {
            $log = Join-Path $output ("{0:D3}-{1}.log" -f $run, $suite)
            & $executable $tests[$suite] *> $log
            if ($LASTEXITCODE -ne 0) { throw "$suite exited with $LASTEXITCODE. See $log" }
            if ($isWarmup) { continue }

            $lines = Get-Content -LiteralPath $log
            $contextLine = @($lines | Where-Object { $_ -like 'fluid_benchmark_context *' })
            if ($contextLine.Count -ne 1) { throw "Missing or duplicate OpenGL context information in $log." }
            $context = Get-Fields $contextLine[0]
            $cases = @($lines | Where-Object { $_ -like 'fluid_benchmark_case *' })
            if (($suite -eq "sph" -and $cases.Count -ne 9) -or ($suite -eq "grid" -and $cases.Count -ne 1)) {
                throw "Expected benchmark cases are missing in $log."
            }
            $gpu = @{}
            $cpu = @{}
            $caseCpu = @{}
            foreach ($line in $lines) {
                if ($line -match '^(sph_pass_profile|grid_fluid_pass_profile) ') {
                    $fields = Get-Fields $line
                    if (-not $fields.ContainsKey("pass")) { continue }
                    $mode = if ($line.StartsWith("grid_")) { "grid" } else { $fields.mode }
                    $gpu["$mode/$($fields.scenario)/$($fields.pass)"] = $fields
                }
                elseif ($line -like 'fluid_cpu_profile *') {
                    $fields = Get-Fields $line
                    $cpu[$fields.phase] = $fields
                }
                elseif ($line -like 'fluid_benchmark_cpu_case *') {
                    $fields = Get-Fields $line
                    $caseCpu["$($fields.mode)/$($fields.scenario)/$($fields.phase)"] = $fields
                }
            }
            foreach ($caseLine in $cases) {
                $case = Get-Fields $caseLine
                $settings = $caseLine.Substring($caseLine.IndexOf(" ") + 1)
                foreach ($phase in $passes[$case.mode]) {
                    $fields = $gpu["$($case.mode)/$($case.scenario)/$phase"]
                    $count = if ($null -ne $fields) {
                        if ($case.mode -eq "grid") { "1" } else { $fields.dispatches }
                    }
                    $timing = if ($null -ne $fields) { $fields.gpu_ms }
                    $scope = if ($case.mode -eq "adaptive") { "frame_pass_sum" } else { "sampled_step_pass" }
                    $rows.Add((New-TimingRow $context ($run - $Warmups) $suite $case.mode $case.scenario $phase $scope $settings $count $timing))
                }
                if ($suite -eq "sph") {
                    foreach ($phase in $caseCpuPhases) {
                        $fields = $caseCpu["$($case.mode)/$($case.scenario)/$phase"]
                        $count = if ($null -ne $fields) { $fields.calls }
                        $timing = if ($null -ne $fields) { $fields.cpu_ms }
                        $rows.Add((New-TimingRow $context ($run - $Warmups) $suite $case.mode $case.scenario $phase "case_cpu_sum" $settings $count $timing))
                    }
                }
            }
            foreach ($phase in $cpuPhases) {
                $fields = $cpu[$phase]
                $count = if ($null -ne $fields) { $fields.calls }
                $timing = if ($null -ne $fields) { $fields.cpu_ms }
                $rows.Add((New-TimingRow $context ($run - $Warmups) $suite "cpu" $cpuScenarios[$suite] $phase "suite_call_sum" ($cases -join " | ") $count $timing))
            }
        }
        Write-Verbose ("Completed run {0}/{1}" -f $run, ($Samples + $Warmups))
    }
}
finally {
    foreach ($name in $saved.Keys) {
        [Environment]::SetEnvironmentVariable($name, $saved[$name])
    }
    Pop-Location
}

$rows | Export-Csv -LiteralPath (Join-Path $output "samples.csv") -NoTypeInformation -Encoding UTF8
$groupFields = @("Backend", "GPU", "Driver", "Configuration", "Commit", "Dirty", "BinarySHA256", "Counters",
    "CPUProfiling", "GPUPassProfiling", "Warmups", "Suite", "Mode", "Scenario", "Phase", "Scope", "Settings")
$summary = foreach ($group in ($rows | Group-Object -Property $groupFields)) {
    $first = $group.Group[0]
    $values = @($group.Group | Where-Object Status -eq "ready" | ForEach-Object Milliseconds | Sort-Object)
    $count = $values.Count
    $median = $null
    $p95 = $null
    if ($count -gt 0) {
        $lower = [int][Math]::Floor(($count - 1) / 2)
        $upper = [int][Math]::Floor($count / 2)
        $median = ($values[$lower] + $values[$upper]) / 2
        # Nearest rank. Missing samples never contribute zeros to either statistic.
        $p95 = $values[[int][Math]::Ceiling(0.95 * $count) - 1]
    }
    $record = [ordered]@{}
    foreach ($field in $groupFields) { $record[$field] = $first.$field }
    $record.Samples = $group.Count
    $record.Valid = $count
    $record.Missing = @($group.Group | Where-Object Status -eq "missing").Count
    $record.NotExecuted = @($group.Group | Where-Object Status -eq "not_executed").Count
    $record.MedianMs = $median
    $record.P95Ms = $p95
    [pscustomobject]$record
}
$summary | Export-Csv -LiteralPath (Join-Path $output "summary.csv") -NoTypeInformation -Encoding UTF8
Write-Output $output
