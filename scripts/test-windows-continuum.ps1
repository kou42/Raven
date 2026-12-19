[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Computational Science ロードマップ Phase 5（Continuum、CM01〜CM04）のテストを MSVC x64 でビルド・実行します。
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
$continuumSources = (@('ContinuumTypes.cpp', 'LinearElasticMaterial.cpp', 'LinearTetElement.cpp', 'LinearElasticAssembly.cpp', 'LinearElasticStatic.cpp') | ForEach-Object { "`"$continuum\$_`"" }) -join ' '
# CM04: 自重の問題 (c) は VolumeAsset から入力を作るため、テストだけが Geometry の .cpp と厳密述語をリンクします（Continuum の製品コードは Geometry に依存しません）。
$geometry = "$repo\Root\Root\Raven\Geometry"
$volumeSources = ((@('Core\GeometryResult.cpp', 'Core\PolygonList.cpp', 'Topology\HalfEdgeMesh.cpp', 'Topology\QuadEdgeMesh.cpp', 'Topology\TopologyConversion.cpp', 'Topology\TopologyValidation.cpp', 'Spatial\Spatial3D.cpp', 'Tetrahedral\Tetrahedral3D.cpp', 'Volumetric\Volumetric.cpp', 'Volumetric\VolumeAsset.cpp') | ForEach-Object { "`"$geometry\$_`"" }) -join ' ') + " `"$repo\Root\Root\Raven\Math\Precision\RobustPredicate.cpp`""
$tests = [ordered]@{
    'ContinuumMaterialTests' = $continuumSources
    'ContinuumElementTests' = $continuumSources
    'ContinuumAssemblyTests' = $continuumSources
    'ContinuumElasticityTests' = "$continuumSources $volumeSources"
    # 材料が使う既存 Math/Tensor の回帰（ヘッダーのみ）。
    'MathFourthOrderTensorTests' = ''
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
$batchPath = Join-Path $output 'continuum-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    Set-Content -LiteralPath 'tests.log' -Value ''
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    if (Test-Path 'build.log') {
        # 新規 Continuum ファイル由来の警告を確認できるよう、Continuum を含む警告行とエラー行を表示します。
        Get-Content 'build.log' | Select-String 'error|warning' | Select-String 'Continuum|error' | Select-Object -First 30
    }
    Get-Content 'tests.log'
    if ($result -ne 0) { throw "Continuum verification failed (exit=$result). Logs: $output" }
    Write-Output "Continuum $Configuration passed. Logs: $output"
}
finally { Pop-Location }
