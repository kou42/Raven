// PGB03 / PGB04: Raven::PhysicsGPUVulkanだけで、ウィンドウを使わずにGPU計算を実行する。
// CPUで動くDevice（Mesa llvmpipe等）でも実行できる。GPU実機の確認の代わりにはならない。
#include "GPUBackendBenchmark.h"
#include "GPUBackendComparison.h"
#include "StandaloneContextTests.h"

#include "Raven/Platform/Vulkan/VulkanComputeContext.h"

#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace Physics = Raven::ph;
using Shader = Physics::GPUPhysicsShader;
using Format = Physics::GPUPhysicsShaderFormat;
using Execution = Physics::SPHExecution;

// 送信と待機の関数を、このテストの実体で置き換える。通常はDriverの関数をそのまま呼び、必要なときだけ失敗を返す。
namespace
{
struct VulkanBackend
{
    using Context = Raven::VulkanComputeContext;
    static Raven::Ref<Context> CreateContext();
    static Execution::GpuDevice MakeSphDevice(const Raven::Ref<Context>& context);
    static Raven::RHIComputePipelineSpecification LoadTestShader(const char* pName);
    static std::vector<StandaloneContextTests::ContextFailure> GetFailures();

    inline static int s_Submissions = 0;
    inline static int s_Waits = 0;
    inline static bool s_IsCompletionHidden = false;
    inline static bool s_IsWaitTimingOut = false;
};
using Context = VulkanBackend::Context;

struct VulkanFaults
{
    std::map<VkQueue, VkDevice> m_QueueDevices;
    VkResult m_SubmitResult = VK_SUCCESS;
    // VK_SUCCESS以外なら、Driverへ問い合わせずに返す。
    VkResult m_FenceStatus = VK_SUCCESS;
};
VulkanFaults g_Faults;

template <typename Function>
Function GetDeviceFunction(VkDevice device, const char* pName)
{
    return reinterpret_cast<Function>(vkGetDeviceProcAddr(device, pName));
}
} // namespace

