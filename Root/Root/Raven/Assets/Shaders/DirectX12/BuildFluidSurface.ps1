# Build DXIL for the fluid surface shaders.
# Keep this script ASCII-only for Windows PowerShell 5.1 compatibility.
param(
    [string]$Dxc = "dxc.exe"
)
$ErrorActionPreference = "Stop"
$shader = Join-Path $PSScriptRoot "FluidSurface.hlsl"
$compiler = Get-Command $Dxc -ErrorAction SilentlyContinue
if ($null -eq $compiler -and $env:WindowsSdkVerBinPath) {
    $sdkDxc = Join-Path $env:WindowsSdkVerBinPath "x64/dxc.exe"
    if (Test-Path -LiteralPath $sdkDxc) {
        $Dxc = $sdkDxc
        $compiler = Get-Command $Dxc -ErrorAction SilentlyContinue
    }
}
if ($null -eq $compiler) {
    throw "dxc.exe was not found. Install DXC and add it to PATH."
}
if ((Test-Path -LiteralPath $shader) -eq $false) {
    throw "Shader was not found: $shader"
}
$stages = @(
    @{ Profile = "vs_6_0"; Entry = "ParticleVS"; Output = "FluidSurface.particle.vs.dxil" },
    @{ Profile = "vs_6_0"; Entry = "ScreenVS"; Output = "FluidSurface.screen.vs.dxil" },
    @{ Profile = "ps_6_0"; Entry = "DepthPS"; Output = "FluidSurface.depth.ps.dxil" },
    @{ Profile = "ps_6_0"; Entry = "ThicknessPS"; Output = "FluidSurface.thickness.ps.dxil" },
    @{ Profile = "ps_6_0"; Entry = "SmoothPS"; Output = "FluidSurface.smooth.ps.dxil" },
    @{ Profile = "ps_6_0"; Entry = "CompositePS"; Output = "FluidSurface.composite.ps.dxil" }
)
foreach ($stage in $stages) {
    $output = Join-Path $PSScriptRoot $stage.Output
    & $Dxc -T $stage.Profile -E $stage.Entry -Fo $output $shader
    if ($LASTEXITCODE -ne 0) { throw "Fluid surface DXIL compilation failed: $($stage.Entry)" }
}
