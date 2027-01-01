#pragma once

#include <filesystem>
#include <optional>

#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Renderer/RHI/RHICompute.h"

namespace Raven::ph
{

// GPUの物理計算が使うCompute Shaderです。
enum class GPUPhysicsShader
{
    DenseSDF,           // DenseSDFGenerator::Prepare()
    SparseSDF,          // SparseSDFUpdater::PrepareBatch()
    SPH,                // SPHExecution::GpuDevice::m_ShaderSource、GPUSPH。OpenGLSourceを渡します
    GridFluidVelocity,  // GPUGridFluid::Prepare()のgridShader
    GridFluidParticles, // GPUGridFluid::Prepare()のparticleShader
    GridPoisson,        // GPUGridPoisson::Prepare()のstencilShader
    Reduction,          // GPUGridPoisson::Prepare()のreductionShader、GPUParallelReduction
    AMRDiffusion1D      // GPUAMRDiffusion1D::Prepare()
};

// shaderDirectoryからShaderを読み、共通部分（.inc）を展開した1つのソースにします。
// shaderDirectoryは、リポジトリのRoot/Root/Raven/Assets/Shadersと同じ構成のフォルダです。探索や既定の場所は
// 持たないため、実行時のカレントフォルダに依存したくない場合は絶対パスを渡してください。
// OpenGLSourceだけを設定します。LocalSizeとLayoutは、渡した先の計算クラスが設定します。
// ファイルがない、空、または共通部分を展開できない場合はstd::nulloptです。
// VulkanとDirectX 12では、下のLoadGPUPhysicsShaderBinary()を使います。
std::optional<RHIComputePipelineSpecification> LoadGPUPhysicsShader(
    const std::filesystem::path& shaderDirectory, GPUPhysicsShader shader);

enum class GPUPhysicsShaderFormat
{
    VulkanSpirv,     // .spv
    DirectX12Bytecode // .dxil。流体（SPHとGridFluid）のShaderはまだありません
};

// ビルドで作ったコンパイル済みShaderを読みます。実行時にコンパイラは使いません。
// binaryDirectoryは、CMakeのRAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORYと同じ構成のフォルダです。
// sourceDirectory（LoadGPUPhysicsShaderのshaderDirectoryと同じ）を渡すと、バイナリを作った時のソースと比べ、
// 違いがあれば読み込みません。ソースを配布しない場合は省略できます。
// ファイルがない、途中で切れている、別の形式、またはソースより古い場合はstd::nulloptです。
// SPHは段階ごとに分かれるため、LoadGPUSPHShaderBinaries()を使ってください。
std::optional<RHIComputePipelineSpecification> LoadGPUPhysicsShaderBinary(
    const std::filesystem::path& binaryDirectory, GPUPhysicsShader shader, GPUPhysicsShaderFormat format,
    const std::filesystem::path& sourceDirectory = {});

// 固定刻みの5段階と可変刻みの8段階をすべて読みます。1つでも読めなければnullptrです。
Ref<const GPUSPHShaderBinaries> LoadGPUSPHShaderBinaries(const std::filesystem::path& binaryDirectory,
    GPUPhysicsShaderFormat format, const std::filesystem::path& sourceDirectory = {});

} // namespace Raven::ph
