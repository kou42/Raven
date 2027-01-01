// PGB03 / PGB04: Raven::PhysicsGPUVulkanだけで、ウィンドウを使わずにGPU計算を実行する。
// CPUで動くDevice（Mesa llvmpipe等）でも実行できる。GPU実機の確認の代わりにはならない。
#include "GPUBackendComparison.h"

#include "Raven/Platform/Vulkan/VulkanComputeContext.h"

#include <vulkan/vulkan.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Physics = Raven::ph;
using Shader = Physics::GPUPhysicsShader;
using Format = Physics::GPUPhysicsShaderFormat;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;
using Context = Raven::VulkanComputeContext;
using Status = Raven::RHIComputeReadbackStatus;

// 送信と待機の関数を、このテストの実体で置き換える。通常はDriverの関数をそのまま呼び、必要なときだけ失敗を返す。
namespace
{
struct VulkanFaults
{
    std::map<VkQueue, VkDevice> m_QueueDevices;
    int m_Submissions = 0;
    int m_Waits = 0;
    VkResult m_SubmitResult = VK_SUCCESS;
    VkResult m_WaitResult = VK_SUCCESS;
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
    ++g_Faults.m_Submissions;
    return g_Faults.m_SubmitResult != VK_SUCCESS ? g_Faults.m_SubmitResult
        : GetDeviceFunction<PFN_vkQueueSubmit>(g_Faults.m_QueueDevices[queue], "vkQueueSubmit")(queue, count, pInfos, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkWaitForFences(VkDevice device, std::uint32_t count, const VkFence* pFences, VkBool32 waitAll,
    std::uint64_t timeout)
{
    ++g_Faults.m_Waits;
    return g_Faults.m_WaitResult != VK_SUCCESS ? g_Faults.m_WaitResult
        : GetDeviceFunction<PFN_vkWaitForFences>(device, "vkWaitForFences")(device, count, pFences, waitAll, timeout);
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetFenceStatus(VkDevice device, VkFence fence)
{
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

Raven::Ref<Context> CreateContext()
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

Execution::GpuDevice MakeSphDevice(const Raven::Ref<Context>& context)
{
    return {context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt,
        Physics::LoadGPUSPHShaderBinaries(BinaryDirectory, Format::VulkanSpirv, SourceDirectory)};
}

std::vector<Physics::FluidParticle> MakeParticles()
{
    std::vector<Physics::FluidParticle> particles(8);
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Position = {0.05f * static_cast<float>(index), 0.5f, 0.0f};
        particles[index].Mass = 0.1f;
    }
    return particles;
}

Physics::SPHSettings MakeSettings()
{
    Physics::SPHSettings settings;
    settings.BoundaryEnabled = true;
    return settings;
}

constexpr float Step = 0.002f;
// 固定刻みの1回は、5段階のDispatchになる。
constexpr int DispatchesPerStep = 5;

std::string ReadFile(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void TestSelection()
{
    Raven::VulkanComputeError error = Raven::VulkanComputeError::None;
    const auto context = Context::Create({}, &error);
    // 既定では、CPUで動くDeviceを選ばない。GPUのある環境では成功する。
    Check(context != nullptr ? error == Raven::VulkanComputeError::None : error == Raven::VulkanComputeError::CpuDeviceOnly,
        "CPU devices need permission");
}

Status Wait(Raven::RHIComputeReadback& readback, std::vector<std::byte>& bytes)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    auto status = readback.Poll(bytes);
    while (status == Status::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = readback.Poll(bytes);
    }
    return status;
}

void TestSubmission()
{
    const auto context = CreateContext();
    const auto device = MakeSphDevice(context);
    const auto& encoder = device.m_Encoder;
    Check(encoder->RecordsImmediately() && encoder->CanPrepareResources(), "records immediately");
    Check(encoder->QueueFrame([](Raven::RHIComputeCommandEncoder&) { return true; }) == false, "no frame queue");
    Check(context->GetCapabilities().SupportsIndirectDraw == false, "no drawing");

    // 64 Dispatchごとに送る。残りは、結果を確認するまで送らない。
    Execution execution;
    Check(execution.Initialize(MakeParticles(), MakeSettings(), Step, Mode::GPU, &device), "submission setup");
    g_Faults.m_Submissions = 0;
    constexpr int Steps = 40;
    Check(execution.AdvanceResident(Steps), "resident steps");
    Check(g_Faults.m_Submissions == Steps * DispatchesPerStep / static_cast<int>(Context::MaximumPendingDispatches), "automatic submissions");
    const int automatic = g_Faults.m_Submissions;
    // 記録の途中でも、別の計算を準備できる。
    Execution other;
    Check(other.Initialize(MakeParticles(), MakeSettings(), Step, Mode::GPU, &device) && other.AdvanceResident(1), "prepare while recording");
    Check(g_Faults.m_Submissions == automatic, "preparing does not submit");
    Check(execution.Checkpoint(std::chrono::seconds(20)) && other.Checkpoint(std::chrono::seconds(20)), "checkpoint");
    Check(g_Faults.m_Submissions > automatic, "polling submits");
    Execution cpu;
    Check(cpu.Initialize(MakeParticles(), MakeSettings(), Step) && cpu.Advance(Steps), "submission reference");
    for (std::size_t index = 0; index < cpu.GetConfirmedParticles().size(); ++index)
    {
        Check(std::abs(execution.GetConfirmedParticles()[index].Position.y - cpu.GetConfirmedParticles()[index].Position.y) < 1.0e-5f,
            "results across submissions");
    }

    // 何もなければ送らない。明示すれば、上限に達していなくても送る。
    g_Faults.m_Submissions = 0;
    Check(context->Submit() && g_Faults.m_Submissions == 0, "nothing to submit");
    Check(execution.AdvanceResident(1) && context->Submit() && g_Faults.m_Submissions == 1, "explicit submission");

    // 計測の間は送らない。終わった時点で、上限を超えていれば送る。
    g_Faults.m_Submissions = 0;
    Raven::Ref<Raven::RHIComputeTimestamp> timestamp;
    Raven::Ref<Raven::RHIComputeCompletion> completion;
    Check(encoder->MeasureGpuWork([&](Raven::RHIComputeCommandEncoder& commands)
    {
        const bool isRecorded = execution.AdvanceResident(20);
        completion = commands.TrackCompletion();
        return isRecorded && context->Submit() == false && completion->Poll() == Status::Pending && g_Faults.m_Submissions == 0;
    }, timestamp), "no submission while measuring");
    Check(g_Faults.m_Submissions == 1, "submission after measuring");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (completion->Poll() == Status::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(completion->Poll() == Status::Ready, "completion");
    if (timestamp != nullptr)
    {
        double nanoseconds = -1.0;
        Check(timestamp->Poll(nanoseconds) == Status::Ready && nanoseconds >= 0.0, "timestamp");
    }

    // 完了を確認できない送信が8件たまると、次を記録する前に最も古いものを待つ。
    Check(execution.Checkpoint(std::chrono::seconds(20)), "drain");
    g_Faults.m_FenceStatus = VK_NOT_READY;
    g_Faults.m_Waits = 0;
    for (std::size_t index = 0; index < Context::MaximumSubmissionsInFlight; ++index)
    {
        Check(execution.AdvanceResident(1) && context->Submit(), "fill the submissions");
    }
    Check(g_Faults.m_Waits == 0, "no wait below the limit");
    Check(execution.AdvanceResident(1) && g_Faults.m_Waits == 1, "wait for the oldest submission");
    g_Faults.m_FenceStatus = VK_SUCCESS;
    Check(execution.Checkpoint(std::chrono::seconds(20)), "continue after waiting");
}

void TestIndirect()
{
    const auto context = CreateContext();
    const auto encoder = context->CreateCommandEncoder();
    const auto create = [&](const char* pName)
    {
        const std::string bytes = ReadFile(std::filesystem::path(RAVEN_PHYSICS_TEST_SHADER_DIRECTORY) / pName);
        Raven::RHIComputePipelineSpecification specification;
        specification.VulkanSpirv.resize(bytes.size() / sizeof(std::uint32_t));
        std::memcpy(specification.VulkanSpirv.data(), bytes.data(), bytes.size());
        specification.Layout = {{0, Raven::RHIComputeBindingType::StorageBuffer, Raven::RHIComputeAccess::ReadWrite}};
        return encoder->CreatePipeline(specification);
    };
    const auto writer = create("PGB03IndirectWrite.spv");
    const auto counter = create("PGB03IndirectCount.spv");
    auto arguments = encoder->CreateIndirectBuffer(Raven::RHIIndirectCommand::Dispatch);
    const std::uint32_t zero = 0;
    const auto count = encoder->CreateStorageBuffer(sizeof(zero), &zero);
    const std::array<Raven::RHIComputeBinding, 1> countBinding{{{0, count}}};
    Check(encoder->Dispatch(writer, std::array<Raven::RHIComputeBinding, 1>{{{0, arguments}}}, {1, 1, 1}), "write the arguments");
    Check(encoder->DispatchIndirect(counter, countBinding, arguments) == false, "unprepared arguments");
    Check(encoder->PrepareIndirect(arguments), "prepare the arguments");
    // 準備した後に送信が入っても、そのまま使える。
    Check(context->Submit() && encoder->DispatchIndirect(counter, countBinding, arguments), "indirect dispatch");
    arguments.reset();
    std::vector<std::byte> bytes;
    const auto readback = encoder->RequestBufferReadback(count, 0, sizeof(zero));
    std::uint32_t result = 0;
    Check(readback != nullptr && Wait(*readback, bytes) == Status::Ready && bytes.size() == sizeof(result), "indirect readback");
    std::memcpy(&result, bytes.data(), sizeof(result));
    Check(result == 6, "indirect group count");
}

void CheckContextFailure(const Raven::Ref<Context>& context, Execution::GpuDevice& device, const char* pLabel)
{
    Check(context->IsValid() == false && context->Submit() == false && context->CreateCommandEncoder() == nullptr &&
        context->GetCapabilities().Supported == false, pLabel);
    Check(device.m_Encoder->CanPrepareResources() == false && device.m_Encoder->CreateStorageBuffer(4, nullptr) == nullptr &&
        device.m_Encoder->TrackCompletion() == nullptr, pLabel);
}

void TestFailures()
{
    Execution reference;
    constexpr std::uint32_t Count = 3;
    Check(reference.Initialize(MakeParticles(), MakeSettings(), Step) && reference.Advance(Count), "failure reference");
    struct Case
    {
        VkResult VulkanFaults::* m_pResult;
        VkResult m_Value;
        const char* m_pLabel;
    };
    // 送信の失敗、Deviceの喪失。どちらも読み戻しの失敗として届き、AutoはCPUで計算し直す。
    for (const Case& entry : {Case{&VulkanFaults::m_SubmitResult, VK_ERROR_OUT_OF_DEVICE_MEMORY, "submission failure"},
        Case{&VulkanFaults::m_SubmitResult, VK_ERROR_DEVICE_LOST, "device lost on submission"},
        Case{&VulkanFaults::m_FenceStatus, VK_ERROR_DEVICE_LOST, "device lost while polling"}})
    {
        const auto context = CreateContext();
        auto device = MakeSphDevice(context);
        Execution automatic;
        Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device) &&
            automatic.GetBackend() == Execution::Backend::GPU, entry.m_pLabel);
        g_Faults.*entry.m_pResult = entry.m_Value;
        Check(automatic.Advance(Count), entry.m_pLabel);
        g_Faults.*entry.m_pResult = VK_SUCCESS;
        Check(automatic.GetBackend() == Execution::Backend::CPU &&
            automatic.GetSelectionReason() == Execution::Reason::ReadbackFailed && automatic.GetCompletedSteps() == Count, entry.m_pLabel);
        Check(automatic.GetConfirmedParticles()[0].Position.y == reference.GetConfirmedParticles()[0].Position.y, entry.m_pLabel);
        CheckContextFailure(context, device, entry.m_pLabel);
        // 失敗したContextは戻らないが、作り直せば続けられる。
        const auto next = CreateContext();
        const auto nextDevice = MakeSphDevice(next);
        Check(automatic.SwitchMode(Mode::GPU, &nextDevice) && automatic.Advance(1), entry.m_pLabel);
    }

    // 8件たまった後の待機が時間切れになった場合は、次のDispatchが失敗する。
    const auto context = CreateContext();
    auto device = MakeSphDevice(context);
    Execution automatic;
    Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device), "timeout setup");
    g_Faults.m_FenceStatus = VK_NOT_READY;
    const auto pending = device.m_Encoder->TrackCompletion();
    for (std::size_t index = 0; index < Context::MaximumSubmissionsInFlight; ++index)
    {
        Check(automatic.AdvanceResident(1) && context->Submit(), "timeout submissions");
    }
    Check(pending->Poll() == Status::Pending, "pending before the timeout");
    g_Faults.m_WaitResult = VK_TIMEOUT;
    Check(automatic.AdvanceResident(1), "recover from the timeout");
    g_Faults.m_WaitResult = VK_SUCCESS;
    g_Faults.m_FenceStatus = VK_SUCCESS;
    Check(automatic.GetBackend() == Execution::Backend::CPU &&
        automatic.GetSelectionReason() == Execution::Reason::DispatchFailed, "timeout reason");
    Check(pending->Poll() == Status::Failed, "pending results fail");
    CheckContextFailure(context, device, "timeout");

