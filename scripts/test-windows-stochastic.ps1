[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\stochastic\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX /fp:precise'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$source = "$repo\Root\Root\Raven"
$langevin = "`"$source\Physics\Numerical\Stochastic\LangevinParticle.cpp`""
# GeometrySampling の既存 compile/link 構成（test-windows-math.ps1）を利用します。
$sampling = (@('Geometry\Core\GeometryResult.cpp', 'Geometry\Core\PolygonList.cpp', 'Geometry\Topology\HalfEdgeMesh.cpp', 'Geometry\Topology\QuadEdgeMesh.cpp', 'Geometry\Topology\TopologyConversion.cpp', 'Geometry\Topology\TopologyValidation.cpp', 'Math\Precision\RobustPredicate.cpp', 'Geometry\Delaunay\TriangleConnectivity2D.cpp', 'Geometry\Voronoi\BoundedVoronoi2D.cpp', 'Geometry\Voronoi\FortuneVoronoi2D.cpp', 'Geometry\Voronoi\VoronoiPolygon2D.cpp', 'Geometry\Voronoi\VoronoiQueries2D.cpp', 'Geometry\Sampling\Sampling.cpp') | ForEach-Object { "`"$source\$_`"" }) -join ' '
$tests = [ordered]@{
    'StochasticMilsteinTests' = ''
    'StochasticAdaptiveTests' = ''
    'StochasticMarkovTests' = ''
    'StochasticMCMCTests' = ''
    'StochasticGaussianProcessTests' = ''
    'StochasticCorrelatedTests' = ''
    'StochasticVarianceReductionTests' = ''
    'StochasticAdvancedBenchmarks' = ''
    'StochasticWienerTests' = ''
    'StochasticProcessTests' = ''
    'StochasticSDETests' = ''
    'StochasticLangevinTests' = $langevin
    'StochasticBenchmarks' = $langevin
    'MathStage6Tests' = ''
    'MathStage7Tests' = ''
    'ControlAdvancedTests' = ''
    'GeometrySamplingTests' = $sampling
}
$batch = @('@echo off', "call `"$vcvars`" >nul", 'if errorlevel 1 exit /b %errorlevel%', 'type nul > build.log', 'type nul > tests.log')
foreach ($name in $tests.Keys) {
    $testFlags = $flags
    if ($name -in @('MathStage6Tests', 'MathStage7Tests', 'GeometrySamplingTests')) {
        $testFlags = $testFlags.Replace(' /DNDEBUG', '') + ' /UNDEBUG'
    }
    $batch += "cl $testFlags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$name.cpp`" $($tests[$name]) /Fe:$name.exe >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    $batch += ".\$name.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'stochastic-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    Get-Content 'build.log' | Select-String 'error|warning' | Select-Object -First 20
    Get-Content 'tests.log' | Select-Object -Last 30
    if ($result -ne 0) { throw "Stochastic verification failed (exit=$result). Logs: $output" }
    Write-Output "Stochastic $Configuration passed. Logs: $output"
}
finally { Pop-Location }
