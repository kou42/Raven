[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    # 性能も計測します。先に build-windows.ps1 で同じ構成のRootをビルドしてください。
    [switch]$Benchmark
)
# Labの入力、計算、出力をUI、Application、GPUとリンクせずに検証します。

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\lab\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /WX /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$raven = Join-Path $repo 'Root\Root\Raven'
$labSources = Get-ChildItem -LiteralPath @("$raven\Lab\Core", "$raven\Lab\Geometry", "$raven\Lab\IO") -Filter *.cpp -File |
    ForEach-Object { "`"$($_.FullName)`"" }
# Lab/Geometryが呼び出す既存の計算です。GUIとGPUを含むものは追加しません。
$engineSources = @(
    'Geometry\Core\GeometryResult.cpp'
    'Geometry\Core\PolygonList.cpp'
    'Geometry\Topology\HalfEdgeMesh.cpp'
    'Geometry\Topology\QuadEdgeMesh.cpp'
    'Geometry\Topology\TopologyConversion.cpp'
    'Geometry\Topology\TopologyValidation.cpp'
    'Geometry\Delaunay\TriangleConnectivity2D.cpp'
    'Geometry\Voronoi\BoundedVoronoi2D.cpp'
    'Geometry\Voronoi\FortuneVoronoi2D.cpp'
    'Geometry\Voronoi\VoronoiPolygon2D.cpp'
    'Geometry\Voronoi\VoronoiQueries2D.cpp'
    'Math\Precision\RobustPredicate.cpp'
    'Core\JsonLexicalReader.cpp'
    'Data\DataDocument.cpp'
    'Data\DataElement.cpp'
    'Data\DataReader.cpp'
    'Data\DataUtf8.cpp'
    'Data\DataWriter.cpp'
    'Data\Formats\Json\JsonParser.cpp'
    'Data\Formats\Json\JsonWriter.cpp'
) | ForEach-Object { "`"$raven\$_`"" }
$sources = (@($labSources) + $engineSources) -join "`r`n"
# 参照するファイルが多く、コマンド行の長さの上限を超えるため、応答ファイルで渡します。
Set-Content -LiteralPath (Join-Path $output 'sources.rsp') -Value $sources -Encoding Unicode
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    'if not exist objects mkdir objects'
    'del /q objects\*.obj 2>nul'
    "cl $flags /MP /c /I`"$repo\Root\Root`" @sources.rsp /Fo:objects\ /Fd:objects\lab.pdb > build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
)
foreach ($test in @('LabCoreTests', 'LabGeometryTests', 'LabExportTests')) {
    $batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$test.cpp`" objects\*.obj /Fe:$test.exe >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    $batch += "$test.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
if ($Benchmark) {
    # CanvasはUIを使うため、ビルド済みのLibraryとリンクします。Libraryと同じ動的CRTを使います。
    $project = Join-Path $repo 'Root\Root'
    $build = Join-Path $repo "Root\x64\$Configuration"
    $libraries = @('Editor', 'Runtime', 'Graphics', 'Audio', 'Network', 'Diagnostics', 'Data', 'Foundation') |
        ForEach-Object { "`"$build\Raven.$_\Raven.$_.lib`"" }
    $systemLibraries = 'glfw3.lib vulkan-1.lib d3d12.lib dxgi.lib d3dcompiler.lib ws2_32.lib opengl32.lib user32.lib gdi32.lib shell32.lib ole32.lib imm32.lib advapi32.lib'
    # AllocationMeasurement.cppはRoot本体にだけ含まれるため、直接コンパイルします。
    $benchmarkFlags = $flags.Replace('/MTd', '/MDd')
    if ($Configuration -eq 'Release') { $benchmarkFlags += ' /MD' }
    $batch += "cl $benchmarkFlags /wd4100 /DRAVEN_LAB_CANVAS_BENCHMARK /I`"$project`" /I`"$project\include`" `"$repo\Root\Tests\LabGeometryBenchmarks.cpp`" `"$raven\Core\Memory\AllocationMeasurement.cpp`" /Fe:LabGeometryBenchmarks.exe /link /LIBPATH:`"$project\lib`" /LIBPATH:`"%VULKAN_SDK%\Lib`" $($libraries -join ' ') $systemLibraries >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    $batch += 'LabGeometryBenchmarks.exe > benchmarks.csv 2>&1'
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
$batchPath = Join-Path $output 'run-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Remove-Item -LiteralPath (Join-Path $output 'tests.log') -ErrorAction SilentlyContinue
Push-Location $output
try {
    & $env:ComSpec /d /c "`"$batchPath`""
    $exitCode = $LASTEXITCODE
} finally {
    Pop-Location
}
$testLog = Join-Path $output 'tests.log'
if (Test-Path -LiteralPath $testLog) { Get-Content -LiteralPath $testLog }
if ($Benchmark -and $exitCode -eq 0) { Get-Content -LiteralPath (Join-Path $output 'benchmarks.csv') }
if ($exitCode -ne 0) {
    Select-String -LiteralPath (Join-Path $output 'build.log') -Pattern 'error|warning' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw "Lab tests failed ($Configuration, exit=$exitCode). Logs: $output"
}
Write-Host "Lab tests passed ($Configuration). Logs: $output"
