#include "VulkanCompute.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <algorithm>
#include <cstring>
#include <optional>

namespace Raven
{
namespace
{

struct ComputeOwner {};

struct Buffer
{
    Ref<VulkanComputeDevice> Owner;
    VkBuffer Handle = VK_NULL_HANDLE;
    VkDeviceMemory Memory = VK_NULL_HANDLE;
    ~Buffer()
    {
        const auto device = Owner->m_Device;
        vkDestroyBuffer(device, Handle, nullptr);
        vkFreeMemory(device, Memory, nullptr);
    }
};

struct Resource final : RHIComputeResource
{
    Ref<VulkanComputeDevice> Instance;
    Ref<ComputeOwner> Owner;
    RHIComputeBindingType Type = RHIComputeBindingType::StorageBuffer;
    Ref<Buffer> Storage;
    std::size_t Size = 0;
    std::optional<RHIIndirectCommand> m_IndirectType;
    std::weak_ptr<RHIExplicitComputeFrame> m_PreparedFrame;
    bool m_WasPreparedIndirect = false;
    VkImage Image = VK_NULL_HANDLE;
    VkImageView View = VK_NULL_HANDLE;
    VkDeviceMemory Memory = VK_NULL_HANDLE;
    VkImageLayout Layout = VK_IMAGE_LAYOUT_UNDEFINED;

    ~Resource() override
    {
        const auto device = Instance->m_Device;
        vkDestroyImageView(device, View, nullptr);
        vkDestroyImage(device, Image, nullptr);
        vkFreeMemory(device, Memory, nullptr);
    }
};

struct Pipeline final : RHIComputePipeline
{
    Ref<VulkanComputeDevice> Instance;
    Ref<ComputeOwner> Owner;
    VkPipeline Handle = VK_NULL_HANDLE;
    VkPipelineLayout Layout = VK_NULL_HANDLE;
    VkDescriptorSetLayout SetLayout = VK_NULL_HANDLE;
    std::vector<RHIComputeBindingLayout> Bindings;

    ~Pipeline() override
    {
        const auto device = Instance->m_Device;
        vkDestroyPipeline(device, Handle, nullptr);
        vkDestroyPipelineLayout(device, Layout, nullptr);
        vkDestroyDescriptorSetLayout(device, SetLayout, nullptr);
    }
};

struct DispatchResources
{
    Ref<VulkanComputeDevice> Instance;
    Ref<Pipeline> Shader;
    std::vector<Ref<Resource>> Resources;
    VkDescriptorPool Pool = VK_NULL_HANDLE;
    VkDescriptorSet Set = VK_NULL_HANDLE;

    ~DispatchResources()
    {
        vkDestroyDescriptorPool(Instance->m_Device, Pool, nullptr);
    }
};

struct TimestampPool
{
    Ref<VulkanComputeDevice> Instance;
    VkQueryPool Handle = VK_NULL_HANDLE;
    ~TimestampPool()
    {
        vkDestroyQueryPool(Instance->m_Device, Handle, nullptr);
    }
};

struct Readback final : RHIComputeReadback
{
    Ref<Buffer> Staging;
    std::size_t Size = 0;
    std::weak_ptr<RHIComputeProgress> Progress;
    RHIComputeReadbackStatus Status = RHIComputeReadbackStatus::Pending;

    RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) override
    {
        AdvancePendingCompute(Status, Progress);
        if (Status != RHIComputeReadbackStatus::Ready)
        {
            return Status;
        }
        std::vector<std::byte> copy(Size);
        void* mapped = nullptr;
        const auto device = Staging->Owner->m_Device;
        if (vkMapMemory(device, Staging->Memory, 0, Size, 0, &mapped) != VK_SUCCESS)
        {
            Status = RHIComputeReadbackStatus::Failed;
            return Status;
        }
        std::memcpy(copy.data(), mapped, Size);
        vkUnmapMemory(device, Staging->Memory);
        data = std::move(copy);
        return Status;
    }
};

bool Fits(const RHIComputeExtent& values, const RHIComputeExtent& limits)
{
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (values[i] == 0 || values[i] > limits[i])
        {
            return false;
        }
    }
    return true;
}

constexpr VkImageUsageFlags VolumeUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
constexpr VkImageSubresourceRange VolumeRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

