// PGB02: コンパイル済みShaderの読み込み。GPUは使わない。Shaderをビルドした構成では、作られた全ファイルも読む。
#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace Physics = Raven::ph;
using Shader = Physics::GPUPhysicsShader;
using Format = Physics::GPUPhysicsShaderFormat;

namespace
{
const std::filesystem::path SourceDirectory = RAVEN_PHYSICS_SHADER_DIRECTORY;

void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(1);
    }
}

void WriteFile(const std::filesystem::path& path, const std::string& bytes)
{
    std::ofstream file(path, std::ios::binary);
    file << bytes;
    Check(file.good(), "write a test file");
}

// 読み込みの検査だけを通る、最小のSPIR-Vです。ヘッダーの5語と、OpFunctionEndを含みます。
std::string MakeSpirv()
{
    const std::vector<std::uint32_t> words{0x07230203u, 0x00010000u, 0u, 1u, 0u, 0x00020011u, 1u, 0x00010038u};
    std::string bytes(words.size() * sizeof(std::uint32_t), '\0');
    std::memcpy(bytes.data(), words.data(), bytes.size());
    return bytes;
}

std::string MakeDxil()
{
    std::string bytes(64, '\0');
    bytes.replace(0, 4, "DXBC");
    const auto size = static_cast<std::uint32_t>(bytes.size());
    std::memcpy(bytes.data() + 24, &size, sizeof(size));
    return bytes;
}

void TestFormats(const std::filesystem::path& directory)
{
    const auto load = [&](Format format)
    {
        return Physics::LoadGPUPhysicsShaderBinary(directory, Shader::DenseSDF, format);
    };
    Check(load(Format::VulkanSpirv).has_value() == false && load(Format::DirectX12Bytecode).has_value() == false, "missing binary");
    const std::string spirv = MakeSpirv();
    const std::string dxil = MakeDxil();
    WriteFile(directory / "DenseSDF.spv", spirv);
    WriteFile(directory / "DenseSDF.dxil", dxil);
    const auto vulkan = load(Format::VulkanSpirv);
    Check(vulkan.has_value() && vulkan->VulkanSpirv.size() == spirv.size() / 4 && vulkan->DirectX12Bytecode.empty() &&
        vulkan->OpenGLSource.empty(), "SPIR-V");
    const auto directX12 = load(Format::DirectX12Bytecode);
    Check(directX12.has_value() && directX12->DirectX12Bytecode.size() == dxil.size() && directX12->VulkanSpirv.empty() &&
        directX12->OpenGLSource.empty(), "DXIL");

    // 別のBackendのファイル、途中で切れたファイル。
    WriteFile(directory / "DenseSDF.spv", dxil);
    Check(load(Format::VulkanSpirv).has_value() == false, "DXIL instead of SPIR-V");
    WriteFile(directory / "DenseSDF.dxil", spirv);
    Check(load(Format::DirectX12Bytecode).has_value() == false, "SPIR-V instead of DXIL");
    for (const std::size_t removed : {std::size_t{1}, std::size_t{4}, std::size_t{8}, spirv.size()})
    {
        WriteFile(directory / "DenseSDF.spv", spirv.substr(0, spirv.size() - removed));
        Check(load(Format::VulkanSpirv).has_value() == false, "truncated SPIR-V");
    }
    WriteFile(directory / "DenseSDF.dxil", dxil.substr(0, dxil.size() - 4));
    Check(load(Format::DirectX12Bytecode).has_value() == false, "truncated DXIL");

    WriteFile(directory / "DenseSDF.spv", spirv);
    Check(Physics::LoadGPUPhysicsShaderBinary(directory, Shader::SPH, Format::VulkanSpirv).has_value() == false, "SPH has its own loader");
    Check(Physics::LoadGPUSPHShaderBinaries(directory, Format::VulkanSpirv) == nullptr, "missing SPH stages");
}

// 変換に使ったソースと現在のソースが違えば読まない。共通部分だけの変更も見つける。改行の種類は問わない。
void TestStaleBinary(const std::filesystem::path& directory)
{
    const auto sources = directory / "source";
    std::filesystem::create_directories(sources);
    const std::string body = "#include \"DenseSDF.inc\"\nvoid main() {}\n";
    const std::string common = "float value;\n";
    WriteFile(sources / "DenseSDF.comp", body);
    WriteFile(sources / "DenseSDF.inc", common);
    WriteFile(directory / "DenseSDF.spv", MakeSpirv());
    const auto canLoad = [&]
    {
        return Physics::LoadGPUPhysicsShaderBinary(directory, Shader::DenseSDF, Format::VulkanSpirv, sources).has_value();
    };
    Check(canLoad() == false, "binary without its source snapshot");
    WriteFile(directory / "DenseSDF.spv.source", body + common);
    Check(canLoad(), "current binary");
    WriteFile(sources / "DenseSDF.inc", "float value;\r\n");
    Check(canLoad(), "line endings do not matter");
    WriteFile(sources / "DenseSDF.inc", "double value;\n");
    Check(canLoad() == false, "changed include");
    std::filesystem::remove(sources / "DenseSDF.inc");
    Check(canLoad() == false, "missing include");
    WriteFile(sources / "DenseSDF.inc", common);
    WriteFile(sources / "DenseSDF.comp", body + "\n");
    Check(canLoad() == false, "changed source");
}

[[maybe_unused]] void TestBuiltShaders(const std::filesystem::path& directory, Format format, bool hasFluids)
{
    for (const Shader shader : {Shader::DenseSDF, Shader::SparseSDF, Shader::GridPoisson, Shader::Reduction, Shader::AMRDiffusion1D,
        Shader::GridFluidVelocity, Shader::GridFluidParticles})
    {
        const bool isFluid = shader == Shader::GridFluidVelocity || shader == Shader::GridFluidParticles;
        const bool isLoaded = Physics::LoadGPUPhysicsShaderBinary(directory, shader, format, SourceDirectory).has_value();
        Check(isLoaded == (isFluid == false || hasFluids), "built shader");
    }
    Check((Physics::LoadGPUSPHShaderBinaries(directory, format, SourceDirectory) != nullptr) == hasFluids, "built SPH stages");
}
} // namespace

int main()
{
    const auto directory = std::filesystem::temp_directory_path() / RAVEN_PHYSICS_TEST_DIRECTORY_NAME;
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    TestFormats(directory);
    TestStaleBinary(directory);
    std::filesystem::remove_all(directory);
#if RAVEN_PHYSICS_TEST_VULKAN_SHADERS
    TestBuiltShaders(RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY, Format::VulkanSpirv, true);
    std::printf("Built SPIR-V files passed\n");
#endif
#if RAVEN_PHYSICS_TEST_DX12_SHADERS
    // 流体のHLSLはPGB06で追加する。
    TestBuiltShaders(RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY, Format::DirectX12Bytecode, false);
    std::printf("Built DXIL files passed\n");
#endif
    std::printf("PGB02 shader tests passed\n");
    return 0;
}
