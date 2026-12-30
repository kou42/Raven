[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug'
)
# Lab/CoreをUI、Application、GPUとリンクせずに検証します。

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
$sources = (Get-ChildItem -LiteralPath (Join-Path $repo 'Root\Root\Raven\Lab\Core') -Filter *.cpp -File |
    ForEach-Object { "`"$($_.FullName)`"" }) -join ' '
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\LabCoreTests.cpp`" $sources /Fe:LabCoreTests.exe > build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'LabCoreTests.exe > tests.log 2>&1'
    'exit /b %errorlevel%'
)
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
    throw "Lab tests failed ($Configuration, exit=$exitCode). Logs: $output"
}
Write-Host "Lab tests passed ($Configuration). Logs: $output"