RHIComputeCapabilities Capabilities(const Ref<VulkanComputeDevice>& instance)
{
    if (instance == nullptr || instance->m_Device == VK_NULL_HANDLE)
    {
        return {};
    }
    const auto physical = instance->m_PhysicalDevice;
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> queues(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, queues.data());
    const auto family = instance->m_QueueFamily;
    if (family >= count || (queues[family].queueFlags & VK_QUEUE_COMPUTE_BIT) == 0)
    {
        return {};
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical, &properties);
    const auto& limits = properties.limits;
    RHIComputeCapabilities caps{};
    caps.Supported = true;
    caps.SupportsIndirectDispatch = true;
    caps.SupportsIndirectDraw = true;
    caps.SupportsShaderFloat64 = instance->m_IsShaderFloat64Enabled;
    for (std::size_t i = 0; i < 3; ++i)
    {
        caps.MaxGroups[i] = limits.maxComputeWorkGroupCount[i];
        caps.MaxLocalSize[i] = limits.maxComputeWorkGroupSize[i];
    }
    caps.MaxInvocations = limits.maxComputeWorkGroupInvocations;
    caps.MaxStorageBufferSlots = std::min(8u, limits.maxPerStageDescriptorStorageBuffers);
    caps.MaxStorageBufferBytes = limits.maxStorageBufferRange;
    VkImageFormatProperties format{};
    if (vkGetPhysicalDeviceImageFormatProperties(physical, VK_FORMAT_R32_SFLOAT, VK_IMAGE_TYPE_3D,
        VK_IMAGE_TILING_OPTIMAL, VolumeUsage, 0, &format) == VK_SUCCESS)
    {
        caps.MaxStorageImageSlots = std::min(8u, limits.maxPerStageDescriptorStorageImages);
        caps.MaxStorageTexture3DSize =
            std::min({format.maxExtent.width, format.maxExtent.height, format.maxExtent.depth});
    }
    return caps;
}

VkDeviceMemory Allocate(const VulkanComputeDevice& device, const VkMemoryRequirements& requirements,
    VkMemoryPropertyFlags flags)
{
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(device.m_PhysicalDevice, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
    {
        if ((requirements.memoryTypeBits & (1u << i)) == 0 ||
            (properties.memoryTypes[i].propertyFlags & flags) != flags)
        {
            continue;
        }
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize = requirements.size;
        info.memoryTypeIndex = i;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        if (vkAllocateMemory(device.m_Device, &info, nullptr, &memory) == VK_SUCCESS)
        {
            return memory;
        }
    }
    return VK_NULL_HANDLE;
}

Ref<Buffer> CreateHostBuffer(const Ref<VulkanComputeDevice>& instance, std::size_t size, VkBufferUsageFlags usage)
{
    auto buffer = CreateRef<Buffer>();
    buffer->Owner = instance;
    const auto& device = *instance;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device.m_Device, &info, nullptr, &buffer->Handle) != VK_SUCCESS)
    {
        return nullptr;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device.m_Device, buffer->Handle, &requirements);
    buffer->Memory = Allocate(device, requirements,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (buffer->Memory == VK_NULL_HANDLE ||
        vkBindBufferMemory(device.m_Device, buffer->Handle, buffer->Memory, 0) != VK_SUCCESS)
    {
        return nullptr;
    }
    return buffer;
}

VkDescriptorType DescriptorType(RHIComputeBindingType type)
{
    return type == RHIComputeBindingType::StorageBuffer
        ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
}

