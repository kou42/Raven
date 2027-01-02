#include "VulkanComputeContext.h"

#include "VulkanCompute.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <utility>
#include <vector>

namespace Raven
{
namespace
{
constexpr const char* ValidationLayer = "VK_LAYER_KHRONOS_validation";

// InstanceとDeviceの所有者です。EncoderやResourceが残る間は、VulkanComputeDevice経由で保持されます。
struct NativeDevice
{
    VkInstance m_Instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_Messenger = VK_NULL_HANDLE;
    VkDevice m_Device = VK_NULL_HANDLE;
    std::function<void(std::string_view)> m_ValidationCallback;

    NativeDevice() = default;
    NativeDevice(const NativeDevice&) = delete;
    NativeDevice& operator=(const NativeDevice&) = delete;
    ~NativeDevice()
    {
        if (m_Device != VK_NULL_HANDLE)
        {
            vkDeviceWaitIdle(m_Device);
            vkDestroyDevice(m_Device, nullptr);
        }
        if (m_Messenger != VK_NULL_HANDLE)
        {
            const auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(m_Instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroy != nullptr)
            {
                destroy(m_Instance, m_Messenger, nullptr);
            }
        }
        if (m_Instance != VK_NULL_HANDLE)
        {
            vkDestroyInstance(m_Instance, nullptr);
        }
    }
};

// Vulkan Loaderの通知は、PCに入っている他の製品のレイヤーの重複や無効化なども含み、検証の結果ではありません。
// エラーは、Contextを作れない理由になるため除きません。
bool IsLoaderNotice(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT types,
    const VkDebugUtilsMessengerCallbackDataEXT* pData)
{
    return severity != VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT
        && types == VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
        && pData != nullptr && pData->pMessageIdName != nullptr
        && std::strcmp(pData->pMessageIdName, "Loader Message") == 0;
}

VKAPI_ATTR VkBool32 VKAPI_CALL OnValidationMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT types, const VkDebugUtilsMessengerCallbackDataEXT* pData, void* pUserData)
{
    if (IsLoaderNotice(severity, types, pData))
    {
        return VK_FALSE;
    }
    const auto& native = *static_cast<const NativeDevice*>(pUserData);
    const char* pMessage = pData != nullptr && pData->pMessage != nullptr ? pData->pMessage : "";
    if (native.m_ValidationCallback != nullptr)
    {
        native.m_ValidationCallback(pMessage);
    }
    else
    {
        std::fprintf(stderr, "[Vulkan Validation] %s\n", pMessage);
    }
    return VK_FALSE;
}

bool HasValidationLayer()
{
    std::uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS)
    {
        return false;
    }
    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS)
    {
        return false;
    }
    return std::any_of(layers.begin(), layers.end(), [](const auto& layer)
    {
        return std::strcmp(layer.layerName, ValidationLayer) == 0;
    });
}

VulkanComputeError CreateInstance(NativeDevice& native, bool isValidationEnabled)
{
    if (isValidationEnabled && HasValidationLayer() == false)
    {
        return VulkanComputeError::ValidationUnavailable;
    }
    VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.pEngineName = "Raven";
    application.apiVersion = VK_API_VERSION_1_0;
    VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    messenger.pfnUserCallback = OnValidationMessage;
    messenger.pUserData = &native;
    const char* pExtension = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &application;
    if (isValidationEnabled)
    {
        // 作成と破棄の間の検出も受け取ります。
        info.pNext = &messenger;
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &ValidationLayer;
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = &pExtension;
    }
    const VkResult result = vkCreateInstance(&info, nullptr, &native.m_Instance);
    if (result != VK_SUCCESS)
    {
        native.m_Instance = VK_NULL_HANDLE;
        return result == VK_ERROR_EXTENSION_NOT_PRESENT || result == VK_ERROR_LAYER_NOT_PRESENT
            ? VulkanComputeError::ValidationUnavailable : VulkanComputeError::InstanceUnavailable;
    }
    if (isValidationEnabled)
    {
        const auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(native.m_Instance, "vkCreateDebugUtilsMessengerEXT"));
        if (create == nullptr || create(native.m_Instance, &messenger, nullptr, &native.m_Messenger) != VK_SUCCESS)
        {
            native.m_Messenger = VK_NULL_HANDLE;
            return VulkanComputeError::ValidationUnavailable;
        }
    }
    return VulkanComputeError::None;
}

