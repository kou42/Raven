// Vulkanの例。ウィンドウは不要。
// 引数には、ビルドが作ったシェーダーのフォルダ（CMakeのRAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY）を渡す。
#include "ExampleSimulation.h"

#include "Raven/Physics/Standalone/GPUPhysicsShader.h"
#include "Raven/Platform/Vulkan/VulkanComputeContext.h"

#include <cstdio>

int main(int argumentCount, char** pArguments)
{
    if (argumentCount != 2)
    {
        std::fprintf(stderr, "usage: %s <compiled shader directory>\n", pArguments[0]);
        return 1;
    }
    // この例はGPUのない環境でも動かすため、CPUで動くDeviceも許可する。通常は既定値のままでよい。
    Raven::VulkanComputeContextSpecification specification;
    specification.m_IsCpuDeviceAllowed = true;
    Raven::VulkanComputeError error = Raven::VulkanComputeError::None;
    const auto context = Raven::VulkanComputeContext::Create(specification, &error);
    const auto binaries = Raven::ph::LoadGPUSPHShaderBinaries(pArguments[1], Raven::ph::GPUPhysicsShaderFormat::VulkanSpirv);
    if (context == nullptr || binaries == nullptr)
    {
        std::fprintf(stderr, "error=%d, shaders=%d\n", static_cast<int>(error), binaries != nullptr);
        return 1;
    }
    std::printf("device=%s\n", context->GetDeviceName().c_str());
    const Raven::ph::SPHExecution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {},
        std::nullopt, binaries};
    return RunExampleSimulation(&device, Raven::ph::SPHExecution::Backend::GPU) ? 0 : 1;
}
