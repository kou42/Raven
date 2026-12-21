[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\control\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX /fp:precise'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$tests = [ordered]@{
    'ControlPIDTests' = ''
    'CharacterVelocityControlTests' = "`"$repo\Root\Root\Raven\Character\CharacterHorizontalVelocityControl.cpp`""
    'ControlBenchmarks' = "`"$repo\Root\Root\Raven\Character\CharacterHorizontalVelocityControl.cpp`""
    'MathStage2Tests' = ''
    'ControlAdvancedTests' = ''
    'ControlAdvancedBenchmarks' = ''
}
$batch = @('@echo off', "call `"$vcvars`" >nul", 'if errorlevel 1 exit /b %errorlevel%', 'type nul > build.log', 'type nul > tests.log')
foreach ($name in $tests.Keys) {
    $testFlags = $flags
    if ($name -eq 'MathStage2Tests') { $testFlags = $testFlags.Replace(' /DNDEBUG', '') + ' /UNDEBUG' }
    $batch += "cl $testFlags /I`"$repo\Root\Root`" `"$repo\Root\Tests\$name.cpp`" $($tests[$name]) /Fe:$name.exe >> build.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
    $batch += ".\$name.exe >> tests.log 2>&1"
    $batch += 'if errorlevel 1 exit /b %errorlevel%'
}
$batch += 'exit /b 0'
$batchPath = Join-Path $output 'control-tests.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding oem
Push-Location $output
try {
    & cmd /c $batchPath
    $result = $LASTEXITCODE
    Get-Content 'build.log' | Select-String 'error|warning' | Select-Object -First 20
    Get-Content 'tests.log'
    if ($result -ne 0) { throw "Control verification failed (exit=$result). Logs: $output" }
    Write-Output "Control $Configuration passed. Logs: $output"
}
finally { Pop-Location }
