[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Graph Theory ロードマップ（GT01〜）のテストを MSVC x64 でビルド・実行します。
# 新規 Graph テストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\graph\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
# GT01: Graph/Core の .cpp（失敗契約と検証済み snapshot）を一緒にコンパイルします。
$graphCoreSources = (@('GraphResult.cpp', 'AdjacencySnapshot.cpp') | ForEach-Object { "`"$repo\Root\Root\Raven\Graph\Core\$_`"" }) -join ' '
# GT04: glTF NodeHierarchyGraphView の統合テストは、Node 階層の構築（JSON 解析を含む）に必要な Runtime/Core の .cpp もリンクします。
# 既存の GltfNodeHierarchySelfTests は assert で判定するため Debug でのみリンク・実行します（Release ではテスト側が skip を出力します）。
$gltfSources = (@('Gltf\NodeHierarchy.cpp', 'Gltf\NodeHierarchyGraphView.cpp', 'Gltf\GlbReader.cpp', 'Core\JsonParser.cpp', 'Core\JsonLexicalReader.cpp') | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
if ($Configuration -eq 'Debug') { $gltfSources += " `"$repo\Root\Root\Raven\Gltf\Tests\GltfNodeHierarchySelfTests.cpp`"" }
$tests = [ordered]@{
    'GraphFoundationTests' = $graphCoreSources
    # GT02: Traversal / Connectivity はテンプレート（.h + .inl）のみで、Graph/Core の .cpp だけをリンクします。
    'GraphTraversalTests' = $graphCoreSources
    'GraphConnectivityTests' = $graphCoreSources
    # GT03: Dependency（TopologicalSort）もテンプレートのみです。
    'GraphDependencyTests' = $graphCoreSources
    'GraphGltfIntegrationTests' = "$graphCoreSources $gltfSources"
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
    $batch += "$name.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'graph-tests.cmd'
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
    if ($result -ne 0) { throw "Graph verification failed (exit=$result). Logs: $output" }
    Write-Output "Graph $Configuration passed. Logs: $output"
}
finally { Pop-Location }
