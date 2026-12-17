[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Computational Science ロードマップ Phase 4（DEC、DE01〜）のテストを MSVC x64 でビルド・実行します。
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
$tests = [ordered]@{
    'DecExteriorDerivativeTests' = "$decSources $homologySources"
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
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'dec-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        # 新規 DEC ファイル由来の警告を確認できるよう、DEC を含む警告行を表示します。
        Get-Content 'build.log' | Select-String 'error|warning' | Select-String 'DEC|Dec|error' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if ($result -ne 0) { throw "DEC verification failed (exit=$result). Logs: $output" }
    Write-Output "DEC $Configuration passed. Logs: $output"
}
finally { Pop-Location }
