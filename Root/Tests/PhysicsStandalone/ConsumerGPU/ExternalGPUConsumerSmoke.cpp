// checkout外のプロジェクトから、SPHをGPU優先で実行する最小の例。使えないときはCPUで続ける。
#include "Raven/Physics/Fluid/SPHExecution.h"
#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#if CONSUMER_USES_OPENGL
#include "Raven/Platform/OpenGL/RHI/OpenGLCompute.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#endif
#if CONSUMER_USES_VULKAN
#include "Raven/Platform/Vulkan/VulkanComputeContext.h"
#endif
#if CONSUMER_USES_DX12
#include "Raven/Platform/DirectX12/DX12ComputeContext.h"
#endif

#include <chrono>
#include <cstdio>
#include <vector>

namespace Physics = Raven::ph;
using Execution = Physics::SPHExecution;

namespace
{
bool Simulate(const Execution::GpuDevice* pDevice, Execution::Backend expected)
{
    std::vector<Physics::FluidParticle> particles(8);
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Position = {0.05f * static_cast<float>(index), 0.5f, 0.0f};
        particles[index].Mass = 0.1f;
    }
    // GPUの近傍格子は開始時の範囲で固定される。箱の境界を有効にすると、格子が箱全体を含む。
    Physics::SPHSettings settings;
    settings.BoundaryEnabled = true;
    Execution execution;
    if (execution.Initialize(particles, settings, 0.002f, Physics::PhysicsExecutionMode::Auto, pDevice) == false ||
        execution.Advance(10, std::chrono::seconds(20)) == false)
    {
        return false;
    }
    std::printf("backend=%d reason=%d height=%f\n", static_cast<int>(execution.GetBackend()),
        static_cast<int>(execution.GetSelectionReason()), execution.GetConfirmedParticles()[0].Position.y);
    return execution.GetBackend() == expected && execution.GetCompletedSteps() == 10 &&
        execution.GetConfirmedParticles()[0].Position.y < 0.5f;
}

#if CONSUMER_USES_VULKAN
bool SimulateWithVulkan()
{
    // この確認はGPUのない環境でも動かすため、CPUで動くDeviceも許可する。通常は既定値のままでよい。
    Raven::VulkanComputeContextSpecification specification;
    specification.m_IsCpuDeviceAllowed = true;
    Raven::VulkanComputeError error = Raven::VulkanComputeError::None;
    const auto context = Raven::VulkanComputeContext::Create(specification, &error);
    const auto binaries = Physics::LoadGPUSPHShaderBinaries(CONSUMER_SHADER_BINARY_DIRECTORY,
        Physics::GPUPhysicsShaderFormat::VulkanSpirv);
    if (context == nullptr || binaries == nullptr)
    {
        std::fprintf(stderr, "Vulkan error=%d, shaders=%d\n", static_cast<int>(error), binaries != nullptr);
        return false;
    }
    const Execution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt, binaries};
    return Simulate(&device, Execution::Backend::GPU);
}
#endif

#if CONSUMER_USES_DX12
bool SimulateWithDX12()
{
    // この確認はGPUのない環境でも動かすため、WARP（CPUで動く実装）も許可する。通常は既定値のままでよい。
    Raven::DX12ComputeContextSpecification specification;
    specification.m_IsWarpAllowed = true;
    Raven::DX12ComputeError error = Raven::DX12ComputeError::None;
    const auto context = Raven::DX12ComputeContext::Create(specification, &error);
    const auto binaries = Physics::LoadGPUSPHShaderBinaries(CONSUMER_SHADER_BINARY_DIRECTORY,
        Physics::GPUPhysicsShaderFormat::DirectX12Bytecode);
    if (context == nullptr || binaries == nullptr)
    {
        std::fprintf(stderr, "DirectX 12 error=%d, shaders=%d\n", static_cast<int>(error), binaries != nullptr);
        return false;
    }
    const Execution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt, binaries};
    return Simulate(&device, Execution::Backend::GPU);
}
#endif
} // namespace

int main(int argumentCount, char** pArguments)
{
    if (argumentCount != 2)
    {
        std::fprintf(stderr, "usage: RavenPhysicsExternalGPUConsumer <shader directory>\n");
        return 1;
    }
    const auto shader = Physics::LoadGPUPhysicsShader(pArguments[1], Physics::GPUPhysicsShader::SPH);
    if (shader.has_value() == false || Simulate(nullptr, Execution::Backend::CPU) == false)
    {
        return 1;
    }
#if CONSUMER_USES_VULKAN
    if (SimulateWithVulkan() == false)
    {
        return 1;
    }
#endif
#if CONSUMER_USES_DX12
    if (SimulateWithDX12() == false)
    {
        return 1;
    }
#endif
#if CONSUMER_USES_OPENGL
    if (glfwInit() == GLFW_FALSE)
    {
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* pWindow = glfwCreateWindow(64, 64, "GPU consumer", nullptr, nullptr);
    if (pWindow == nullptr)
    {
        return 1;
    }
    glfwMakeContextCurrent(pWindow);
    bool isValid = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0;
    if (isValid)
    {
        // EncoderはContextより先に破棄する。
        const Execution::GpuDevice device{Raven::CreateOpenGLComputeCommandEncoder(),
            Raven::QueryOpenGLComputeCapabilities(), shader->OpenGLSource, std::nullopt};
        isValid = Simulate(&device, Execution::Backend::GPU);
    }
    glfwDestroyWindow(pWindow);
    glfwTerminate();
    return isValid ? 0 : 1;
#else
    return 0;
#endif
}