struct DeviceCandidate
{
    VkPhysicalDevice m_Device = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties m_Properties{};
    std::uint32_t m_QueueFamily = 0;
    bool m_HasGraphicsQueue = false;
};

// 単体GPU、内蔵GPU、その他、CPUの順に選びます。
int GetPriority(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return 0;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return 1;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return 3;
    default:
        return 2;
    }
}

VulkanComputeError SelectDevice(VkInstance instance, bool isCpuDeviceAllowed, DeviceCandidate& selected)
{
    std::uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || count == 0)
    {
        return VulkanComputeError::DeviceNotFound;
    }
    std::vector<VkPhysicalDevice> devices(count);
    if (vkEnumeratePhysicalDevices(instance, &count, devices.data()) != VK_SUCCESS)
    {
        return VulkanComputeError::DeviceNotFound;
    }
    devices.resize(count);
    for (const VkPhysicalDevice device : devices)
    {
        std::uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());
        const auto family = std::find_if(families.begin(), families.end(), [](const auto& entry)
        {
            return entry.queueCount > 0 && (entry.queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
        });
        if (family == families.end())
        {
            continue;
        }
        DeviceCandidate candidate;
        candidate.m_Device = device;
        vkGetPhysicalDeviceProperties(device, &candidate.m_Properties);
        candidate.m_QueueFamily = static_cast<std::uint32_t>(family - families.begin());
        candidate.m_HasGraphicsQueue = (family->queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        if (selected.m_Device == VK_NULL_HANDLE ||
            GetPriority(candidate.m_Properties.deviceType) < GetPriority(selected.m_Properties.deviceType))
        {
            selected = candidate;
        }
    }
    if (selected.m_Device == VK_NULL_HANDLE)
    {
        return VulkanComputeError::DeviceNotFound;
    }
    return selected.m_Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && isCpuDeviceAllowed == false
        ? VulkanComputeError::CpuDeviceOnly : VulkanComputeError::None;
}

Ref<VulkanComputeDevice> CreateDevice(const Ref<NativeDevice>& native, const DeviceCandidate& selected)
{
    constexpr float Priority = 1.0f;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = selected.m_QueueFamily;
    queue.queueCount = 1;
    queue.pQueuePriorities = &Priority;
    VkPhysicalDeviceFeatures available{};
    vkGetPhysicalDeviceFeatures(selected.m_Device, &available);
    VkPhysicalDeviceFeatures enabled{};
    enabled.shaderFloat64 = available.shaderFloat64;
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.pEnabledFeatures = &enabled;
    if (vkCreateDevice(selected.m_Device, &info, nullptr, &native->m_Device) != VK_SUCCESS)
    {
        native->m_Device = VK_NULL_HANDLE;
        return nullptr;
    }
    return CreateRef<VulkanComputeDevice>(VulkanComputeDevice{native, selected.m_Device, native->m_Device,
        selected.m_QueueFamily, selected.m_HasGraphicsQueue, enabled.shaderFloat64 == VK_TRUE});
}

// 1回の送信に使う命令リストとFenceです。完了後に再利用します。
struct Submission
{
    VkCommandPool m_Pool = VK_NULL_HANDLE;
    VkCommandBuffer m_Commands = VK_NULL_HANDLE;
    VkFence m_Fence = VK_NULL_HANDLE;
    Ref<RHIExplicitComputeFrame> m_Frame;
};

