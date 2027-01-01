#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <span>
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

const char* GetBinaryName(GPUPhysicsShader shader)
{
    // cmake/RavenPhysicsGPUShaders.cmakeの名前と対応する。
    switch (shader)
    {
    case GPUPhysicsShader::DenseSDF:
        return "DenseSDF";
    case GPUPhysicsShader::SparseSDF:
        return "SparseSDF";
    case GPUPhysicsShader::SPH:
        return nullptr;
    case GPUPhysicsShader::GridFluidVelocity:
        return "GridFluidVelocity";
    case GPUPhysicsShader::GridFluidParticles:
        return "GridFluidParticles";
    case GPUPhysicsShader::GridPoisson:
        return "GridPoisson";
    case GPUPhysicsShader::Reduction:
        return "Reduction";
    case GPUPhysicsShader::AMRDiffusion1D:
        return "AMRDiffusion1D";
    }
    return nullptr;
}

// 命令の区切りが末尾と一致し、最後の命令が関数の終わりであることまで確認して、途中で切れたファイルをDriverへ渡さない。
bool ReadSpirv(const std::string& bytes, std::vector<std::uint32_t>& words)
{
    constexpr std::uint32_t Magic = 0x07230203u;
    constexpr std::size_t HeaderWords = 5;
    constexpr std::uint32_t FunctionEnd = 56;
    if (bytes.size() % sizeof(std::uint32_t) != 0 || bytes.size() <= HeaderWords * sizeof(std::uint32_t))
    {
        return false;
    }
    words.resize(bytes.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), bytes.data(), bytes.size());
    if (words[0] != Magic)
    {
        return false;
    }
    std::size_t position = HeaderWords;
    std::uint32_t operation = 0;
    while (position < words.size())
    {
        const std::size_t wordCount = words[position] >> 16;
        if (wordCount == 0 || wordCount > words.size() - position)
        {
            return false;
        }
        operation = words[position] & 0xffffu;
        position += wordCount;
    }
    return operation == FunctionEnd;
}

// DXILのファイルは"DXBC"で始まり、先頭から24 byte目にファイル全体の大きさを持つ。
bool ReadDxil(const std::string& bytes, std::vector<std::byte>& bytecode)
{
    constexpr std::size_t SizeOffset = 24;
    constexpr std::size_t HeaderBytes = 32;
    if (bytes.size() < HeaderBytes || bytes.starts_with("DXBC") == false)
    {
        return false;
    }
    std::uint32_t size = 0;
    std::memcpy(&size, bytes.data() + SizeOffset, sizeof(size));
    if (size != bytes.size())
    {
        return false;
    }
    bytecode.resize(bytes.size());
    std::memcpy(bytecode.data(), bytes.data(), bytes.size());
    return true;
}

// ビルドが残した「変換に使ったソース」と、現在のソースを比べる。中身は本文、共通部分（.inc）の順に並ぶ。
bool IsSourceCurrent(const std::filesystem::path& binaryPath, const std::filesystem::path& sourcePath)
{
    constexpr std::string_view Directive = "#include \"";
    std::string current = ReadText(sourcePath);
    if (current.empty())
    {
        return false;
    }
    const std::string body = current;
    for (std::size_t position = body.find(Directive); position != std::string::npos; position = body.find(Directive, position + 1))
    {
        const std::size_t nameBegin = position + Directive.size();
        const std::size_t nameEnd = body.find('"', nameBegin);
        if (nameEnd == std::string::npos)
        {
            return false;
        }
        const std::string text = ReadText(sourcePath.parent_path() / body.substr(nameBegin, nameEnd - nameBegin));
        if (text.empty())
        {
            return false;
        }
        current += text;
    }
    std::filesystem::path snapshotPath = binaryPath;
    snapshotPath += ".source";
    std::string snapshot = ReadText(snapshotPath);
    // 改行の種類だけの違いは、計算に影響しない。
    std::erase(current, '\r');
    std::erase(snapshot, '\r');
    return current == snapshot;
}

bool ReadBinary(const std::filesystem::path& binaryDirectory, const std::string& name, GPUPhysicsShader shader,
    GPUPhysicsShaderFormat format, const std::filesystem::path& sourceDirectory,
    std::vector<std::uint32_t>& spirv, std::vector<std::byte>& bytecode)
{
    const bool isVulkan = format == GPUPhysicsShaderFormat::VulkanSpirv;
    const std::filesystem::path path = binaryDirectory / (name + (isVulkan ? ".spv" : ".dxil"));
    const std::string bytes = ReadText(path);
    if ((isVulkan ? ReadSpirv(bytes, spirv) : ReadDxil(bytes, bytecode)) == false)
    {
        return false;
    }
    if (sourceDirectory.empty())
    {
        return true;
    }
    std::filesystem::path sourcePath = sourceDirectory / GetFileName(shader);
    if (isVulkan == false)
    {
        sourcePath.replace_extension(".hlsl");
    }
    return IsSourceCurrent(path, sourcePath);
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

std::optional<RHIComputePipelineSpecification> LoadGPUPhysicsShaderBinary(
    const std::filesystem::path& binaryDirectory, GPUPhysicsShader shader, GPUPhysicsShaderFormat format,
    const std::filesystem::path& sourceDirectory)
{
    const char* pName = GetBinaryName(shader);
    RHIComputePipelineSpecification specification;
    if (pName == nullptr || ReadBinary(binaryDirectory, pName, shader, format, sourceDirectory,
        specification.VulkanSpirv, specification.DirectX12Bytecode) == false)
    {
        return std::nullopt;
    }
    return specification;
}

Ref<const GPUSPHShaderBinaries> LoadGPUSPHShaderBinaries(const std::filesystem::path& binaryDirectory,
    GPUPhysicsShaderFormat format, const std::filesystem::path& sourceDirectory)
{
    // GPUSPH::Passの先頭からの順。
    constexpr std::array StageNames{"Clear", "Build", "Density", "Force", "Integrate", "CFLBegin", "CFLReduce", "CFLChoose"};
    auto binaries = CreateRef<GPUSPHShaderBinaries>();
    const auto read = [&](const char* pTiming, std::span<GPUSPHShaderBinaries::Stage> stages)
    {
        for (std::size_t index = 0; index < stages.size(); ++index)
        {
            if (ReadBinary(binaryDirectory, std::string("SPH") + pTiming + StageNames[index], GPUPhysicsShader::SPH, format,
                sourceDirectory, stages[index].m_VulkanSpirv, stages[index].m_DirectX12Bytecode) == false)
            {
                return false;
            }
        }
        return true;
    };
    return read("Fixed", binaries->m_FixedStages) && read("Adaptive", binaries->m_AdaptiveStages) ? binaries : nullptr;
}

} // namespace Raven::ph
