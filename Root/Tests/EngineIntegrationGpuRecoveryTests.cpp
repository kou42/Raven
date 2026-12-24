#include "Raven/Core/Window.h"
#include "Raven/Platform/DirectX12/DX12SceneRHIDevice.h"
#include "Raven/Platform/Vulkan/VulkanSceneRHIDevice.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "Raven/Renderer/Compute/GPUFourierTransform.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <thread>
#include <string>
#include <vector>

bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName,
    const std::string& binaryName, Raven::RHIComputePipelineSpecification& shader);

namespace
{
namespace R = Raven;

bool ValidateDC(const R::Ref<R::RHIComputeReadback>& readback)
{
    if (readback == nullptr)
    {
        return false;
    }
    std::vector<std::byte> bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    auto status = readback->Poll(bytes);
    while (status == R::RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = readback->Poll(bytes);
    }
    if (status != R::RHIComputeReadbackStatus::Ready || bytes.size() != 32 * sizeof(float))
    {
        return false;
    }
    std::vector<float> output(32);
    std::memcpy(output.data(), bytes.data(), bytes.size());
    for (std::size_t index = 0; index < output.size(); ++index)
    {
        if (std::isfinite(output[index]) == false || std::abs(output[index] - (index == 0 ? 16.f : 0.f)) > 1e-5f)
        {
            return false;
        }
    }
    return true;
}

bool RunImmediateRecovery()
{
    if (glfwInit() != GLFW_TRUE)
    {
        return false;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* pWindow = glfwCreateWindow(64, 64, "EI804 OpenGL recovery", nullptr, nullptr);
    if (pWindow == nullptr)
    {
        glfwTerminate();
        return false;
    }
    glfwMakeContextCurrent(pWindow);
    const bool initialized = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0;
    const bool passed = initialized && [&] {
        R::RHIComputePipelineSpecification shader;
        if (LoadComputeTestShader(R::RHIBackend::OpenGL, "FourierFft", "FourierFft", shader) == false)
        {
            return false;
        }
        R::OpenGLRHIDevice device;
        const auto caps = device.QueryComputeCapabilities();
        const auto encoder = device.CreateComputeCommandEncoder();
        if (encoder == nullptr || shader.OpenGLSource.empty())
        {
            return false;
        }
        const auto resources = R::CreateRef<R::GPUComputeResources>(encoder, caps);
        std::vector<float> values(32, 0);
        for (std::size_t i = 0; i < values.size(); i += 2)
        {
            values[i] = 1;
        }
        for (int iteration = 0; iteration < 2; ++iteration)
        {
            const auto data = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
            R::GPUFourierTransform fft;
            if (data == nullptr || fft.Prepare(resources, caps, shader, 16, 1, false) == false ||
                fft.Record(*encoder, data) == false)
            {
                return false;
            }
            if (iteration == 0 && fft.Record(*encoder, nullptr))
            {
                return false;
            }
            // 即時発行済みの命令を取り消せないOpenGLでは、正常dispatchのfenceとreadbackの完了を確認する。
            if (encoder->Barrier(R::RHIComputeConsumer::BufferReadback) == false ||
                ValidateDC(encoder->RequestBufferReadback(data, 0, values.size() * sizeof(float))) == false)
            {
                return false;
            }
        }
        std::cout << "EI804 opengl invalid record rejected, immediate submitted work Ready, new buffer Ready FFT DC=16\n";
        return true;
    }();
    glfwDestroyWindow(pWindow);
    glfwTerminate();
    return passed;
}
template<class TContext, class TDevice>
bool RunFailureAndRecovery(R::RHIBackend backend, const char* pName)
{
    R::RHIComputePipelineSpecification shader;
    if (LoadComputeTestShader(backend, "FourierFft", "FourierFft", shader) == false)
    {
        return false;
    }
    const auto window = R::Window::Create(R::WindowSpecification(pName, 320, 240, backend));
    if (window == nullptr)
    {
        return false;
    }
    const std::vector<float> values = [] {
        std::vector<float> result(32, 0.f);
        for (std::size_t i = 0; i < result.size(); i += 2)
        {
            result[i] = 1.f;
        }
        return result;
    }();
    R::Ref<R::RHIComputeCompletion> failedCompletion;
    R::Ref<R::RHIComputeReadback> failedReadback;
    {
        TContext context;
        TDevice device(context);
        if (context.Init(*window) == false)
        {
            return false;
        }
        const auto encoder = device.CreateComputeCommandEncoder();
        if (encoder == nullptr)
        {
            return false;
        }
        const auto caps = device.QueryComputeCapabilities();
        const auto resources = R::CreateRef<R::GPUComputeResources>(encoder, caps);
        auto data = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
        auto forward = R::CreateRef<R::GPUFourierTransform>();
        if (data == nullptr || forward->Prepare(resources, caps, shader, 16, 1, false) == false)
        {
            return false;
        }
        bool wasValidDispatchRecorded = false;
        bool wasInvalidRecordRejected = false;
        if (encoder->QueueFrame([&](auto& commands)
            {
                wasValidDispatchRecorded = forward->Record(commands, data);
                if (wasValidDispatchRecorded == false || commands.Barrier(R::RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                failedReadback = commands.RequestBufferReadback(data, 0, values.size() * sizeof(float));
                failedCompletion = commands.TrackCompletion();
                // 直前の有効dispatchとreadbackが実際に記録された後に、無効な資源でRecordを拒否する。
                wasInvalidRecordRejected = forward->Record(commands, nullptr) == false;
                return false;
            }) == false)
        {
            return false;
        }
        const auto result = context.BeginFrame();
        if (result != R::RHIFrameResult::FatalError || wasValidDispatchRecorded == false ||
            wasInvalidRecordRejected == false || failedCompletion == nullptr || failedReadback == nullptr ||
            encoder->GetStatistics().Dispatches == 0)
        {
            return false;
        }
        // 未提出commandを同じContextで再利用してはいけない。
        if (encoder->QueueFrame([](auto&) { return true; }) || context.BeginFrame() != R::RHIFrameResult::FatalError)
        {
            return false;
        }
        forward.reset();
        data.reset();
        context.Shutdown();
    }
    std::vector<std::byte> failedBytes;
    if (failedCompletion->Poll() != R::RHIComputeReadbackStatus::Failed ||
        failedReadback->Poll(failedBytes) != R::RHIComputeReadbackStatus::Failed || failedBytes.empty() == false)
    {
        return false;
    }
    failedCompletion.reset();
    failedReadback.reset();
    // FatalError後は新規Contextと新規資源で正常なコマンドを再提出する。
    {
        TContext context;
        TDevice device(context);
        if (context.Init(*window) == false)
        {
            return false;
        }
        const auto encoder = device.CreateComputeCommandEncoder();
        if (encoder == nullptr)
        {
            return false;
        }
        const auto caps = device.QueryComputeCapabilities();
        const auto resources = R::CreateRef<R::GPUComputeResources>(encoder, caps);
        const auto data = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
        const auto forward = R::CreateRef<R::GPUFourierTransform>();
        if (data == nullptr || forward->Prepare(resources, caps, shader, 16, 1, false) == false)
        {
            return false;
        }
        R::Ref<R::RHIComputeReadback> readback;
        R::Ref<R::RHIComputeCompletion> completion;
        if (encoder->QueueFrame([&](auto& commands)
            {
                if (forward->Record(commands, data) == false ||
                    commands.Barrier(R::RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                readback = commands.RequestBufferReadback(data, 0, values.size() * sizeof(float));
                completion = commands.TrackCompletion();
                return readback != nullptr && completion != nullptr;
            }) == false || context.BeginFrame() != R::RHIFrameResult::Success ||
            context.EndFrame() != R::RHIFrameResult::Success ||
            context.Present() == R::RHIFrameResult::FatalError || context.Resize(320, 240) == false)
        {
            return false;
        }
        if (ValidateDC(readback) == false || completion->Poll() != R::RHIComputeReadbackStatus::Ready)
        {
            return false;
        }
    }
    std::cout << "EI804 " << pName << " submitted=0 completion=Failed readback=Failed recovered=Ready FFT DC=16\n";
    return true;
}
}

bool RunGpuRecoveryCompletionTests()
{
    const bool opengl = RunImmediateRecovery();
    const bool vulkan = RunFailureAndRecovery<R::VulkanSceneContext, R::VulkanSceneRHIDevice>(R::RHIBackend::Vulkan, "vulkan");
    const bool dx12 = RunFailureAndRecovery<R::DX12SceneContext, R::DX12SceneRHIDevice>(R::RHIBackend::DirectX12, "dx12");
    const int failures = static_cast<int>(opengl == false) + static_cast<int>(vulkan == false) +
        static_cast<int>(dx12 == false);
    std::cout << "EI804 recovery failures=" << failures << '\n';
    return opengl && vulkan && dx12;
}