    // 段階の欠けたShaderは、準備の時点で失敗する。
    const auto working = CreateContext();
    auto incomplete = MakeSphDevice(working);
    incomplete.m_ShaderBinaries = Raven::CreateRef<Physics::GPUSPHShaderBinaries>();
    Check(automatic.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &incomplete) &&
        automatic.GetSelectionReason() == Execution::Reason::PrepareFailed, "missing stages");
}

void TestLifetime()
{
    auto context = CreateContext();
    auto other = CreateContext();
    auto device = MakeSphDevice(context);
    const auto& encoder = device.m_Encoder;
    const float value = 42.0f;
    auto buffer = encoder->CreateStorageBuffer(sizeof(value), &value);
    Check(other->CreateCommandEncoder()->RequestBufferReadback(buffer, 0, sizeof(value)) == nullptr, "resource of another context");
    other.reset();

    // 送っていない読み戻しも、Contextの破棄で送られて完了する。
    const auto readback = encoder->RequestBufferReadback(buffer, 0, sizeof(value));
    Execution execution;
    Check(execution.Initialize(MakeParticles(), MakeSettings(), Step, Mode::Auto, &device) && execution.AdvanceResident(2), "pending work");
    context.reset();
    std::vector<std::byte> bytes;
    Check(readback->Poll(bytes) == Status::Ready && bytes.size() == sizeof(value), "readback outlives the context");
    Check(encoder->RecordsImmediately() && encoder->CanPrepareResources() == false && encoder->TrackCompletion() == nullptr &&
        encoder->Barrier(Raven::RHIComputeConsumer::Storage) == false, "encoder outlives the context");
    Check(execution.Checkpoint() && execution.GetBackend() == Execution::Backend::CPU && execution.GetCompletedSteps() == 2,
        "execution outlives the context");
}
} // namespace

int main()
{
    // Shaderはカレントフォルダに依存しない。
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    TestSelection();
    for (int pass = 0; pass < 2; ++pass)
    {
        // 2回目は、作り直したContextでも同じ結果になることを確認する。
        const auto context = CreateContext();
        std::printf("Vulkan: %s, double precision %d\n", context->GetDeviceName().c_str(), context->GetCapabilities().SupportsShaderFloat64);
        const auto device = MakeSphDevice(context);
        Check(device.m_Encoder != nullptr && device.m_ShaderBinaries != nullptr, "Vulkan compute");
        RunGPUBackendComparison({device.m_Encoder, context->CreateCommandEncoder(), context->GetCapabilities(), Load, device});
    }
    TestSubmission();
    TestIndirect();
    TestFailures();
    TestLifetime();
    Check(g_ValidationMessages == 0, "no validation messages");
    std::printf("PGB03 Vulkan tests passed (validation %s)\n", g_IsValidationAvailable ? "on" : "off");
    return 0;
}
