[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Computational Science ロードマップ Phase 5（Continuum、CM01〜CM05、Advanced Candidates CA01〜CA06）と PSI08 の独立診断、PSI10B の線形解法の比較のテストを MSVC x64 でビルド・実行します。
# Continuum のテストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\continuum\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$continuum = "$repo\Root\Root\Raven\Physics\Continuum"
# CM01: 材料は ContinuumTypes.cpp と LinearElasticMaterial.cpp だけを使います（Math/Tensor はヘッダーのみ）。
# CM02: 要素の LinearTetElement.cpp を追加します（Math/Geometry はヘッダーのみ）。
# CM03: 組み立ての LinearElasticAssembly.cpp と静的求解の LinearElasticStatic.cpp を追加します（Math の CSR・PCG はヘッダーのみ）。
# CA02: 動的時間積分の LinearElasticDynamics.cpp を追加します。
# CA03: Neo-Hookean 材料の NeoHookeanMaterial.cpp を追加します。
# CA04: 有限変形の HyperelasticTetElement.cpp と HyperelasticStatic.cpp を追加します（Math の最適化はヘッダーのみ）。
# CA05: 行列を作らない剛性作用素の LinearElasticMatrixFree.cpp を追加します。
# CA06: 平均節点圧力（Bonet & Burton）の剛性組み立て AveragedNodalPressure.cpp を追加します。
$continuumSources = (@('ContinuumTypes.cpp', 'LinearElasticMaterial.cpp', 'LinearTetElement.cpp', 'LinearElasticAssembly.cpp', 'LinearElasticStatic.cpp', 'LinearElasticDynamics.cpp', 'NeoHookeanMaterial.cpp', 'HyperelasticTetElement.cpp', 'HyperelasticStatic.cpp', 'LinearElasticMatrixFree.cpp', 'AveragedNodalPressure.cpp') | ForEach-Object { "`"$continuum\$_`"" }) -join ' '
# CM04: 自重の問題 (c) は VolumeAsset から入力を作るため、テストだけが Geometry の .cpp と厳密述語をリンクします（Continuum の製品コードは Geometry に依存しません）。
$geometry = "$repo\Root\Root\Raven\Geometry"
$volumeSources = ((@('Core\GeometryResult.cpp', 'Core\PolygonList.cpp', 'Topology\HalfEdgeMesh.cpp', 'Topology\QuadEdgeMesh.cpp', 'Topology\TopologyConversion.cpp', 'Topology\TopologyValidation.cpp', 'Spatial\Spatial3D.cpp', 'Tetrahedral\Tetrahedral3D.cpp', 'Volumetric\Volumetric.cpp', 'Volumetric\VolumeAsset.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' ') + " `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`""
# PSI08: 独立診断のテストだけが、診断本体と Conservation の Core・Observation をリンクします（ソルバーの .cpp は Conservation に依存しません）。
$conservation = "$repo\Root\Root\Raven\Physics\Conservation"
$conservationSources = "`"$continuum\ContinuumConservation.cpp`" " + ((@('Core\ConservationContext.cpp', 'Core\ConservedQuantity.cpp', 'Observation\ConservationCollector.cpp', 'Observation\ConservationSnapshot.cpp') | ForEach-Object { "`"$conservation\$_`"" }) -join ' ')
# PSI10B: 解法の比較だけが、Physics の Poisson・陰的輸送・線形解法・Multigrid をリンクします（Math の解法はヘッダーのみ）。
$comparisonSources = "$conservationSources " + ((@(
    'Physics\Numerical\Transport\ImplicitGridTransportOperator.cpp',
    'Physics\Numerical\Transport\Scheme\TransportSchemes.cpp',
    'Physics\Numerical\Grid\SparseTileGrid.cpp',
    'Physics\Numerical\Grid\GridGeometry.cpp',
    'Physics\Numerical\Grid\GridLayout.cpp',
    'Physics\Numerical\Operators\GridDifferential.cpp',
    'Physics\Numerical\Linear\PoissonOperator.cpp',
    'Physics\Numerical\Linear\LinearSolver.cpp',
    'Physics\Numerical\Linear\GeometricMultigrid.cpp',
    'Physics\Numerical\Linear\MultigridKernels.cpp',
    'Physics\Numerical\Execution\CPU\CpuDotProduct.cpp',
    'Core\Jobs\Graph\JobGraphBuilder.cpp',
    'Core\Jobs\Graph\JobGraphExecutor.cpp',
    'Core\Jobs\Graph\JobGraphExecution.cpp',
    'Core\Jobs\Graph\CompiledJobGraph.cpp',
    'Graph\Core\AdjacencySnapshot.cpp',
    'Graph\Core\GraphResult.cpp',
    'Core\Jobs\JobSystem.cpp',
    'Core\Memory\HeapAllocator.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' ')
$tests = [ordered]@{
    'ContinuumMaterialTests' = $continuumSources
    'ContinuumElementTests' = $continuumSources
    'ContinuumAssemblyTests' = $continuumSources
    'ContinuumElasticityTests' = "$continuumSources $volumeSources"
    'ContinuumDynamicsTests' = $continuumSources
    'ContinuumNeoHookeanTests' = $continuumSources
    'ContinuumHyperelasticTests' = $continuumSources
    'ContinuumMatrixFreeTests' = $continuumSources
    'ContinuumLockingTests' = $continuumSources
    'ContinuumConservationTests' = "$continuumSources $conservationSources"
    'PhysicsNumericalComparisonTests' = "$continuumSources $comparisonSources"
    # 材料が使う既存 Math/Tensor の回帰（ヘッダーのみ）。
    'MathFourthOrderTensorTests' = ''
    # CM05: Baseline §11 の既存回帰。Math Tensor の統合検証（2 翻訳単位と厳密述語）と Geometry Volumetric（CM04 (c) の入力側）。
    'MathTensorIntegrationTests' = "`"$repo\Root\Tests\MathTensorIntegrationSecondUnit.cpp`" `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`""
    'GeometryVolumetricTests' = $volumeSources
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
    $batch += ".\$name.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
# CM05: 計測。Debug は寸法を小さくした --quick で判定だけを行い、時間を読むのは Release の benchmarks.log です。
$benchmarkArguments = ''
if ($Configuration -eq 'Debug') { $benchmarkArguments = ' --quick' }
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\ContinuumBenchmarks.cpp`" $continuumSources /Fe:ContinuumBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\ContinuumBenchmarks.exe$benchmarkArguments > benchmarks.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
# CA01: Advanced Candidates の計測（角柱の PCG 停滞、組立の内訳、ν 依存）。benchmarks.log に追記します。
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\ContinuumAdvancedBenchmarks.cpp`" $continuumSources /Fe:ContinuumAdvancedBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\ContinuumAdvancedBenchmarks.exe$benchmarkArguments >> benchmarks.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'continuum-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    Remove-Item -LiteralPath 'benchmarks.log' -ErrorAction SilentlyContinue
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        # 新規 Continuum ファイル由来の警告を確認できるよう、Continuum を含む警告行とエラー行を表示します。
        Get-Content 'build.log' | Select-String 'error|warning' | Select-String 'Continuum|error' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if (Test-Path 'benchmarks.log') { Get-Content 'benchmarks.log' }
    if ($result -ne 0) { throw "Continuum verification failed (exit=$result). Logs: $output" }
    Write-Output "Continuum $Configuration passed. Logs: $output"
}
finally { Pop-Location }
