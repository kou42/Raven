[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Advanced Numerical ロードマップ（AN01〜AN03、AC00〜AC07）のテストと計測、PSI10A の保存性のテストを MSVC x64 でビルド・実行します。
# テストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\advanced-numerical\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
# AN02: 陰的輸送演算子と、照合に使う既存の陽的輸送（GridTransport.cpp が参照する Grid / Interpolation / HeapAllocator を含む）。
$transportSources = (@(
    'Physics\Numerical\Transport\ImplicitGridTransportOperator.cpp',
    'Physics\Numerical\Transport\GridTransport.cpp',
    'Physics\Numerical\Transport\Scheme\TransportSchemes.cpp',
    'Physics\Numerical\Grid\SparseTileGrid.cpp',
    'Physics\Numerical\Interpolation\Interpolation.cpp',
    'Core\Memory\HeapAllocator.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
# PSI10A: 総量・境界・収支の計算と、検証の対象とする既存の AMR、Poisson、SPD 専用解法。
$conservationSources = "$transportSources " + ((@(
    'Physics\Numerical\NumericalConservation.cpp',
    'Physics\Conservation\Diagnostics\ConservationTolerance.cpp',
    'Physics\Numerical\AMR\AMRFluxRegister.cpp',
    'Physics\Numerical\AMR\AMRHierarchy.cpp',
    'Physics\Numerical\AMR\AMRPatch.cpp',
    'Physics\Numerical\AMR\AMRTransfer.cpp',
    'Physics\Numerical\Transport\AMRDiffusion1D.cpp',
    'Physics\Numerical\Transport\AMRDiffusion2D.cpp',
    'Physics\Numerical\Transport\AMRDiffusion3D.cpp',
    'Physics\Numerical\Grid\GridGeometry.cpp',
    'Physics\Numerical\Grid\GridLayout.cpp',
    'Physics\Numerical\Operators\GridDifferential.cpp',
    'Physics\Numerical\Linear\PoissonOperator.cpp',
    'Physics\Numerical\Linear\LinearSolver.cpp',
    'Physics\Numerical\Execution\CPU\CpuDotProduct.cpp',
    'Core\Jobs\Graph\JobGraphBuilder.cpp',
    'Core\Jobs\Graph\JobGraphExecutor.cpp',
    'Core\Jobs\Graph\JobGraphExecution.cpp',
    'Core\Jobs\Graph\CompiledJobGraph.cpp',
    'Graph\Core\AdjacencySnapshot.cpp',
    'Graph\Core\GraphResult.cpp',
    'Core\Jobs\JobSystem.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' ')
$tests = [ordered]@{
    # AN01: GMRES はテンプレート（.h + .inl）のみです。
    'AdvancedNumericalGmresTests' = ''
    'AdvancedNumericalTransportTests' = $transportSources
    # AC01〜AC03: Advanced Candidates の解法・前処理もテンプレート（.h + .inl）のみです。
    'AdvancedCandidatesBiCGStabTests' = ''
    'AdvancedCandidatesIncompleteFactorizationTests' = ''
    'AdvancedCandidatesMinresTests' = ''
    # AC05〜AC07: LSQR / LSMR と疎固有値（Lanczos / Arnoldi）もテンプレート（.h + .inl）のみです。
    'AdvancedCandidatesLeastSquaresTests' = ''
    'AdvancedCandidatesEigenTests' = ''
    'ConservationNumericalTests' = $conservationSources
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
# AN03: 計測。判定は Check で行うため Debug でも実行しますが、時間を読むのは Release の benchmarks.log です。
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\AdvancedNumericalBenchmarks.cpp`" $transportSources /Fe:AdvancedNumericalBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += '.\AdvancedNumericalBenchmarks.exe > benchmarks.log 2>&1'
$batch += 'if errorlevel 1 exit /b %errorlevel%'
# AC00〜AC03: Advanced Candidates の計測。Debug は格子を小さくした --quick で判定だけを確認します。
$candidatesArguments = if ($Configuration -eq 'Release') { '' } else { ' --quick' }
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\AdvancedCandidatesBenchmarks.cpp`" $transportSources /Fe:AdvancedCandidatesBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\AdvancedCandidatesBenchmarks.exe$candidatesArguments > candidates.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
# AC04〜AC07: 長方形最小二乗と疎固有値の計測（Math のみ）。Debug は --quick です。
$batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\AdvancedCandidatesSpectralBenchmarks.cpp`" /Fe:AdvancedCandidatesSpectralBenchmarks.exe >> build.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += ".\AdvancedCandidatesSpectralBenchmarks.exe$candidatesArguments > spectral.log 2>&1"
$batch += 'if errorlevel 1 exit /b %errorlevel%'
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'advanced-numerical-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    # 前回実行の計測結果を今回の結果として表示しないよう消しておきます。
    Remove-Item -LiteralPath 'benchmarks.log' -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath 'candidates.log' -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath 'spectral.log' -ErrorAction SilentlyContinue
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        Get-Content 'build.log' | Select-String 'error|warning' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if (Test-Path 'benchmarks.log') { Get-Content 'benchmarks.log' }
    if (Test-Path 'candidates.log') { Get-Content 'candidates.log' }
    if (Test-Path 'spectral.log') { Get-Content 'spectral.log' }
    if ($result -ne 0) { throw "Advanced Numerical verification failed (exit=$result). Logs: $output" }
    Write-Output "Advanced Numerical $Configuration passed. Logs: $output"
}
finally { Pop-Location }
