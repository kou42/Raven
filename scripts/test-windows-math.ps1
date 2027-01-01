[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [switch]$Strict,
    [switch]$LinearSolverBenchmark,
    [switch]$LinearSolverAllocationBenchmark,
    [switch]$TestsOnly
)
$ErrorActionPreference = 'Stop'
if ($TestsOnly -and ($LinearSolverBenchmark -or $LinearSolverAllocationBenchmark)) {
    throw 'TestsOnly cannot be used with a solver benchmark option.'
}
if ($LinearSolverBenchmark -and $LinearSolverAllocationBenchmark) {
    throw 'Select one linear solver benchmark per invocation.'
}
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\math\$Configuration"
if ($LinearSolverBenchmark) {
    $output = Join-Path $repo "artifacts\math\linear-solver\$Configuration"
}
if ($LinearSolverAllocationBenchmark) {
    $output = Join-Path $repo "artifacts\math\linear-solver-allocation\$Configuration"
}
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
# Stage 8 のテストとベンチマークは .cpp（CPU 判定・SIMD ディスパッチ・SoA 変換・引数還元・厳密述語）を一緒にコンパイルします。
$stage8Sources = @('SIMD\CpuFeatures.cpp', 'SIMD\SimdDispatch.cpp', 'SIMD\SimdLayout.cpp', 'Precision\ArgumentReduction.cpp', 'Precision\RobustPredicate.cpp' | ForEach-Object { "`"$repo\Root\Root\Raven\Math\$_`"" }) -join ' '
# Geometry / Tensor の統合検証（V01）: -Strict 指定時だけ、G/T 系のテストを警告をエラーにし（/WX）、浮動小数点の縮約・再結合を禁止して（/fp:strict）
# もう一度ビルド・実行します。既定の動作は変えません。厳密述語は FMA 縮約などの影響を受けないことを、この設定でも確認するためです。
$robustPredicateSource = "`"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`""
$integrationSources = "`"$repo\Root\Tests\MathTensorIntegrationSecondUnit.cpp`" $robustPredicateSource"
# CSV01 は Physics のシリアル求解を実行するため、実装と CPU 実行経路のリンク依存を含めます。
$linearSolverSources = (@('Physics\Numerical\Linear\LinearSolver.cpp', 'Physics\Numerical\Execution\CPU\CpuDotProduct.cpp', 'Core\Jobs\JobSystem.cpp',
    'Core\Jobs\Graph\JobGraphBuilder.cpp',
    'Core\Jobs\Graph\JobGraphExecutor.cpp',
    'Core\Jobs\Graph\JobGraphExecution.cpp',
    'Core\Jobs\Graph\CompiledJobGraph.cpp',
    'Graph\Core\AdjacencySnapshot.cpp',
    'Graph\Core\GraphResult.cpp') | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
# Computational Geometry Stage 0（CG01–CG03）: Geometry/Core と Geometry/Topology の .cpp を一緒にコンパイルします。
$geometrySources = (@('Core\GeometryResult.cpp', 'Core\PolygonList.cpp', 'Topology\HalfEdgeMesh.cpp', 'Topology\QuadEdgeMesh.cpp', 'Topology\TopologyConversion.cpp', 'Topology\TopologyValidation.cpp') | ForEach-Object { "`"$repo\Root\Root\Raven\Geometry\$_`"" }) -join ' '
# Computational Geometry Stage 1（CG04–CG06）: 凸包・クリッピングは厳密述語（RobustPredicate.cpp）も使います。
$convexHullSources = "$geometrySources $robustPredicateSource"
# Computational Geometry Stage 2（CG07–CG11）: 2D Delaunay は Geometry/Delaunay の .cpp も使います。
$delaunaySources = "$convexHullSources `"$repo\Root\Root\Raven\Geometry\Delaunay\TriangleConnectivity2D.cpp`""
# Computational Geometry Stage 3（CG12–CG15）: 2D Voronoi は Geometry/Voronoi の .cpp も使います。
$voronoiSources = "$delaunaySources " + ((@('BoundedVoronoi2D.cpp', 'FortuneVoronoi2D.cpp', 'VoronoiPolygon2D.cpp', 'VoronoiQueries2D.cpp') | ForEach-Object { "`"$repo\Root\Root\Raven\Geometry\Voronoi\$_`"" }) -join ' ')
# Computational Geometry Stage 4（CG16–CG18）: 重み付き幾何は Geometry/Weighted の .cpp も使います（Voronoi の多角形処理を共用）。
$weightedSources = "$voronoiSources `"$repo\Root\Root\Raven\Geometry\Weighted\PowerDiagram2D.cpp`""
$meshingSources = "$voronoiSources `"$repo\Root\Root\Raven\Geometry\Meshing\Meshing2D.cpp`""
$samplingSources = "$voronoiSources `"$repo\Root\Root\Raven\Geometry\Sampling\Sampling.cpp`""
$spatialSources = "`"$repo\Root\Root\Raven\Geometry\Core\GeometryResult.cpp`" `"$repo\Root\Root\Raven\Geometry\Spatial\Spatial3D.cpp`" `"$repo\Root\Root\Raven\Physics\Particle\ParticleSpatialHashGrid.cpp`""
$tetrahedralSources = "$convexHullSources `"$repo\Root\Root\Raven\Geometry\Spatial\Spatial3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Tetrahedral\Tetrahedral3D.cpp`""
$voronoi3DSources = "$tetrahedralSources `"$repo\Root\Root\Raven\Geometry\Voronoi\Voronoi3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Weighted\RegularTriangulation3D.cpp`""
$processingSources = "$tetrahedralSources `"$repo\Root\Root\Raven\Geometry\Processing\SurfaceProcessing.cpp`""
$volumetricSources = "$tetrahedralSources `"$repo\Root\Root\Raven\Geometry\Volumetric\Volumetric.cpp`" `"$repo\Root\Root\Raven\Geometry\Volumetric\VolumeAsset.cpp`""
$advancedSources = "$weightedSources `"$repo\Root\Root\Raven\Geometry\Meshing\Meshing2D.cpp`" `"$repo\Root\Root\Raven\Geometry\Spatial\Spatial3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Tetrahedral\Tetrahedral3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Voronoi\Voronoi3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Weighted\RegularTriangulation3D.cpp`" `"$repo\Root\Root\Raven\Geometry\Volumetric\Volumetric.cpp`" `"$repo\Root\Root\Raven\Geometry\Volumetric\VolumeAsset.cpp`" `"$repo\Root\Root\Raven\Geometry\Advanced\AdvancedGeometry.cpp`" `"$repo\Root\Root\Raven\Debug\GeometryIntegration.cpp`""
$implicitSources = "$volumetricSources `"$repo\Root\Root\Raven\Geometry\Implicit\ImplicitGeometry.cpp`""
$strictLines = @()
if ($Strict) {
    $strictFlags = "$flags /WX /fp:strict"
    $strictTests = [ordered]@{
        'MathGeometricPredicatesTests' = $robustPredicateSource
        'MathTetrahedronGeometryTests' = $robustPredicateSource
        'MathTensorAlgebraTests' = ''
        'MathSecondOrderTensorTests' = ''
        'MathFourthOrderTensorTests' = ''
        'MathTensorIntegrationTests' = $integrationSources
        'GeometryProcessingTests' = $processingSources
        'GeometryAdvancedTests' = $advancedSources
        'GeometryImplicitTests' = $implicitSources
        'GeometryVolumetricTests' = $volumetricSources
    }
    foreach ($name in $strictTests.Keys) {
        $strictLines += "cl $strictFlags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$name.cpp`" $($strictTests[$name]) /Fe:${name}Strict.exe >> build.log 2>&1"
        $strictLines += 'if errorlevel 1 exit /b %errorlevel%'
        $strictLines += "${name}Strict.exe >> tests.log 2>&1"
        $strictLines += 'if errorlevel 1 exit /b %errorlevel%'
    }
}
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathFoundationTests.cpp`" /Fe:MathFoundationTests.exe > build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathFoundationTests.exe > tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase1Tests.cpp`" /Fe:MathExpansionPhase1Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase1Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase2Tests.cpp`" /Fe:MathExpansionPhase2Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase2Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase3Tests.cpp`" /Fe:MathExpansionPhase3Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase3Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\LinearSolverCrossValidationTests.cpp`" $linearSolverSources /Fe:LinearSolverCrossValidationTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'LinearSolverCrossValidationTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase4Tests.cpp`" /Fe:MathExpansionPhase4Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase4Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase5Tests.cpp`" /Fe:MathExpansionPhase5Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase5Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathExpansionPhase6Tests.cpp`" /Fe:MathExpansionPhase6Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathExpansionPhase6Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathConstantsTests.cpp`" /Fe:MathConstantsTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathConstantsTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathScalarTests.cpp`" /Fe:MathScalarTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathScalarTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage1Tests.cpp`" /Fe:MathStage1Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage1Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage2Tests.cpp`" /Fe:MathStage2Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage2Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage3Tests.cpp`" /Fe:MathStage3Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage3Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage4Tests.cpp`" /Fe:MathStage4Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage4Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage4LinearAlgebraTests.cpp`" /Fe:MathStage4LinearAlgebraTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage4LinearAlgebraTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage5Tests.cpp`" /Fe:MathStage5Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage5Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage6Tests.cpp`" /Fe:MathStage6Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage6Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage7Tests.cpp`" /Fe:MathStage7Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage7Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage8Tests.cpp`" $stage8Sources /Fe:MathStage8Tests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathStage8Tests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathGeometricPredicatesTests.cpp`" `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`" /Fe:MathGeometricPredicatesTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathGeometricPredicatesTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathTetrahedronGeometryTests.cpp`" `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`" /Fe:MathTetrahedronGeometryTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathTetrahedronGeometryTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathTensorAlgebraTests.cpp`" /Fe:MathTensorAlgebraTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathTensorAlgebraTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathSecondOrderTensorTests.cpp`" /Fe:MathSecondOrderTensorTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathSecondOrderTensorTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathFourthOrderTensorTests.cpp`" /Fe:MathFourthOrderTensorTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathFourthOrderTensorTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathTensorIntegrationTests.cpp`" $integrationSources /Fe:MathTensorIntegrationTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'MathTensorIntegrationTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryTopologyTests.cpp`" $geometrySources /Fe:GeometryTopologyTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryTopologyTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryConvexHullTests.cpp`" $convexHullSources /Fe:GeometryConvexHullTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryConvexHullTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryDelaunayTests.cpp`" $delaunaySources /Fe:GeometryDelaunayTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryDelaunayTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVoronoiTests.cpp`" $voronoiSources /Fe:GeometryVoronoiTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryVoronoiTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryWeightedTests.cpp`" $weightedSources /Fe:GeometryWeightedTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryWeightedTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryMeshingTests.cpp`" $meshingSources /Fe:GeometryMeshingTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryMeshingTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometrySamplingTests.cpp`" $samplingSources /Fe:GeometrySamplingTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometrySamplingTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometrySpatialTests.cpp`" $spatialSources /Fe:GeometrySpatialTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometrySpatialTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryTetrahedralTests.cpp`" $tetrahedralSources /Fe:GeometryTetrahedralTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryTetrahedralTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVoronoi3DTests.cpp`" $voronoi3DSources /Fe:GeometryVoronoi3DTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryVoronoi3DTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryProcessingTests.cpp`" $processingSources /Fe:GeometryProcessingTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryProcessingTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryAdvancedTests.cpp`" $advancedSources /Fe:GeometryAdvancedTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryAdvancedTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryImplicitTests.cpp`" $implicitSources /Fe:GeometryImplicitTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryImplicitTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVolumetricTests.cpp`" $volumetricSources /Fe:GeometryVolumetricTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'GeometryVolumetricTests.exe >> tests.log 2>&1'
    'if errorlevel 1 exit /b %errorlevel%'
    $strictLines
)
if ($TestsOnly) {
    # Debugの全数値回帰を実行する。大規模Geometryの時間計測はReleaseで行う。
    $batch += 'exit /b 0'
} else {
    $batch += @(
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathStage8Benchmarks.cpp`" $stage8Sources /Fe:MathStage8Benchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'MathStage8Benchmarks.exe > benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\MathTensorBenchmarks.cpp`" /Fe:MathTensorBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'MathTensorBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryTopologyBenchmarks.cpp`" $geometrySources /Fe:GeometryTopologyBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryTopologyBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryConvexHullBenchmarks.cpp`" $convexHullSources /Fe:GeometryConvexHullBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryConvexHullBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryDelaunayBenchmarks.cpp`" $delaunaySources /Fe:GeometryDelaunayBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryDelaunayBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVoronoiBenchmarks.cpp`" $voronoiSources /Fe:GeometryVoronoiBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryVoronoiBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryWeightedBenchmarks.cpp`" $weightedSources /Fe:GeometryWeightedBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryWeightedBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryMeshingBenchmarks.cpp`" $meshingSources /Fe:GeometryMeshingBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryMeshingBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometrySamplingBenchmarks.cpp`" $samplingSources /Fe:GeometrySamplingBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometrySamplingBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometrySpatialBenchmarks.cpp`" $spatialSources `"$repo\Root\Root\Raven\Physics\Collision\StaticMeshTriangleBVH.cpp`" `"$repo\Root\Root\Raven\Physics\Collision\Geometry\TriangleBVH.cpp`" `"$repo\Root\Root\Raven\Physics\Collision\Geometry\TriangleMeshView.cpp`" /Fe:GeometrySpatialBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometrySpatialBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryTetrahedralBenchmarks.cpp`" $tetrahedralSources /Fe:GeometryTetrahedralBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryTetrahedralBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVoronoi3DBenchmarks.cpp`" $voronoi3DSources /Fe:GeometryVoronoi3DBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryVoronoi3DBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryProcessingBenchmarks.cpp`" $processingSources /Fe:GeometryProcessingBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryProcessingBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryAdvancedBenchmarks.cpp`" $advancedSources /Fe:GeometryAdvancedBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryAdvancedBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryImplicitBenchmarks.cpp`" $implicitSources /Fe:GeometryImplicitBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryImplicitBenchmarks.exe >> benchmarks.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\GeometryVolumetricBenchmarks.cpp`" $volumetricSources /Fe:GeometryVolumetricBenchmarks.exe >> build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'GeometryVolumetricBenchmarks.exe >> benchmarks.log 2>&1'
        'exit /b %errorlevel%'
    )
}
if ($LinearSolverBenchmark) {
    $benchmarkArguments = if ($Configuration -eq 'Debug') { ' --check-counts' } else { '' }
    $batch = @(
        '@echo off'
        "call `"$vcvars`" >nul"
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\LinearSolverCrossValidationBenchmarks.cpp`" $linearSolverSources /Fe:LinearSolverCrossValidationBenchmarks.exe > build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        "LinearSolverCrossValidationBenchmarks.exe$benchmarkArguments > tests.log 2>&1"
        'exit /b %errorlevel%'
    )
}
if ($LinearSolverAllocationBenchmark) {
    $allocationSource = "`"$repo\Root\Tests\LinearSolverAllocationBenchmarks.cpp`" $linearSolverSources"
    $batch = @(
        '@echo off'
        "call `"$vcvars`" >nul"
        'if errorlevel 1 exit /b %errorlevel%'
        "cl $flags /DRAVEN_CSV04_TRACK_ALLOCATIONS /I`"$repo\Root\Root`" $allocationSource /Fe:LinearSolverAllocationAudit.exe > build.log 2>&1"
        'if errorlevel 1 exit /b %errorlevel%'
        'LinearSolverAllocationAudit.exe > tests.log 2>&1'
        'if errorlevel 1 exit /b %errorlevel%'
    )
    if ($Configuration -eq 'Release') {
        $batch += @(
            "cl $flags /I`"$repo\Root\Root`" $allocationSource /Fe:LinearSolverAllocationTiming.exe >> build.log 2>&1"
            'if errorlevel 1 exit /b %errorlevel%'
            'LinearSolverAllocationTiming.exe > benchmarks.log 2>&1'
        )
    }
    $batch += 'exit /b %errorlevel%'
}
$batchPath = Join-Path $output 'math-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if ($result -ne 0 -and (Test-Path 'build.log')) {
        Get-Content 'build.log' | Select-String 'error|warning' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if (-not $TestsOnly -and (Test-Path 'benchmarks.log')) { Get-Content 'benchmarks.log' }
    if ($result -ne 0) { throw "Math verification failed (exit=$result). Logs: $output" }
    Write-Output "Math $Configuration passed. Logs: $output"
}
finally { Pop-Location }
