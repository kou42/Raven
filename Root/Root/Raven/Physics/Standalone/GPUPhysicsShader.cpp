#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace Raven::ph
{
namespace
{
std::string ReadText(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const char* GetFileName(GPUPhysicsShader shader)
{
    switch (shader)
    {
    case GPUPhysicsShader::DenseSDF:
        return "DenseSDF.comp";
    case GPUPhysicsShader::SparseSDF:
        return "SparseSDF.comp";
    case GPUPhysicsShader::SPH:
        return "GPUSPH.comp";
    case GPUPhysicsShader::GridFluidVelocity:
    case GPUPhysicsShader::GridFluidParticles:
        return "GPUGridFluid.comp";
    case GPUPhysicsShader::GridPoisson:
        return "Compute/GridPoisson.comp";
    case GPUPhysicsShader::Reduction:
        return "Compute/Reduction.comp";
    case GPUPhysicsShader::AMRDiffusion1D:
        return "Compute/AMRDiffusion1D.comp";
    }
    return nullptr;
}

// OpenGLのGLSLは#includeを持たないため、渡す前に置き換える。現在の.incは別の.incを読み込まない。
// 読み込む側があれば、展開した位置から再び探すため、そのまま展開される。回数の上限は循環を止めるため。
bool ExpandIncludes(const std::filesystem::path& directory, std::string& source)
{
    constexpr std::string_view Directive = "#include \"";
    constexpr int MaximumIncludes = 32;
    std::size_t position = source.find(Directive);
    for (int count = 0; position != std::string::npos; ++count)
    {
        const std::size_t nameBegin = position + Directive.size();
        const std::size_t nameEnd = source.find('"', nameBegin);
        if (nameEnd == std::string::npos || count == MaximumIncludes)
        {
            return false;
        }
        const std::string text = ReadText(directory / source.substr(nameBegin, nameEnd - nameBegin));
        if (text.empty())
        {
            return false;
        }
        source.replace(position, nameEnd + 1 - position, text);
        position = source.find(Directive, position);
    }
    return true;
}
} // namespace

std::optional<RHIComputePipelineSpecification> LoadGPUPhysicsShader(
    const std::filesystem::path& shaderDirectory, GPUPhysicsShader shader)
{
    const char* pFileName = GetFileName(shader);
    if (pFileName == nullptr)
    {
        return std::nullopt;
    }
    const std::filesystem::path path = shaderDirectory / pFileName;
    RHIComputePipelineSpecification specification;
    std::string& source = specification.OpenGLSource;
    source = ReadText(path);
    if (source.empty() || ExpandIncludes(path.parent_path(), source) == false)
    {
        return std::nullopt;
    }
    if (shader == GPUPhysicsShader::GridFluidVelocity)
    {
        // 1つのファイルに速度と粒子の2つの計算がある。#versionは先頭の行に必要なので、その次へ定義を入れる。
        const std::size_t lineEnd = source.find('\n');
        if (lineEnd == std::string::npos)
        {
            return std::nullopt;
        }
        source.insert(lineEnd + 1, "#define RAVEN_GRID\n");
    }
    return specification;
}

} // namespace Raven::ph
