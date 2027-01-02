<#
.SYNOPSIS
GPU実機で、独立した物理ライブラリのGPU計算と、Raven本体の計算の統合テストを実行し、結果と時間を記録する。

.DESCRIPTION
合否、GPU名、ドライバー、時間を出力先のresults.jsonとログへ書く。1件が失敗しても残りを続け、最後に失敗の件数を表示する。
GPUがない環境では、Vulkanは失敗し、DirectX 12はWARPで動く。どのGPUで動いたかは、各ログの最初の行で確認する。
#>
[CmdletBinding()]
param(
    [ValidateSet('opengl', 'vulkan', 'dx12')]
    [string[]]$Backends = @('opengl', 'vulkan', 'dx12'),
    # チェックアウトの外の、新しいフォルダ。
    [Parameter(Mandatory)]
    [string]$OutputDirectory,
    # VULKAN_SDKが設定されていない場合に、固定した版をRavenのキャッシュへ取得する。
    [switch]$InstallVulkanSdk,
    [switch]$SkipIntegration,
    [ValidateRange(10, 3600)]
    [int]$TimeoutSeconds = 600
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
# 区切り文字まで比べる。名前の先頭が同じだけの隣のフォルダは、チェックアウトの外である。
if ("$output\".StartsWith("$repo\", [StringComparison]::OrdinalIgnoreCase)) { throw 'Choose an output directory outside the checkout.' }
if (Test-Path -LiteralPath $output) { throw "The output directory already exists: $output" }
$null = New-Item -ItemType Directory -Path $output
$results = [Collections.Generic.List[object]]::new()

# 1つのプログラムを実行し、標準出力と標準エラー、終了コード、時間を残す。
function Invoke-Recorded([string]$Name, [string]$File, [string[]]$Arguments, [string]$Directory = $output, [int]$Limit = $TimeoutSeconds) {
    $log = Join-Path $output "$Name.log"
    $errorLog = Join-Path $output "$Name.err.log"
    $options = @{ FilePath = $File; WorkingDirectory = $Directory; PassThru = $true; NoNewWindow = $true
        RedirectStandardOutput = $log; RedirectStandardError = $errorLog }
    if ($Arguments.Count -gt 0) {
        $options.ArgumentList = @($Arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } })
    }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process @options
    # 終了コードを後から読めるように、終了の前にHandleを取得する。
    $null = $process.Handle
    if ($process.WaitForExit($Limit * 1000)) {
        $exit = $process.ExitCode
    } else {
        Stop-Process -Id $process.Id -Force
        $exit = 'timeout'
    }
    $results.Add([pscustomobject]@{ name = $Name; exit = $exit; seconds = [math]::Round($watch.Elapsed.TotalSeconds, 2) })
    Write-Host "$Name exit=$exit $([math]::Round($watch.Elapsed.TotalSeconds, 2))s"
    if ($exit -ne 0) {
        Get-Content -LiteralPath $log, $errorLog -Tail 15 -ErrorAction SilentlyContinue | Write-Host
    }
    return $exit -eq 0
}

$usesSdk = $Backends -contains 'opengl' -or $Backends -contains 'vulkan' -or $SkipIntegration -eq $false
if ($usesSdk) {
    & (Join-Path $PSScriptRoot 'bootstrap-windows-build.ps1') -InstallVulkanSdk:$InstallVulkanSdk
}
$videoControllers = @(Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion, DriverDate)
$processor = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name
$system = Get-CimInstance Win32_OperatingSystem | Select-Object Caption, Version, BuildNumber

