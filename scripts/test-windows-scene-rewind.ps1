[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [ValidateRange(1, 3600)][int]$TimeoutSeconds = 300,
    [switch]$SkipBootstrap
)
# Muninn（Scene状態の巻き戻し）の一致試験を MSVC x64 でビルドし、試験と計測を実行します。
# Root.vcxproj のリンク設定を再利用し、エントリーポイントだけを SceneRewindTests.props で差し替えます。
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $SkipBootstrap) {
    & (Join-Path $PSScriptRoot 'bootstrap-windows-build.ps1')
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $installation) { throw 'MSVC installation not found.' }
$msbuild = Join-Path $installation 'MSBuild\Current\Bin\MSBuild.exe'
$output = Join-Path $repo "artifacts\scene-rewind\$Configuration"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$buildLog = Join-Path $output 'build.log'
$props = Join-Path $repo 'Root\Tests\SceneRewindTests.props'
& $msbuild (Join-Path $repo 'Root\Root.sln') /m /nologo /verbosity:quiet "/p:Configuration=$Configuration" /p:Platform=x64 `
    "/p:ForceImportBeforeCppTargets=$props" /fl "/flp:LogFile=$buildLog;Verbosity=normal" | Out-Null
if ($LASTEXITCODE -ne 0) {
    Select-String -LiteralPath $buildLog -Pattern 'error' | Select-Object -First 10 | ForEach-Object { Write-Host $_.Line }
    throw "Scene rewind build failed. See $buildLog"
}
Select-String -LiteralPath $buildLog -Pattern 'SceneRewindTests.*warning' | Select-Object -First 10 | ForEach-Object { Write-Host $_.Line }

$executable = Join-Path $repo "Root\x64\$Configuration\SceneRewindTests.exe"
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) { throw "Test executable was not found: $executable" }
$previousPath = $env:Path
if ($Configuration -eq 'Debug') {
    # Debug CRTは通常のPATHにないため、SDKの配置先を追加します。
    $debugCrt = Get-ChildItem (Join-Path $installation 'VC\Redist\MSVC') -Filter vcruntime140d.dll -File -Recurse |
        Where-Object FullName -Match '\\debug_nonredist\\x64\\' | Sort-Object FullName -Descending | Select-Object -First 1
    $debugUcrt = Get-ChildItem (Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin') -Filter ucrtbased.dll -File -Recurse |
        Where-Object FullName -Match '\\x64\\ucrt\\' | Sort-Object FullName -Descending | Select-Object -First 1
    if (-not $debugCrt -or -not $debugUcrt) { throw 'Debug CRT was not found.' }
    $env:Path = "$($debugCrt.DirectoryName);$($debugUcrt.DirectoryName);$previousPath"
}
try {
    $stdout = Join-Path $output 'results.log'
    $stderr = Join-Path $output 'errors.log'
    $process = Start-Process -FilePath $executable -ArgumentList '--measure' -WorkingDirectory (Join-Path $repo 'Root\Root') `
        -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    # Windows PowerShell 5.1では、終了前にHandleを取得しないとExitCodeが空になります。
    $null = $process.Handle
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
        $process.Kill()
        throw "Scene rewind tests timed out after $TimeoutSeconds seconds."
    }
    Get-Content -LiteralPath $stdout
    if ($process.ExitCode -ne 0) {
        Get-Content -LiteralPath $stderr -Tail 15
        throw "Scene rewind tests failed (exit=$($process.ExitCode)). Logs: $output"
    }
} finally {
    $env:Path = $previousPath
}
