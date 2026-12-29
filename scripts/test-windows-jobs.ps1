[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release', 'Asan')][string]$Configuration = 'Debug',
    [ValidateRange(1, 3600)][int]$TimeoutSeconds = 180
)
# JobSystemのテストを MSVC x64 でビルド・実行します。
# JobSystem テストは assert ではなく明示的な判定で失敗数を数えるため、Release（/DNDEBUG）でも同じ検証が有効です。
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $installation) { throw 'MSVC installation not found.' }
$vcvars = Join-Path ($installation | Select-Object -First 1) 'VC\Auxiliary\Build\vcvars64.bat'
$output = Join-Path $repo "artifacts\jobs\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$flags = '/nologo /std:c++latest /utf-8 /EHsc /W4 /permissive- /DNOMINMAX'
if ($Configuration -eq 'Release') { $flags += ' /O2 /DNDEBUG' }
elseif ($Configuration -eq 'Asan') { $flags += ' /O1 /Zi /MD /DNDEBUG /fsanitize=address' }
else { $flags += ' /Od /Zi /MTd /D_DEBUG' }
$sources = '"{0}\Root\Tests\JobSystemTests.cpp" "{0}\Root\Root\Raven\Core\Jobs\JobSystem.cpp" "{0}\Root\Root\Raven\Core\Jobs\JobGroup.cpp"' -f $repo
if ($Configuration -eq 'Debug') {
    $sources += " `"$repo\Root\Root\Raven\Core\Jobs\Tests\JobSystemSelfTests.cpp`""
}
$executionSources = (@(
    'Core\Jobs\Graph\JobGraphExecution.cpp',
    'Core\Jobs\Graph\JobGraphExecutor.cpp',
    'Core\Jobs\Graph\JobGraphProfile.cpp',
    'Core\Jobs\Graph\CompiledJobGraph.cpp',
    'Graph\Core\AdjacencySnapshot.cpp',
    'Graph\Core\GraphResult.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
$graphSources = (@(
    'Core\Jobs\JobSystem.cpp',
    'Core\Jobs\Graph\JobGraphBuilder.cpp'
) | ForEach-Object { "`"$repo\Root\Root\Raven\$_`"" }) -join ' '
$batch = @(
    '@echo off'
    "call `"$vcvars`" >nul"
    'if errorlevel 1 exit /b %errorlevel%'
    'if /I "%~1"=="Asan" echo %PATH%> compiler-path.txt'
    "cl $flags /DRAVEN_JOB_SYSTEM_TESTS /I`"$repo\Root\Root`" $sources $executionSources /Fe:JobSystemTests.exe > build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    "cl $flags /DRAVEN_JOB_GRAPH_TESTS /I`"$repo\Root\Root`" `"$repo\Root\Tests\JobGraphTests.cpp`" $graphSources $executionSources /Fe:JobGraphTests.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    # 時間を読むのはRelease。他の構成でも結果の一致を確認する。
    "cl $flags /I`"$repo\Root\Root`" `"$repo\Root\Tests\JobGraphBenchmarks.cpp`" `"$repo\Root\Root\Raven\Physics\Numerical\Execution\CPU\CpuDotProduct.cpp`" $graphSources $executionSources /Fe:JobGraphBenchmarks.exe >> build.log 2>&1"
    'if errorlevel 1 exit /b %errorlevel%'
    'exit /b %errorlevel%'
)
$batchPath = Join-Path $output 'build.cmd'
Set-Content -LiteralPath $batchPath -Value $batch -Encoding Default
Push-Location $output
try {
    & cmd /c $batchPath $Configuration
    $result = $LASTEXITCODE
    if ($result -ne 0) {
        if (Test-Path build.log) {
            Select-String -Path build.log -Pattern 'error|warning' | Select-Object -First 10
        }
        throw "Jobs verification failed (exit=$result). Logs: $output"
    }
    # ASanのDLLはvcvars64の環境にある。テスト中だけコンパイラのPATHを使用する。
    $originalPath = $env:Path
    try {
        if ($Configuration -eq 'Asan') {
            $env:Path = (Get-Content -LiteralPath 'compiler-path.txt' -Raw).Trim()
        }
        foreach ($name in @('JobSystemTests', 'JobGraphTests', 'JobGraphBenchmarks')) {
            $stdout = Join-Path $output "$name.stdout.log"
            $stderr = Join-Path $output "$name.stderr.log"
            $process = Start-Process -FilePath (Join-Path $output "$name.exe") -WorkingDirectory $output -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
            try {
                # Windows PowerShell 5.1では、終了前にHandleを取得しないとExitCodeが空になる。
                $null = $process.Handle
                if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
                    $process.Kill()
                    $process.WaitForExit()
                    throw "$name timeout after $TimeoutSeconds seconds. Logs: $output"
                }
                if ($process.ExitCode -ne 0) {
                    Get-Content -LiteralPath $stderr -Tail 15
                    throw "$name failed (exit=$($process.ExitCode)). Logs: $output"
                }
                Get-Content -LiteralPath $stdout
            }
            finally { $process.Dispose() }
        }
    }
    finally { $env:Path = $originalPath }
}
finally { Pop-Location }