class StandaloneContext final : public VulkanComputeContext, public VulkanComputeHost, public RHIComputeProgress,
    public std::enable_shared_from_this<StandaloneContext>
{
public:
    StandaloneContext(Ref<VulkanComputeDevice> device, std::string name)
        : m_Device(std::move(device)), m_Name(std::move(name))
    {
        vkGetDeviceQueue(m_Device->m_Device, m_Device->m_QueueFamily, 0, &m_Queue);
    }

    ~StandaloneContext() override
    {
        SubmitOpen();
        while (m_InFlight.empty() == false && CollectOldest(true))
        {
        }
        // Encoderは、ここから先の命令を受け付けません。
        m_Lifetime.reset();
        if (m_Abandoned.empty() == false)
        {
            // 完了を確認できなかった命令が、まだ参照しているResourceを先に解放しないようにします。
            vkDeviceWaitIdle(m_Device->m_Device);
        }
        for (auto* pList : {&m_Free, &m_Abandoned})
        {
            for (const auto& submission : *pList)
            {
                Destroy(submission);
            }
        }
    }

    bool IsValid() const override { return m_Lifetime != nullptr; }
    const std::string& GetDeviceName() const override { return m_Name; }

    RHIComputeCapabilities GetCapabilities() const override
    {
        if (IsValid() == false)
        {
            return {};
        }
        auto capabilities = QueryVulkanComputeCapabilities(m_Device);
        // 描画を持たないため、計算の結果を使う間接描画はできません。
        capabilities.SupportsIndirectDraw = false;
        return capabilities;
    }

    Ref<RHIComputeCommandEncoder> CreateCommandEncoder() override
    {
        return CreateVulkanComputeCommandEncoder(*this);
    }

    bool Submit() override
    {
        if (IsValid() == false || m_MeasurementDepth != 0)
        {
            return false;
        }
        return SubmitOpen();
    }

    // VulkanComputeHost
    RHIContextIdentity GetIdentity() const override { return {m_Lifetime, m_Lifetime}; }
    const Ref<VulkanComputeDevice>& GetComputeDevice() const override { return m_Device; }
    bool CanPrepareComputeResources() const override { return IsValid(); }
    bool QueueComputeWork(const Ref<RHIComputeFrameWork>&) override { return false; }
    bool RecordsComputeImmediately() const override { return true; }
    bool CanDrawComputeIndirect(const RHIComputeFrameWork*) const override { return false; }
    VkCommandBuffer GetActiveCommandBuffer() const override { return VK_NULL_HANDLE; }
    VkCommandBuffer GetComputeCommandBuffer() const override { return m_Open.m_Commands; }

    RHIExplicitComputeFrame* GetImmediateComputeFrame() override
    {
        if (IsValid() && m_Open.m_Frame == nullptr)
        {
            BeginRecording();
        }
        return m_Open.m_Frame.get();
    }

    void OnComputeDispatched() override
    {
        ++m_PendingDispatches;
        SubmitWhenFull();
    }

    void BeginComputeMeasurement() override { ++m_MeasurementDepth; }

    void EndComputeMeasurement() override
    {
        --m_MeasurementDepth;
        SubmitWhenFull();
    }

    // RHIComputeProgress
    void Advance() override
    {
        if (m_MeasurementDepth == 0)
        {
            SubmitOpen();
        }
        while (m_InFlight.empty() == false && CollectOldest(false))
        {
        }
    }

private:
    void SubmitWhenFull()
    {
        if (m_MeasurementDepth == 0 && m_PendingDispatches >= MaximumPendingDispatches)
        {
            SubmitOpen();
        }
    }

    bool CreateSubmission(Submission& submission) const
    {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.queueFamilyIndex = m_Device->m_QueueFamily;
        if (vkCreateCommandPool(m_Device->m_Device, &pool, nullptr, &submission.m_Pool) != VK_SUCCESS)
        {
            return false;
        }
        VkCommandBufferAllocateInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        commands.commandPool = submission.m_Pool;
        commands.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        commands.commandBufferCount = 1;
        const VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkAllocateCommandBuffers(m_Device->m_Device, &commands, &submission.m_Commands) != VK_SUCCESS ||
            vkCreateFence(m_Device->m_Device, &fence, nullptr, &submission.m_Fence) != VK_SUCCESS)
        {
            Destroy(submission);
            return false;
        }
        return true;
    }

    void Destroy(const Submission& submission) const
    {
        vkDestroyFence(m_Device->m_Device, submission.m_Fence, nullptr);
        vkDestroyCommandPool(m_Device->m_Device, submission.m_Pool, nullptr);
    }

    void BeginRecording()
    {
        while (m_InFlight.empty() == false && CollectOldest(false))
        {
        }
        if (m_InFlight.size() >= MaximumSubmissionsInFlight)
        {
            CollectOldest(true);
        }
        if (IsValid() == false)
        {
            return;
        }
        Submission submission;
        if (m_Free.empty() == false)
        {
            submission = std::move(m_Free.back());
            m_Free.pop_back();
        }
        else if (CreateSubmission(submission) == false)
        {
            Fail();
            return;
        }
        VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(submission.m_Commands, &info) != VK_SUCCESS)
        {
            m_Free.push_back(std::move(submission));
            Fail();
            return;
        }
        submission.m_Frame = CreateRef<RHIExplicitComputeFrame>(nullptr, weak_from_this());
        m_Open = std::move(submission);
    }

    bool SubmitOpen()
    {
        if (m_Open.m_Frame == nullptr)
        {
            return IsValid();
        }
        m_PendingDispatches = 0;
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        info.commandBufferCount = 1;
        info.pCommandBuffers = &m_Open.m_Commands;
        if (vkEndCommandBuffer(m_Open.m_Commands) != VK_SUCCESS ||
            vkQueueSubmit(m_Queue, 1, &info, m_Open.m_Fence) != VK_SUCCESS)
        {
            Fail();
            return false;
        }
        m_InFlight.push_back(std::exchange(m_Open, {}));
        return true;
    }

    // 最も古い送信が完了していれば回収します。まだなら、shouldWaitのときだけ待ちます。回収した場合だけtrueです。
    bool CollectOldest(bool shouldWait)
    {
        const VkFence fence = m_InFlight.front().m_Fence;
        const VkResult result = shouldWait
            ? vkWaitForFences(m_Device->m_Device, 1, &fence, VK_TRUE, static_cast<std::uint64_t>(WaitTimeout.count()))
            : vkGetFenceStatus(m_Device->m_Device, fence);
        if (result == VK_NOT_READY)
        {
            return false;
        }
        if (result != VK_SUCCESS)
        {
            Fail();
            return false;
        }
        Submission submission = std::move(m_InFlight.front());
        m_InFlight.pop_front();
        std::exchange(submission.m_Frame, nullptr)->Complete(true);
        if (vkResetFences(m_Device->m_Device, 1, &submission.m_Fence) != VK_SUCCESS ||
            vkResetCommandPool(m_Device->m_Device, submission.m_Pool, 0) != VK_SUCCESS)
        {
            Destroy(submission);
            Fail();
            return false;
        }
        m_Free.push_back(std::move(submission));
        return true;
    }

    // 以後の作成と命令を止め、未完了の結果を失敗にします。GPUが使う可能性のあるResourceは、破棄まで保持します。
    void Fail()
    {
        m_Lifetime.reset();
        m_PendingDispatches = 0;
        if (m_Open.m_Frame != nullptr)
        {
            m_Abandoned.push_back(std::exchange(m_Open, {}));
        }
        while (m_InFlight.empty() == false)
        {
            m_Abandoned.push_back(std::move(m_InFlight.front()));
            m_InFlight.pop_front();
        }
        for (const auto& submission : m_Abandoned)
        {
            submission.m_Frame->Complete(false);
        }
    }

    Ref<VulkanComputeDevice> m_Device;
    std::string m_Name;
    VkQueue m_Queue = VK_NULL_HANDLE;
    RHILifetimeToken m_Lifetime = CreateRHILifetimeToken();
    Submission m_Open;
    std::deque<Submission> m_InFlight;
    std::vector<Submission> m_Free;
    std::vector<Submission> m_Abandoned;
    std::uint32_t m_PendingDispatches = 0;
    std::uint32_t m_MeasurementDepth = 0;
};
} // namespace

Ref<VulkanComputeContext> VulkanComputeContext::Create(const VulkanComputeContextSpecification& specification,
    VulkanComputeError* pError)
{
    VulkanComputeError error = VulkanComputeError::None;
    const auto fail = [&]() -> Ref<VulkanComputeContext>
    {
        if (pError != nullptr)
        {
            *pError = error;
        }
        return nullptr;
    };
    auto native = CreateRef<NativeDevice>();
    native->m_ValidationCallback = specification.m_ValidationCallback;
    error = CreateInstance(*native, specification.m_IsValidationEnabled);
    if (error != VulkanComputeError::None)
    {
        return fail();
    }
    DeviceCandidate selected;
    error = SelectDevice(native->m_Instance, specification.m_IsCpuDeviceAllowed, selected);
    if (error != VulkanComputeError::None)
    {
        return fail();
    }
    auto device = CreateDevice(native, selected);
    if (device == nullptr)
    {
        error = VulkanComputeError::DeviceUnavailable;
        return fail();
    }
    if (pError != nullptr)
    {
        *pError = error;
    }
    return CreateRef<StandaloneContext>(std::move(device), selected.m_Properties.deviceName);
}

} // namespace Raven
