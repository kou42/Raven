[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Computational Science ロードマップ Phase 4（DEC、DE01〜DE04、Advanced Candidates DA01〜DA07）のテストと計測を MSVC x64 でビルド・実行します。
# DEC のテストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\dec\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$geometry = "$repo\Root\Root\Raven\Geometry"
# DE01: DecComplex は Geometry/Core と Geometry/Topology（HalfEdgeMesh）を使います。
$decSources = (@('DEC\DecComplex.cpp', 'Core\GeometryResult.cpp', 'Core\PolygonList.cpp', 'Topology\HalfEdgeMesh.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' '
# F2 homology（ComputeHomology）との照合のため、AdvancedGeometry.cpp とその依存をリンクします
# （scripts/test-windows-math.ps1 の $advancedSources から Debug/GeometryIntegration.cpp を除いた集合）。
$homologySources = ((@('Topology\QuadEdgeMesh.cpp', 'Topology\TopologyConversion.cpp', 'Topology\TopologyValidation.cpp', 'Delaunay\TriangleConnectivity2D.cpp', 'Voronoi\BoundedVoronoi2D.cpp', 'Voronoi\FortuneVoronoi2D.cpp', 'Voronoi\VoronoiPolygon2D.cpp', 'Voronoi\VoronoiQueries2D.cpp', 'Weighted\PowerDiagram2D.cpp', 'Meshing\Meshing2D.cpp', 'Spatial\Spatial3D.cpp', 'Tetrahedral\Tetrahedral3D.cpp', 'Voronoi\Voronoi3D.cpp', 'Weighted\RegularTriangulation3D.cpp', 'Volumetric\Volumetric.cpp', 'Volumetric\VolumeAsset.cpp', 'Advanced\AdvancedGeometry.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' ') + " `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`""
# DE02・DE03: Hodge star と Poisson は DEC の .cpp だけを追加します（DifferentialTriangleMesh はヘッダーのみ）。
$decSources += ' ' + ((@('DEC\DecHodgeStar.cpp', 'DEC\DecPoisson.cpp', 'DEC\DecWhitneyMass.cpp', 'DEC\DecHodgeLaplacian.cpp', 'DEC\DecHodgeDecomposition.cpp', 'DEC\DecComplex3D.cpp', 'DEC\DecHodgeStar3D.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' ')
# DE04: 関連する既存回帰（DEC が使う HalfEdgeMesh と、比較対象の DifferentialTriangleMesh）。どちらも Check で判定します。
$topologySources = (@('Core\GeometryResult.cpp', 'Core\PolygonList.cpp', 'Topology\HalfEdgeMesh.cpp', 'Topology\QuadEdgeMesh.cpp', 'Topology\TopologyConversion.cpp', 'Topology\TopologyValidation.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' '
$tests = [ordered]@{
    'DecExteriorDerivativeTests' = "$decSources $homologySources"
    'DecHodgeStarTests' = $decSources
    'DecPoissonTests' = $decSources
    # DA01: circumcentric の Hodge star（DecHodgeStar.cpp に追加。リンクする .cpp は DE02・DE03 と同じ）。
    'DecCircumcentricTests' = $decSources
    # DA02: barycentric の Hodge star（同じく DecHodgeStar.cpp）。
    'DecBarycentricTests' = $decSources
    # DA03: Whitney/Galerkin 質量行列（DecWhitneyMass.cpp は上の $decSources に追加済み）。
    'DecWhitneyMassTests' = $decSources
    # DA04: codifferential と 1-form の Hodge Laplacian（DecHodgeLaplacian.cpp は上の $decSources に追加済み）。
    'DecHodgeLaplacianTests' = $decSources
    # DA05: 1-form の Hodge 分解（DecHodgeDecomposition.cpp は上の $decSources に追加済み）。
    'DecHodgeDecompositionTests' = $decSources
    # DA06: TetMesh からの 3 次元複体（DecComplex3D.cpp は上の $decSources に追加済み）。BuildTetMesh・BuildDelaunay3D・ComputeHomology のため $homologySources もリンクします。
    'DecComplex3DTests' = "$decSources $homologySources"
    # DA07: 3 次元 Hodge star と体積 Poisson（DecHodgeStar3D.cpp は上の $decSources に追加済み）。BuildTetMesh・BuildDelaunay3D のため $homologySources もリンクします。
    'DecHodgeStar3DTests' = "$decSources $homologySources"
    'DecPoisson3DTests' = "$decSources $homologySources"
    'GeometryTopologyTests' = $topologySources
    'MathExpansionPhase4Tests' = ''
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
# DE04: 計測。Debug は寸法を小さくした --quick で判定だけを行い、時間を読むのは Release の benchmarks.log です。
$benchmarkArguments = ''
if ($Configuration -eq 'Debug') { $benchmarkArguments = ' --quick' }
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\DecBenchmarks.cpp`" $decSources /Fe:DecBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\DecBenchmarks.exe$benchmarkArguments > benchmarks.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'dec-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    # 前回実行の計測結果を今回の結果として表示しないよう消しておきます。
    Remove-Item -LiteralPath 'benchmarks.log' -ErrorAction SilentlyContinue
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        # 新規 DEC ファイル由来の警告を確認できるよう、DEC を含む警告行を表示します。
        Get-Content 'build.log' | Select-String 'error|warning' | Select-String 'DEC|Dec|error' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if (Test-Path 'benchmarks.log') { Get-Content 'benchmarks.log' }
    if ($result -ne 0) { throw "DEC verification failed (exit=$result). Logs: $output" }
    Write-Output "DEC $Configuration passed. Logs: $output"
}
finally { Pop-Location }
