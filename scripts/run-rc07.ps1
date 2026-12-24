[CmdletBinding()]
param(
    [string]$VcpkgInstalled = 'C:\tools\vcpkg\installed\x64-windows',
    [string]$VulkanSdk = $env:VULKAN_SDK
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$root = Join-Path $repo 'Root/Root'
$release = Join-Path $repo 'Root/x64/Release'
$output = Join-Path $repo 'artifacts/rc07'
if (-not $VulkanSdk -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    throw 'Run in an x64 Visual Studio developer shell with VULKAN_SDK set.'
}
& python (Join-Path $PSScriptRoot 'prepare-rc07-trace.py')
if ($LASTEXITCODE -ne 0) { throw 'Source generation failed.' }
$libraries = foreach ($name in @('Foundation','Data','Network','Diagnostics','Graphics','Audio','Runtime','Editor')) {
    Join-Path $release "Raven.$name/Raven.$name.lib"
}
$arguments = @(
    '/nologo','/std:c++latest','/utf-8','/EHsc','/W4','/MD','/O2','/DNDEBUG','/DNOMINMAX',
    '/D_ENABLE_EXTENDED_ALIGNED_STORAGE',"/I$root","/I$root/include","/I$VcpkgInstalled/include",
    "/I$VulkanSdk/Include",'Trace.cpp','Bridge.cpp','Solver.cpp'
)
$link = @(
    '/link',"/LIBPATH:$root/lib","/LIBPATH:$VulkanSdk/Lib","/LIBPATH:$VcpkgInstalled/lib",
    "/LIBPATH:$VcpkgInstalled/lib/manual-link",'vulkan-1.lib','d3d12.lib','dxgi.lib','d3dcompiler.lib',
    'glfw3.lib','ws2_32.lib','kernel32.lib','user32.lib','gdi32.lib','winspool.lib','comdlg32.lib',
    'advapi32.lib','shell32.lib','ole32.lib','oleaut32.lib','uuid.lib','odbc32.lib','odbccp32.lib',
    "$VcpkgInstalled/lib/*.lib"
) + $libraries
Push-Location $output
try {
    foreach ($kind in @('velocity','timing')) {
        $defines = @()
        if ($kind -eq 'timing') { $defines += '/DRC07_TIMING' }
        & cl.exe @arguments @defines "/Fe:$kind.exe" @link *> "$kind-build.log"
        if ($LASTEXITCODE -ne 0) { throw "See $kind-build.log" }
    }
} finally {
    Pop-Location
}
$originalPath = $env:Path
Push-Location $root
try {
    $env:Path = "$release;$VcpkgInstalled/bin;$originalPath"
    # 既存の自由重力判定は失敗する。途中終了と区別するため両motorの結果を確認する。
    foreach ($run in @('velocity') + (0..5 | ForEach-Object { "timing-$_" })) {
        $kind = ($run -split '-')[0]
        $log = Join-Path $output "$run.log"
        & (Join-Path $output "$kind.exe") > $log
        if ($LASTEXITCODE -ne 1 -or @(Select-String -Path $log -Pattern '^EI605 free-gravity').Count -ne 2) {
            throw "Unexpected result in $log"
        }
    }
} finally {
    $env:Path = $originalPath
    Pop-Location
}
& python (Join-Path $PSScriptRoot 'summarize-rc07.py')
if ($LASTEXITCODE -ne 0) { throw 'Summary failed.' }
