[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Large Scale Optimization ロードマップ（Phase 3、LO01〜LO04 と Advanced Candidates の LA00〜LA04）のテストと計測を MSVC x64 でビルド・実行します。
# テストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\large-scale-optimization\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
# LO01 / LO04: CVT（OptimizeCvt2D / EvaluateCvt2D）を使うため、test-windows-math.ps1 の $samplingSources と同じ Geometry の .cpp をリンクします。
$samplingSources = (@(
    'Geometry\Core\GeometryResult.cpp',
    'Geometry\Core\PolygonList.cpp',
    'Geometry\Topology\HalfEdgeMesh.cpp',
    'Geometry\Topology\QuadEdgeMesh.cpp',
    'Geometry\Topology\TopologyConversion.cpp',
    'Geometry\Topology\TopologyValidation.cpp',
    'Math\Precision\RobustPredicate.cpp',
    'Geometry\Delaunay\TriangleConnectivity2D.cpp',
    'Geometry\Voronoi\BoundedVoronoi2D.cpp',
    'Geometry\Voronoi\FortuneVoronoi2D.cpp',
    'Geometry\Voronoi\VoronoiPolygon2D.cpp',
    'Geometry\Voronoi\VoronoiQueries2D.cpp',
    'Geometry\Sampling\Sampling.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
$tests = [ordered]@{
    # LO02 / LO03: 動的次元 L-BFGS と Newton-CG はテンプレート（.h + .inl）のみです。
    'LargeScaleOptimizationLbfgsTests' = ''
    'LargeScaleOptimizationNewtonCgTests' = ''
    # LA01: trust region 型 Newton-CG（テンプレートのみ）。
    'LargeScaleOptimizationTrustRegionTests' = ''
    # LA02: 前処理付き trust region 型 Newton-CG（テンプレートのみ）。
    'LargeScaleOptimizationPreconditionedTrustRegionTests' = ''
    # LA03: 変数 scaling（前処理付き L-BFGS・line search 型 Newton-CG、DiagonalScaling。テンプレートのみ）。
    'LargeScaleOptimizationScalingTests' = ''
    # LO04: Application（CVT）。
    'LargeScaleOptimizationCvtTests' = $samplingSources
    # LA04: CVT での比較（LA01〜LA03 の解法と前処理、Geometry の .cpp が必要）。
    'LargeScaleOptimizationCvtComparisonTests' = $samplingSources
}
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    'type nul > build.log'
)
foreach ($name in $tests.Keys) {
    $batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$name.cpp`" $($tests[$name]) /Fe:$name.exe >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    # NoDefaultCurrentDirectoryInExePath が有効な環境でも起動できるよう、.\ を付けます。
    $batch += ".\$name.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
# LO01: 計測。判定は Check で行うため Debug でも実行します（Debug は問題を小さくした --quick）。時間を読むのは Release の benchmarks.log です。
$benchmarkArguments = if ($Configuration -eq 'Release') { '' } else { ' --quick' }
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\LargeScaleOptimizationBenchmarks.cpp`" $samplingSources /Fe:LargeScaleOptimizationBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\LargeScaleOptimizationBenchmarks.exe$benchmarkArguments > benchmarks.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
# LA00: Advanced Candidates の計測（Math ヘッダーのみ）。Debug は --quick。
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\LargeScaleOptimizationAdvancedBenchmarks.cpp`" /Fe:LargeScaleOptimizationAdvancedBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\LargeScaleOptimizationAdvancedBenchmarks.exe$benchmarkArguments > advanced-benchmarks.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'large-scale-optimization-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    # 前回実行の計測結果を今回の結果として表示しないよう消しておきます。
    Remove-Item -LiteralPath 'benchmarks.log' -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath 'advanced-benchmarks.log' -ErrorAction SilentlyContinue
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        Get-Content 'build.log' | Select-String 'error|warning' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if (Test-Path 'benchmarks.log') { Get-Content 'benchmarks.log' }
    if (Test-Path 'advanced-benchmarks.log') { Get-Content 'advanced-benchmarks.log' }
    if ($result -ne 0) { throw "Large Scale Optimization verification failed (exit=$result). Logs: $output" }
    Write-Output "Large Scale Optimization $Configuration passed. Logs: $output"
}
finally { Pop-Location }