# 独立した物理ライブラリ。GLFWは、上の準備で取得したRaven用のファイルを使う。
$tools = New-Item -ItemType Directory -Path (Join-Path $output 'tools')
$glfw = Join-Path $tools.FullName 'glfw.cmake'
$include = (Join-Path $repo 'Root/Root/include').Replace('\', '/')
$library = (Join-Path $repo 'Root/Root/lib/glfw3.lib').Replace('\', '/')
@"
add_library(glfw STATIC IMPORTED GLOBAL)
set_target_properties(glfw PROPERTIES IMPORTED_LOCATION "$library" INTERFACE_INCLUDE_DIRECTORIES "$include"
    INTERFACE_LINK_LIBRARIES "opengl32;gdi32;user32;shell32")
"@ | Set-Content -LiteralPath $glfw -Encoding utf8
# PATHのCMakeがないか古い場合は、Visual Studioに含まれるものを使う。
$candidates = @(Get-Command cmake -CommandType Application -ErrorAction SilentlyContinue | ForEach-Object { $_.Source })
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (Test-Path -LiteralPath $vswhere) {
    $candidates += @(& $vswhere -latest -products * -find 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
}
$cmake = $null
foreach ($candidate in $candidates) {
    if ([string](& $candidate --version | Select-Object -First 1) -match '(\d+\.\d+(\.\d+)?)' -and [version]$Matches[1] -ge [version]'3.24') {
        $cmake = $candidate
        break
    }
}
if ($null -eq $cmake) { throw 'CMake 3.24 or later was not found.' }
Write-Host "CMake: $cmake"
$build = Join-Path $output 'build'
$consumer = Join-Path $output 'consumer'
Copy-Item -Recurse -LiteralPath (Join-Path $repo 'Root/Tests/PhysicsStandalone/ConsumerGPU') -Destination (Join-Path $tools.FullName 'consumer')
$backendOptions = @($Backends | ForEach-Object { "-DRAVEN_PHYSICS_ENABLE_GPU_$($_.ToUpperInvariant())=ON" })
if ($Backends -contains 'opengl') {
    $backendOptions += "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=$($glfw.Replace('\', '/'))"
}
$generator = @('-G', 'Visual Studio 17 2022', '-A', 'x64')
$null = Invoke-Recorded 'configure' $cmake (@('-S', $repo, '-B', $build) + $generator + $backendOptions + @(
    '-DRAVEN_BUILD_PHYSICS_STANDALONE=ON', '-DRAVEN_PHYSICS_ENABLE_GPU=ON', '-DRAVEN_PHYSICS_BUILD_TESTS=ON')) -Limit 1800
$null = Invoke-Recorded 'consumer-configure' $cmake (@('-S', (Join-Path $tools.FullName 'consumer'), '-B', $consumer) + $generator +
    $backendOptions + @("-DRAVEN_SOURCE_DIR=$($repo.Replace('\', '/'))")) -Limit 1800
$tests = @{ opengl = 'PhysicsStandalonePHS08OpenGL'; vulkan = 'PhysicsStandalonePGB03Vulkan'; dx12 = 'PhysicsStandalonePGB05DX12' }
foreach ($configuration in 'Debug', 'Release') {
    $targets = @($Backends | ForEach-Object { $tests[$_] })
    $built = Invoke-Recorded "build-$configuration" $cmake (@('--build', $build, '--config', $configuration, '--parallel', '--target') + $targets) -Limit 3600
    if ($built) {
        foreach ($backend in $Backends) {
            $executable = Join-Path $build "Root/Tests/PhysicsStandalone/$configuration/$($tests[$backend]).exe"
            $null = Invoke-Recorded "standalone-$backend-$configuration" $executable @()
        }
    }
}
if (Invoke-Recorded 'consumer-build' $cmake @('--build', $consumer, '--config', 'Release', '--parallel') -Limit 3600) {
    $ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
    $null = Invoke-Recorded 'consumer' $ctest @('--test-dir', $consumer, '-C', 'Release', '--output-on-failure', '--no-tests=error')
}
# 時間の計測は、ほかの処理が動いていないときに、Releaseだけで行う。
foreach ($backend in $Backends) {
    $executable = Join-Path $build "Root/Tests/PhysicsStandalone/Release/$($tests[$backend]).exe"
    if (Test-Path -LiteralPath $executable) {
        $null = Invoke-Recorded "benchmark-$backend" $executable @('--benchmark')
    }
}

# Raven本体の統合テスト。計算ごとに別のプロセスで実行する。
if ($SkipIntegration -eq $false) {
    $shaders = Join-Path $repo 'Root/Root/Raven/Assets/Shaders'
    $shaderOutput = (New-Item -ItemType Directory -Force -Path (Join-Path $repo 'Root/Tests/x64/ComputeShaders')).FullName
    $glslc = Join-Path $env:VULKAN_SDK 'Bin/glslc.exe'
    $dxc = Join-Path $env:VULKAN_SDK 'Bin/dxc.exe'
    $testShaders = Join-Path $repo 'Root/Tests/ComputeShaders'
    $sources = @{
        'DenseSDF' = "$shaders/DenseSDF"; 'SparseSDF' = "$shaders/SparseSDF"; 'Reduction' = "$shaders/Compute/Reduction"
        'GridPoisson' = "$shaders/Compute/GridPoisson"; 'AMRDiffusion1D' = "$shaders/Compute/AMRDiffusion1D"
        'Scan-64' = "$shaders/Compute/Scan"; 'IndirectArguments' = "$shaders/Compute/IndirectArguments"
        'StreamCompaction' = "$shaders/Compute/StreamCompaction"; 'IndirectCheck' = "$testShaders/IndirectCheck"
    }
    foreach ($name in $sources.Keys) {
        $defines = @(if ($name -eq 'Scan-64') { '-DSCAN_WORKGROUP_SIZE=64' })
        & $glslc '-DRAVEN_VULKAN=1' @defines "$($sources[$name]).comp" -o "$shaderOutput/$name.spv"
        if ($LASTEXITCODE -ne 0) { throw "$name SPIR-V compilation failed." }
        & $dxc -nologo -T cs_6_0 -E CSMain -Gis @defines "$($sources[$name]).hlsl" -Fo "$shaderOutput/$name.dxil"
        if ($LASTEXITCODE -ne 0) { throw "$name DXIL compilation failed." }
    }
    foreach ($stage in 'comp', 'vert', 'frag') {
        & $glslc "$testShaders/Smoke.$stage" -o "$shaderOutput/Smoke.$stage.spv"
        if ($LASTEXITCODE -ne 0) { throw "Smoke.$stage SPIR-V compilation failed." }
    }
    foreach ($stage in 'cs', 'vs', 'ps') {
        & $dxc -nologo -T "${stage}_6_0" -E "$($stage.ToUpperInvariant())Main" "$testShaders/Smoke.hlsl" -Fo "$shaderOutput/Smoke.$stage.dxil"
        if ($LASTEXITCODE -ne 0) { throw "Smoke.$stage DXIL compilation failed." }
    }
    $powershell = (Get-Process -Id $PID).Path
    foreach ($configuration in 'Release', 'Debug') {
        if ((Invoke-Recorded "integration-build-$configuration" $powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
            (Join-Path $PSScriptRoot 'build-windows.ps1'), '-Configuration', $configuration, '-RavenUIGPUTest', '-SkipBootstrap') -Limit 3600) -eq $false) {
            continue
        }
        $executable = Join-Path $repo "Root/x64/$configuration/RavenUIGPUTests.exe"
        $previous = $env:RAVEN_RHI_VALIDATION
        $env:RAVEN_RHI_VALIDATION = if ($configuration -eq 'Debug') { '1' } else { '0' }
        try {
            foreach ($backend in $Backends) {
                foreach ($argument in "--$backend-compute", "--dense-sdf=$backend", "--sparse-sdf=$backend", "--reduction=$backend",
                    "--poisson=$backend", "--amr-diffusion=$backend") {
                    $name = 'integration' + ($argument -replace '[^a-z0-9]+', '-') + "-$configuration"
                    $null = Invoke-Recorded $name $executable @($argument) (Join-Path $repo 'Root/Root')
                }
            }
        } finally {
            $env:RAVEN_RHI_VALIDATION = $previous
        }
    }
}

[ordered]@{
    commit = [string](& git -C $repo rev-parse HEAD)
    changes = @(& git -C $repo status --porcelain)
    backends = $Backends
    videoControllers = $videoControllers
    processor = $processor
    operatingSystem = $system
    results = $results
} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'results.json') -Encoding utf8
$failures = @($results | Where-Object { $_.exit -ne 0 })
Write-Host "$($results.Count - $failures.Count) of $($results.Count) passed. Output: $output"
if ($failures.Count -ne 0) { exit 1 }
