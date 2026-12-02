[CmdletBinding()]
param(
    [ValidateRange(1, 20)]
    [int]$Repeats = 3,
    [string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$build = Join-Path $repo 'Root/x64/Release'
$exe = (Resolve-Path (Join-Path $build 'RavenUIGPUTests.exe')).Path
$sdk = Join-Path $env:VULKAN_SDK 'Bin'
$shaderDirectory = Join-Path $repo 'Root/Root/Raven/Assets/Shaders/Compute'
$shaderOutput = (New-Item -ItemType Directory -Force -Path (Join-Path $repo 'Root/Tests/x64/ComputeShaders')).FullName

function Build-ComputeShader([string]$Source, [string]$Name, [string[]]$Defines) {
    $sourcePath = Join-Path $shaderDirectory $Source
    $binaryPath = Join-Path $shaderOutput $Name
    & (Join-Path $sdk 'glslc.exe') @Defines "$sourcePath.comp" -o "$binaryPath.spv"
    if ($LASTEXITCODE -ne 0) { throw "$Name SPIR-V compilation failed." }
    & (Join-Path $sdk 'dxc.exe') -WX -T cs_6_0 -E CSMain @Defines "$sourcePath.hlsl" -Fo "$binaryPath.dxil"
    if ($LASTEXITCODE -ne 0) { throw "$Name DXIL compilation failed." }
}

foreach ($width in 64, 128, 256) {
    Build-ComputeShader Scan "Scan-$width" "-DSCAN_WORKGROUP_SIZE=$width"
}
Build-ComputeShader Histogram Histogram
Build-ComputeShader RadixSort RadixSort
Build-ComputeShader RadixSort RadixSort-Mask '-DRAVEN_RADIX_MASK=1'

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $build ('gpu-compute-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
}
$output = (New-Item -ItemType Directory -Path $OutputDirectory).FullName
$commit = & git -C $repo rev-parse HEAD
if ($LASTEXITCODE -ne 0) { throw 'Could not read the Git commit.' }
$changes = @(& git -C $repo status --porcelain)
if ($LASTEXITCODE -ne 0) { throw 'Could not read the Git working tree.' }
$controllers = @(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Select-Object Name, DriverVersion)
$shaderHashes = @(Get-ChildItem -LiteralPath $shaderOutput -File |
    Where-Object Name -Match '^(Scan-(64|128|256)|Histogram|RadixSort(-Mask)?)\.(spv|dxil)$' |
    Get-FileHash | Select-Object @{Name = 'Name'; Expression = { Split-Path $_.Path -Leaf }}, Hash)
[ordered]@{
    commit = $commit
    changes = $changes
    configuration = 'Release'
    executableSha256 = (Get-FileHash -LiteralPath $exe).Hash
    videoControllers = $controllers
    shaderHashes = $shaderHashes
    validation = [ordered]@{
        rhi = $env:RAVEN_RHI_VALIDATION
        dx12Gpu = $env:RAVEN_DX12_GPU_VALIDATION
        vulkanSync = $env:VK_LAYER_VALIDATE_SYNC
    }
} | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $output 'metadata.json')

$fields = @('backend', 'workload', 'count', 'variant', 'workgroup', 'radixBits', 'bins', 'mode', 'distribution',
    'samples', 'warmups', 'gpuMedianUs', 'gpuP95Us', 'cpuMedianUs', 'cpuP95Us',
    'dispatches', 'barriers', 'readbackBytes', 'allocationBytes', 'scratchBytes', 'estimatedBytes')
$expected = @{ radix = 8; histogram = 4 }
$previousRadixMask = $env:RAVEN_RADIX_MASK_BENCHMARK
$env:RAVEN_RADIX_MASK_BENCHMARK = '1'
Push-Location (Join-Path $repo 'Root/Root')
try {
    $rows = foreach ($run in 1..$Repeats) {
        foreach ($backend in 'opengl', 'vulkan', 'dx12') {
            foreach ($workload in 'scan', 'radix', 'histogram') {
                $log = Join-Path $output "$run-$backend-$workload.log"
                & $exe "--$workload=$backend" *> $log
                if ($LASTEXITCODE -ne 0) { throw "GPU test failed. See $log." }
                $records = @(Select-String -LiteralPath $log -Pattern '^compute_benchmark ')
                if (($workload -eq 'scan' -and $records.Count -notin 2, 4, 6) -or
                    ($expected.ContainsKey($workload) -and $records.Count -ne $expected[$workload])) {
                    throw "Unexpected benchmark count in $log."
                }
                foreach ($record in $records) {
                    $values = @{}
                    foreach ($token in ($record.Line -split ' ' | Select-Object -Skip 1)) {
                        $key, $value = $token -split '=', 2
                        $values[$key] = $value
                    }
                    $row = [ordered]@{ run = $run }
                    foreach ($field in $fields) { $row[$field] = $values[$field] }
                    [pscustomobject]$row
                }
            }
        }
    }
    $rows | Export-Csv -LiteralPath (Join-Path $output 'compute.csv') -NoTypeInformation
}
finally {
    Pop-Location
    $env:RAVEN_RADIX_MASK_BENCHMARK = $previousRadixMask
}
Write-Output $output
