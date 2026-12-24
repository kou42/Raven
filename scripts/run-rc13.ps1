[CmdletBinding()]
param(
    [string]$VcpkgInstalled = 'C:\tools\vcpkg\installed\x64-windows',
    [string]$VulkanSdk = $env:VULKAN_SDK
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$root = Join-Path $repo 'Root/Root'
$release = Join-Path $repo 'Root/x64/Release'
$output = Join-Path $repo 'artifacts/rc13'
if (-not $VulkanSdk -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    throw 'Run in an x64 Visual Studio developer shell with VULKAN_SDK set.'
}
& python (Join-Path $PSScriptRoot 'prepare-rc13-trace.py')
if ($LASTEXITCODE -ne 0) { throw 'Source generation failed.' }
$libraries = foreach ($name in @('Foundation','Data','Network','Diagnostics','Graphics','Audio','Runtime','Editor')) {
    Join-Path $release "Raven.$name/Raven.$name.lib"
}
$arguments = @(
    '/nologo','/std:c++latest','/utf-8','/EHsc','/W4','/MD','/O2','/DNDEBUG','/DNOMINMAX',
    '/D_ENABLE_EXTENDED_ALIGNED_STORAGE',"/I$root","/I$root/include","/I$VcpkgInstalled/include",
    "/I$VulkanSdk/Include",'Trace.cpp','Bridge.cpp','Solver.cpp','World.cpp'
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
    & cl.exe @arguments '/Fe:trace.exe' @link *> build.log
    if ($LASTEXITCODE -ne 0) { throw 'See build.log' }
} finally {
    Pop-Location
}
$originalPath = $env:Path
Push-Location $root
try {
    $env:Path = "$release;$VcpkgInstalled/bin;$originalPath"
    $log = Join-Path $output 'trace.log'
    & (Join-Path $output 'trace.exe') > $log
    if ($LASTEXITCODE -ne 0 -or @(Select-String -Path $log -Pattern '^EI605 free-gravity').Count -ne 6) {
        throw "Unexpected result in $log"
    }
} finally {
    $env:Path = $originalPath
    Pop-Location
}
& python (Join-Path $PSScriptRoot 'summarize-rc13.py')
if ($LASTEXITCODE -ne 0) { throw 'Summary failed.' }
