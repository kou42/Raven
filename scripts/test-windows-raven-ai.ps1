[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
# RavenAIの数値計算、学習、方策を、Window、GPU、Sceneとリンクせずに検証します。

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\raven-ai\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /WX /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$raven = Join-Path $repo 'Root\Root\Raven'
# RavenAIの外で必要な実装は、観測と行動のschemaの検査だけです。
$sources = @(Get-ChildItem -LiteralPath "$raven\AI" -Filter *.cpp -File -Recurse | ForEach-Object { "`"$($_.FullName)`"" })
$sources += "`"$raven\Experiment\Contracts\ExperimentSchema.cpp`""
Set-Content -LiteralPath (Join-Path $output 'sources.rsp') -Value $sources -Encoding Unicode
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    'if not exist objects mkdir objects'
    'del /q objects\*.obj 2>nul'
    "cl $flags /MP /c /I`"$repo\Root\Root`" @sources.rsp /Fo:objects\ /Fd:objects\raven-ai.pdb > build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
)
foreach ($test in @('AiNumericsTests', 'AiModelTests', 'AiPolicyTests')) {
    $batch += "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$test.cpp`" objects\*.obj /Fe:$test.exe >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    $batch += "$test.exe >> tests.log 2>&1"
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
if ($exitCode -ne 0) {
    Select-String -LiteralPath (Join-Path $output 'build.log') -Pattern 'error|warning' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw "RavenAI tests failed ($Configuration, exit=$exitCode). Logs: $output"
}
Write-Host "RavenAI tests passed ($Configuration). Logs: $output"