extern "C"
{
VKAPI_ATTR void VKAPI_CALL vkGetDeviceQueue(VkDevice device, std::uint32_t family, std::uint32_t index, VkQueue* pQueue)
{
    GetDeviceFunction<PFN_vkGetDeviceQueue>(device, "vkGetDeviceQueue")(device, family, index, pQueue);
    g_Faults.m_QueueDevices[*pQueue] = device;
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue queue, std::uint32_t count, const VkSubmitInfo* pInfos, VkFence fence)
{
    ++VulkanBackend::s_Submissions;
    return g_Faults.m_SubmitResult != VK_SUCCESS ? g_Faults.m_SubmitResult
        : GetDeviceFunction<PFN_vkQueueSubmit>(g_Faults.m_QueueDevices[queue], "vkQueueSubmit")(queue, count, pInfos, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice device, std::uint32_t count, const VkFence* pFences, VkBool32 waitAll,
    std::uint64_t timeout)
{
    ++VulkanBackend::s_Waits;
    return VulkanBackend::s_IsWaitTimingOut ? VK_TIMEOUT
        : GetDeviceFunction<PFN_vkWaitForFences>(device, "vkWaitForFences")(device, count, pFences, waitAll, timeout);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice device, VkFence fence)
{
    if (VulkanBackend::s_IsCompletionHidden)
    {
        return VK_NOT_READY;
    }
    return g_Faults.m_FenceStatus != VK_SUCCESS ? g_Faults.m_FenceStatus
        : GetDeviceFunction<PFN_vkGetFenceStatus>(device, "vkGetFenceStatus")(device, fence);
}
}

namespace
{
const std::filesystem::path BinaryDirectory = RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY;
const std::filesystem::path SourceDirectory = RAVEN_PHYSICS_SHADER_DIRECTORY;
int g_ValidationMessages = 0;
bool g_IsValidationAvailable = true;

Raven::Ref<Context> VulkanBackend::CreateContext()
{
    Raven::VulkanComputeContextSpecification specification;
    specification.m_IsCpuDeviceAllowed = true;
    specification.m_IsValidationEnabled = g_IsValidationAvailable;
    specification.m_ValidationCallback = [](std::string_view message)
    {
        ++g_ValidationMessages;
        std::fprintf(stderr, "validation: %.*s\n", static_cast<int>(message.size()), message.data());
    };
    Raven::VulkanComputeError error = Raven::VulkanComputeError::None;
    auto context = Context::Create(specification, &error);
    if (error == Raven::VulkanComputeError::ValidationUnavailable)
    {
        std::printf("Vulkan validation layer is not available; continuing without it\n");
        g_IsValidationAvailable = false;
        specification.m_IsValidationEnabled = false;
        context = Context::Create(specification, &error);
    }
    Check(context != nullptr && error == Raven::VulkanComputeError::None && context->IsValid(), "create a Vulkan context");
    return context;
}

Raven::RHIComputePipelineSpecification Load(Shader shader)
{
    const auto specification = Physics::LoadGPUPhysicsShaderBinary(BinaryDirectory, shader, Format::VulkanSpirv, SourceDirectory);
    Check(specification.has_value(), "load a compiled shader");
    return *specification;
}

Execution::GpuDevice VulkanBackend::MakeSphDevice(const Raven::Ref<Context>& context)
{
    return {context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt,
        Physics::LoadGPUSPHShaderBinaries(BinaryDirectory, Format::VulkanSpirv, SourceDirectory)};
}

Raven::RHIComputePipelineSpecification VulkanBackend::LoadTestShader(const char* pName)
{
    std::ifstream file(std::filesystem::path(RAVEN_PHYSICS_TEST_SHADER_DIRECTORY) / (std::string(pName) + ".spv"), std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    Raven::RHIComputePipelineSpecification specification;
    specification.VulkanSpirv.resize(bytes.size() / sizeof(std::uint32_t));
    std::memcpy(specification.VulkanSpirv.data(), bytes.data(), bytes.size());
    specification.Layout = {{0, Raven::RHIComputeBindingType::StorageBuffer, Raven::RHIComputeAccess::ReadWrite}};
    return specification;
}

std::vector<StandaloneContextTests::ContextFailure> VulkanBackend::GetFailures()
{
    const auto setSubmitResult = [](VkResult value)
    {
        return [value](bool isActive) { g_Faults.m_SubmitResult = isActive ? value : VK_SUCCESS; };
    };
    return {
        {"submission failure", setSubmitResult(VK_ERROR_OUT_OF_DEVICE_MEMORY)},
        {"device lost on submission", setSubmitResult(VK_ERROR_DEVICE_LOST)},
        {"device lost while polling", [](bool isActive) { g_Faults.m_FenceStatus = isActive ? VK_ERROR_DEVICE_LOST : VK_SUCCESS; }}};
}

void TestSelection()
{
    Raven::VulkanComputeError error = Raven::VulkanComputeError::None;
    const auto context = Context::Create({}, &error);
    // 既定では、CPUで動くDeviceを選ばない。GPUのある環境では成功する。
    Check(context != nullptr ? error == Raven::VulkanComputeError::None : error == Raven::VulkanComputeError::CpuDeviceOnly,
        "CPU devices need permission");
}

} // namespace

// 計測では、検証による遅れを含めない。
int RunBenchmark()
{
    g_IsValidationAvailable = false;
    const auto context = VulkanBackend::CreateContext();
    std::printf("device,Vulkan,%s\n", context->GetDeviceName().c_str());
    const auto device = VulkanBackend::MakeSphDevice(context);
    RunGPUBackendBenchmark({device.m_Encoder, nullptr, context->GetCapabilities(), Load, device},
        [&]() { Check(context->Submit(), "benchmark submit"); });
    return 0;
}

int main(int argumentCount, char** pArguments)
{
    // Shaderはカレントフォルダに依存しない。
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    if (IsBenchmarkRequested(argumentCount, pArguments))
    {
        return RunBenchmark();
    }
    TestSelection();
    for (int pass = 0; pass < 2; ++pass)
    {
        // 2回目は、作り直したContextでも同じ結果になることを確認する。
        const auto context = VulkanBackend::CreateContext();
        std::printf("Vulkan: %s, double precision %d\n", context->GetDeviceName().c_str(), context->GetCapabilities().SupportsShaderFloat64);
        const auto device = VulkanBackend::MakeSphDevice(context);
        Check(device.m_Encoder != nullptr && device.m_ShaderBinaries != nullptr, "Vulkan compute");
        RunGPUBackendComparison({device.m_Encoder, context->CreateCommandEncoder(), context->GetCapabilities(), Load, device});
    }
    StandaloneContextTests::Run<VulkanBackend>();
    Check(g_ValidationMessages == 0, "no validation messages");
    std::printf("PGB03 Vulkan tests passed (validation %s)\n", g_IsValidationAvailable ? "on" : "off");
    return 0;
}
