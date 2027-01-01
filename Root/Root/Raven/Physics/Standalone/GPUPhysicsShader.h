#pragma once

#include <filesystem>
#include <optional>

#include "Raven/Renderer/RHI/RHICompute.h"

namespace Raven::ph
{

// GPUの物理計算が使うOpenGLのCompute Shaderです。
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
//
// VulkanとDirectX 12のバイナリは作りません。使う場合は、利用側でコンパイルした結果を
// RHIComputePipelineSpecificationへ設定してください。SPHと格子の流体はOpenGLだけに対応しています。
std::optional<RHIComputePipelineSpecification> LoadGPUPhysicsShader(
    const std::filesystem::path& shaderDirectory, GPUPhysicsShader shader);

} // namespace Raven::ph