void Transition(VkCommandBuffer commands, Resource& resource, VkImageLayout layout)
{
    if (resource.Layout == layout)
    {
        return;
    }
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.oldLayout = resource.Layout;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.subresourceRange = VolumeRange;
    barrier.image = resource.Image;
    // 描画できないQueueでは、描画のStageを指定できません。Textureとして読むのも計算だけです。
    const VkPipelineStageFlags sampling = resource.Instance->m_HasGraphicsQueue
        ? VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    VkPipelineStageFlags source = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    if (resource.Layout == VK_IMAGE_LAYOUT_GENERAL)
    {
        source = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    }
    else if (resource.Layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
    {
        source = sampling;
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    }
    const bool storage = layout == VK_IMAGE_LAYOUT_GENERAL;
    barrier.dstAccessMask = storage
        ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(commands, source,
        storage ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : sampling,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    resource.Layout = layout;
}

// 計測の終了を、途中で戻る場合も含めて必ずHostへ伝えます。
class MeasurementScope
{
public:
    explicit MeasurementScope(VulkanComputeHost* pHost) : m_pHost(pHost)
    {
        if (m_pHost != nullptr)
        {
            m_pHost->BeginComputeMeasurement();
        }
    }
    MeasurementScope(const MeasurementScope&) = delete;
    MeasurementScope& operator=(const MeasurementScope&) = delete;
    ~MeasurementScope()
    {
        if (m_pHost != nullptr)
        {
            m_pHost->EndComputeMeasurement();
        }
    }

private:
    VulkanComputeHost* m_pHost = nullptr;
};

class VulkanEncoder final : public RHIComputeCommandEncoder,
    public std::enable_shared_from_this<VulkanEncoder>
{
public:
    explicit VulkanEncoder(VulkanComputeHost& host)
        : m_Host(host), m_Identity(host.GetIdentity()), m_Instance(host.GetComputeDevice()), m_Caps(Capabilities(m_Instance)),
          m_RecordsImmediately(host.RecordsComputeImmediately())
    {
    }

    bool MeasureGpuWork(const FrameRecorder& work, Ref<RHIComputeTimestamp>& timestamp) override
    {
        timestamp.reset();
        const auto commands = GetCommands();
        // 計測中は同じ命令リストを使い続けるため、Hostに送信を止めてもらいます。
        const MeasurementScope scope(commands != VK_NULL_HANDLE ? &m_Host : nullptr);
        if (commands == VK_NULL_HANDLE)
        {
            return work(*this);
        }
        const auto physical = m_Instance->m_PhysicalDevice;
        const auto family = m_Instance->m_QueueFamily;
        std::uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> queues(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, queues.data());
        if (family >= count || queues[family].timestampValidBits == 0)
        {
            return work(*this);
        }
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        const auto bits = queues[family].timestampValidBits;
        const auto mask = bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
        auto pool = CreateRef<TimestampPool>();
        pool->Instance = m_Instance;
        VkQueryPoolCreateInfo info{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = 2;
        if (vkCreateQueryPool(Device(), &info, nullptr, &pool->Handle) != VK_SUCCESS)
        {
            return work(*this);
        }
        const auto result = CreateRef<RHICompletedComputeTimestamp>(GetFrame()->GetProgress());
        const double period = properties.limits.timestampPeriod;
        // Fence 観測後に Query を回収する。WAIT flag は使わない。
        GetFrame()->OnCompletion([pool, result, period, mask](bool completed) noexcept
        {
            std::uint64_t ticks[2]{};
            const bool available = completed && vkGetQueryPoolResults(pool->Instance->m_Device,
                pool->Handle, 0, 2, sizeof(ticks), ticks, sizeof(ticks[0]), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS;
            result->Complete(available, static_cast<double>((ticks[1] - ticks[0]) & mask) * period);
        });
        vkCmdResetQueryPool(commands, pool->Handle, 0, 2);
        vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool->Handle, 0);
        const bool success = work(*this);
        vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool->Handle, 1);
        if (success)
        {
            timestamp = result;
        }
        return success;
    }

    bool CanPrepareResources() const override { return CanPrepare(); }
    bool RecordsImmediately() const override { return m_RecordsImmediately; }

    Ref<RHIComputeCompletion> TrackCompletion() override
    {
        return GetCommands() != VK_NULL_HANDLE ? GetFrame()->TrackCompletion() : nullptr;
    }

    bool QueueFrame(FrameRecorder recorder) override
    {
        if (recorder == nullptr || IsValid() == false)
        {
            return false;
        }
        auto frame = CreateRef<RHIExplicitComputeFrame>(
            [self = shared_from_this(), recorder = std::move(recorder)](RHIExplicitComputeFrame& work)
            {
                self->m_ActiveFrame = &work;
                const bool recorded = recorder(*self);
                self->m_ActiveFrame = nullptr;
                self->m_StorageImages.clear();
                return recorded;
            });
        return m_Host.QueueComputeWork(frame);
    }

    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification& spec) override
    {
        if (CanPrepare() == false || spec.VulkanSpirv.empty() || spec.VulkanEntryPoint.empty() ||
            Fits(spec.LocalSize, m_Caps.MaxLocalSize) == false ||
            std::uint64_t(spec.LocalSize[0]) * spec.LocalSize[1] * spec.LocalSize[2] > m_Caps.MaxInvocations)
        {
            return nullptr;
        }
        std::vector<VkDescriptorSetLayoutBinding> bindings;
        for (const auto& binding : spec.Layout)
        {
            const auto limit = binding.Type == RHIComputeBindingType::StorageBuffer
                ? m_Caps.MaxStorageBufferSlots : m_Caps.MaxStorageImageSlots;
            if (binding.Slot >= limit || std::any_of(bindings.begin(), bindings.end(), [&](const auto& entry)
                { return entry.binding == binding.Slot; }))
            {
                return nullptr;
            }
            bindings.push_back({binding.Slot, DescriptorType(binding.Type), 1,
                VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        }
        auto pipeline = CreateRef<Pipeline>();
        pipeline->Instance = m_Instance;
        pipeline->Owner = m_Owner;
        pipeline->Bindings = spec.Layout;
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
        setInfo.pBindings = bindings.data();
        if (vkCreateDescriptorSetLayout(Device(), &setInfo, nullptr, &pipeline->SetLayout) != VK_SUCCESS)
        {
            return nullptr;
        }
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &pipeline->SetLayout;
        if (vkCreatePipelineLayout(Device(), &layout, nullptr, &pipeline->Layout) != VK_SUCCESS)
        {
            return nullptr;
        }
        VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        moduleInfo.codeSize = spec.VulkanSpirv.size() * sizeof(uint32_t);
        moduleInfo.pCode = spec.VulkanSpirv.data();
        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(Device(), &moduleInfo, nullptr, &module) != VK_SUCCESS)
        {
            return nullptr;
        }
        VkComputePipelineCreateInfo native{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        native.layout = pipeline->Layout;
        native.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        native.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        native.stage.module = module;
        native.stage.pName = spec.VulkanEntryPoint.c_str();
        const auto result = vkCreateComputePipelines(Device(), VK_NULL_HANDLE, 1, &native, nullptr, &pipeline->Handle);
        vkDestroyShaderModule(Device(), module, nullptr);
        if (result != VK_SUCCESS)
        {
            return nullptr;
        }
        ++m_Statistics.Pipelines;
        return pipeline;
    }

    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* initialData) override
    {
        return CreateBuffer(size, initialData, {});
    }

    Ref<RHIComputeResource> CreateIndirectBuffer(RHIIndirectCommand command) override
    {
        return CreateBuffer(RHIIndirectCommandBytes(command), nullptr, command);
    }

    Ref<RHIComputeResource> CreateBuffer(std::size_t size, const void* initialData, std::optional<RHIIndirectCommand> command)
    {
        if (CanPrepare() == false || size == 0 || size > m_Caps.MaxStorageBufferBytes)
        {
            return nullptr;
        }
        auto resource = CreateRef<Resource>();
        resource->Instance = m_Instance;
        resource->Owner = m_Owner;
        resource->Size = size;
        resource->m_IndirectType = command;
        resource->Storage = CreateHostBuffer(m_Instance, size,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
            (command.has_value() ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0));
        if (resource->Storage == nullptr)
        {
            return nullptr;
        }
        if (initialData != nullptr)
        {
            void* mapped = nullptr;
            if (vkMapMemory(Device(), resource->Storage->Memory, 0, size, 0, &mapped) != VK_SUCCESS)
            {
                return nullptr;
            }
            std::memcpy(mapped, initialData, size);
            vkUnmapMemory(Device(), resource->Storage->Memory);
        }
        ++m_Statistics.Buffers;
        m_Statistics.BufferBytes += size;
        return resource;
    }

    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent& size) override
    {
        const auto limit = m_Caps.MaxStorageTexture3DSize;
        if (CanPrepare() == false || Fits(size, {limit, limit, limit}) == false)
        {
            return nullptr;
        }
        auto resource = CreateRef<Resource>();
        resource->Instance = m_Instance;
        resource->Owner = m_Owner;
        resource->Type = RHIComputeBindingType::StorageImage3D;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_3D;
        info.format = VK_FORMAT_R32_SFLOAT;
        info.extent = {size[0], size[1], size[2]};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VolumeUsage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateImage(Device(), &info, nullptr, &resource->Image) != VK_SUCCESS)
        {
            return nullptr;
        }
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(Device(), resource->Image, &requirements);
        resource->Memory = Allocate(*m_Instance, requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (resource->Memory == VK_NULL_HANDLE ||
            vkBindImageMemory(Device(), resource->Image, resource->Memory, 0) != VK_SUCCESS)
        {
            return nullptr;
        }
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = resource->Image;
        view.viewType = VK_IMAGE_VIEW_TYPE_3D;
        view.format = info.format;
        view.subresourceRange = VolumeRange;
        if (vkCreateImageView(Device(), &view, nullptr, &resource->View) != VK_SUCCESS)
        {
            return nullptr;
        }
        ++m_Statistics.Images;
        m_Statistics.ImageBytes += static_cast<std::uint64_t>(size[0]) * size[1] * size[2] * sizeof(float);
        return resource;
    }

    bool PrepareIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        const auto commands = GetCommands();
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        if (commands == VK_NULL_HANDLE || resource == nullptr || resource->Owner != m_Owner ||
            resource->m_IndirectType.has_value() == false)
        {
            return false;
        }
        VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.buffer = resource->Storage->Handle;
        barrier.size = VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
            0, 0, nullptr, 1, &barrier, 0, nullptr);
        resource->m_PreparedFrame = GetFrame()->weak_from_this();
        resource->m_WasPreparedIndirect = true;
        // 描画コマンドが記録される前から実行完了まで引数 Buffer を保持する。
        GetFrame()->Retain(resource);
        return true;
    }

    bool DrawIndirect(const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        if (IsValid() == false || resource == nullptr || resource->Owner != m_Owner ||
            resource->m_IndirectType != RHIIndirectCommand::Draw)
        {
            return false;
        }
        const auto frame = resource->m_PreparedFrame.lock();
        if (frame == nullptr || m_Host.CanDrawComputeIndirect(frame.get()) == false)
        {
            return false;
        }
        vkCmdDrawIndirect(m_Host.GetActiveCommandBuffer(), resource->Storage->Handle, 0, 1,
            static_cast<std::uint32_t>(RHIIndirectCommandBytes(RHIIndirectCommand::Draw)));
        return true;
    }

    bool DrawInstanced(std::uint32_t vertices, std::uint32_t instances) override
    {
        if (IsValid() == false || m_Host.CanDrawComputeIndirect(nullptr) == false)
        {
            return false;
        }
        vkCmdDraw(m_Host.GetActiveCommandBuffer(), vertices, instances, 0, 0);
        return true;
    }

    bool Dispatch(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups) override
    {
        return DispatchInternal(pipeline, bindings, groups, nullptr);
    }

    bool DispatchIndirect(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const Ref<RHIComputeResource>& arguments) override
    {
        const auto resource = std::dynamic_pointer_cast<Resource>(arguments);
        return GetFrame() != nullptr && resource != nullptr && resource->Owner == m_Owner &&
            resource->m_IndirectType == RHIIndirectCommand::Dispatch &&
            IsIndirectPrepared(*resource) &&
            DispatchInternal(pipeline, bindings, {}, resource.get());
    }

    bool DispatchInternal(const Ref<RHIComputePipeline>& pipeline, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups, const Resource* pArguments)
    {
        const auto commands = GetCommands();
        const auto native = std::dynamic_pointer_cast<Pipeline>(pipeline);
        if (commands == VK_NULL_HANDLE || native == nullptr || native->Owner != m_Owner ||
            bindings.size() != native->Bindings.size() || (pArguments == nullptr && Fits(groups, m_Caps.MaxGroups) == false))
        {
            return false;
        }
        auto work = CreateRef<DispatchResources>();
        work->Instance = m_Instance;
        work->Shader = native;
        for (const auto& layout : native->Bindings)
        {
            const auto binding = std::find_if(bindings.begin(), bindings.end(),
                [&](const auto& entry) { return entry.Slot == layout.Slot; });
            if (binding == bindings.end())
            {
                return false;
            }
            auto resource = std::dynamic_pointer_cast<Resource>(binding->Resource);
            if (resource == nullptr || resource.get() == pArguments || resource->Owner != m_Owner || resource->Type != layout.Type ||
                std::find(work->Resources.begin(), work->Resources.end(), resource) != work->Resources.end())
            {
                return false;
            }
            work->Resources.push_back(std::move(resource));
        }
        if (work->Resources.empty() == false)
        {
            const auto cached = m_LastDescriptors.lock();
            if (cached != nullptr && cached->Shader == native && cached->Resources == work->Resources)
            {
                // Set を更新せず、同一 Pipeline と Resource の組だけを共有する。
                work = cached;
                ++m_Statistics.DescriptorReuses;
            }
            else
            {
                if (PrepareDescriptors(*work) == false)
                {
                    return false;
                }
                m_LastDescriptors = work;
                ++m_Statistics.DescriptorAllocations;
            }
        }
        GetFrame()->Retain(work);
        for (const auto& resource : work->Resources)
        {
            if (resource->m_WasPreparedIndirect)
            {
                // 前の Indirect 読み取りが完了してから、次の Compute が同じ Buffer を使う。
                VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
                barrier.srcAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.buffer = resource->Storage->Handle;
                barrier.size = VK_WHOLE_SIZE;
                vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    0, 0, nullptr, 1, &barrier, 0, nullptr);
                resource->m_WasPreparedIndirect = false;
                resource->m_PreparedFrame.reset();
            }
            if (resource->Type == RHIComputeBindingType::StorageImage3D)
            {
                Transition(commands, *resource, VK_IMAGE_LAYOUT_GENERAL);
                std::erase_if(m_StorageImages, [&](const auto& image)
                {
                    const auto live = image.lock();
                    return live == nullptr || live == resource;
                });
                m_StorageImages.push_back(resource);
            }
        }
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, native->Handle);
        if (work->Set != VK_NULL_HANDLE)
        {
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, native->Layout,
                0, 1, &work->Set, 0, nullptr);
        }
        if (pArguments != nullptr)
        {
            // 準備の後に送信されていると、準備したときの保持は、この命令の完了まで続かない。
            GetFrame()->Retain(pArguments->Storage);
            vkCmdDispatchIndirect(commands, pArguments->Storage->Handle, 0);
        }
        else
        {
            vkCmdDispatch(commands, groups[0], groups[1], groups[2]);
        }
        ++m_Statistics.Dispatches;
        m_Host.OnComputeDispatched();
        return true;
    }

    bool Barrier(RHIComputeConsumer consumer) override
    {
        const auto commands = GetCommands();
        if (commands == VK_NULL_HANDLE)
        {
            return false;
        }
        switch (consumer)
        {
        case RHIComputeConsumer::GraphicsStorage:
        {
            if (m_Instance->m_HasGraphicsQueue == false)
            {
                return false;
            }
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
            break;
        }
        case RHIComputeConsumer::Storage:
        {
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask = barrier.srcAccessMask;
            vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
            break;
        }
        case RHIComputeConsumer::TextureSampling:
            for (const auto& image : m_StorageImages)
            {
                if (const auto resource = image.lock())
                {
                    Transition(commands, *resource, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                }
            }
            m_StorageImages.clear();
            break;
        case RHIComputeConsumer::BufferReadback:
            break;
        default:
            return false;
        }
        ++m_Statistics.BarrierCalls;
        return true;
    }

    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>& resource,
        std::size_t offset, std::size_t size) override
    {
        const auto commands = GetCommands();
        const auto source = std::dynamic_pointer_cast<Resource>(resource);
        if (commands == VK_NULL_HANDLE || source == nullptr || source->Owner != m_Owner ||
            source->Type != RHIComputeBindingType::StorageBuffer ||
            size == 0 || offset > source->Size || size > source->Size - offset)
        {
            return nullptr;
        }
        auto ticket = CreateRef<Readback>();
        ticket->Size = size;
        ticket->Progress = GetFrame()->GetProgress();
        ticket->Staging = CreateHostBuffer(m_Instance, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        if (ticket->Staging == nullptr)
        {
            return nullptr;
        }
        GetFrame()->Retain(source);
        GetFrame()->OnCompletion([ticket](bool completed)
        {
            ticket->Status = completed ? RHIComputeReadbackStatus::Ready : RHIComputeReadbackStatus::Failed;
        });
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        const VkBufferCopy region{offset, 0, size};
        vkCmdCopyBuffer(commands, source->Storage->Handle, ticket->Staging->Handle, 1, &region);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        // 次のFrameで同じStorage Bufferへ書けるのは、この転送が読み終わった後です。
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        ++m_Statistics.Readbacks;
        m_Statistics.ReadbackBytes += size;
        return ticket;
    }

private:
    bool IsValid() const
    {
        return m_Identity.IsLive() && m_Host.GetIdentity().IsLive();
    }
    // 即時実行では、準備の後に送信されても、同じQueueの後続の命令まで同期が続きます。
    bool IsIndirectPrepared(const Resource& resource) const
    {
        return m_RecordsImmediately ? resource.m_WasPreparedIndirect : resource.m_PreparedFrame.lock().get() == GetFrame();
    }
    bool CanPrepare() const { return IsValid() && m_Host.CanPrepareComputeResources(); }
    VkDevice Device() const { return m_Instance->m_Device; }
    VkCommandBuffer GetCommands() const
    {
        return GetFrame() != nullptr ? m_Host.GetComputeCommandBuffer() : VK_NULL_HANDLE;
    }
    // QueueFrameの実行中は予約したFrame、それ以外はHostが直接記録を許すFrameです。
    RHIExplicitComputeFrame* GetFrame() const
    {
        if (IsValid() == false)
        {
            return nullptr;
        }
        return m_ActiveFrame != nullptr ? m_ActiveFrame : m_Host.GetImmediateComputeFrame();
    }

    bool PrepareDescriptors(DispatchResources& work)
    {
        uint32_t buffers = 0;
        for (const auto& resource : work.Resources)
        {
            buffers += resource->Type == RHIComputeBindingType::StorageBuffer;
        }
        const auto images = static_cast<uint32_t>(work.Resources.size()) - buffers;
        std::vector<VkDescriptorPoolSize> sizes;
        if (buffers != 0)
        {
            sizes.push_back({VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, buffers});
        }
        if (images != 0)
        {
            sizes.push_back({VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, images});
        }
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets = 1;
        pool.poolSizeCount = static_cast<uint32_t>(sizes.size());
        pool.pPoolSizes = sizes.data();
        if (vkCreateDescriptorPool(Device(), &pool, nullptr, &work.Pool) != VK_SUCCESS)
        {
            return false;
        }
        VkDescriptorSetAllocateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        set.descriptorPool = work.Pool;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &work.Shader->SetLayout;
        if (vkAllocateDescriptorSets(Device(), &set, &work.Set) != VK_SUCCESS)
        {
            return false;
        }
        for (std::size_t i = 0; i < work.Resources.size(); ++i)
        {
            const auto& resource = work.Resources[i];
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = work.Set;
            write.dstBinding = work.Shader->Bindings[i].Slot;
            write.descriptorCount = 1;
            write.descriptorType = DescriptorType(resource->Type);
            VkDescriptorBufferInfo buffer{};
            VkDescriptorImageInfo image{};
            if (resource->Type == RHIComputeBindingType::StorageBuffer)
            {
                buffer = {resource->Storage->Handle, 0, resource->Size};
                write.pBufferInfo = &buffer;
            }
            else
            {
                image.imageView = resource->View;
                image.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                write.pImageInfo = &image;
            }
            vkUpdateDescriptorSets(Device(), 1, &write, 0, nullptr);
        }
        return true;
    }

    std::weak_ptr<DispatchResources> m_LastDescriptors;
    VulkanComputeHost& m_Host;
    RHIContextIdentity m_Identity;
    Ref<VulkanComputeDevice> m_Instance;
    RHIComputeCapabilities m_Caps;
    Ref<ComputeOwner> m_Owner = CreateRef<ComputeOwner>();
    RHIExplicitComputeFrame* m_ActiveFrame = nullptr;
    // 所有はしません。記録したFrameが、GPUの完了まで保持します。
    std::vector<std::weak_ptr<Resource>> m_StorageImages;
    bool m_RecordsImmediately = false;
};
} // namespace

RHIComputeCapabilities QueryVulkanComputeCapabilities(const Ref<VulkanComputeDevice>& device)
{
    return Capabilities(device);
}

VkImageView GetVulkanComputeTexture(const Ref<RHIComputeResource>& resource, VkDevice device)
{
    const auto native = std::dynamic_pointer_cast<Resource>(resource);
    if (native == nullptr || native->Type != RHIComputeBindingType::StorageImage3D ||
        native->Instance->m_Device != device)
    {
        return VK_NULL_HANDLE;
    }
    return native->View;
}

Ref<RHIComputeCommandEncoder> CreateVulkanComputeCommandEncoder(VulkanComputeHost& host)
{
    const bool isSupported = host.GetIdentity().IsLive() && Capabilities(host.GetComputeDevice()).Supported;
    return isSupported ? CreateRef<VulkanEncoder>(host) : nullptr;
}
} // namespace Raven
