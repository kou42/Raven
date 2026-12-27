#include "VulkanTimestampQueries.h"

#include "VulkanDevice.h"

#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

namespace Raven
{

VulkanTimestampQueries::~VulkanTimestampQueries()
{
    Shutdown();
}

bool VulkanTimestampQueries::Init(const VulkanDevice& device, uint32_t slotCount)
{
    Shutdown();
    m_Device = device.GetHandle();
    m_Slots.resize(slotCount);

    const VkPhysicalDevice physical = device.GetPhysicalDeviceHandle();
    const uint32_t family = device.GetGraphicsQueueFamilyIndex();
    uint32_t count = 0u;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> queues(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, queues.data());
    if (family >= count || queues[family].timestampValidBits == 0u)
    {
        return false;
    }
    const uint32_t bits = queues[family].timestampValidBits;
    m_Mask = bits >= 64u ? ~std::uint64_t{ 0 } : (std::uint64_t{ 1 } << bits) - 1u;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical, &properties);
    m_Period = properties.limits.timestampPeriod;

    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = s_MaximumIntervals * 2u;
    for (Slot& slot : m_Slots)
    {
        if (vkCreateQueryPool(m_Device, &info, nullptr, &slot.Pool) != VK_SUCCESS)
        {
            return false;
        }
    }
    return true;
}

void VulkanTimestampQueries::BeginFrame(const VulkanDevice& device, VkCommandBuffer commands,
    uint32_t slot, uint32_t slotCount, bool wasSubmitted)
{
    if (m_Device != device.GetHandle() || m_Slots.size() != slotCount)
    {
        m_IsSupported = Init(device, slotCount);
    }
    if (m_IsSupported == false || slot >= m_Slots.size())
    {
        return;
    }

    Slot& current = m_Slots[slot];
    for (uint32_t interval = 0u; interval < current.Results.size(); ++interval)
    {
        std::array<std::uint64_t, 2> ticks{};
        const bool available = wasSubmitted == true && vkGetQueryPoolResults(m_Device, current.Pool,
            interval * 2u, 2u, sizeof(ticks), ticks.data(), sizeof(ticks[0]), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS;
        current.Results[interval]->Complete(available,
            static_cast<double>((ticks[1] - ticks[0]) & m_Mask) * m_Period);
    }
    current.Results.clear();
    vkCmdResetQueryPool(commands, current.Pool, 0u, s_MaximumIntervals * 2u);
}

Ref<RHICompletedComputeTimestamp> VulkanTimestampQueries::Begin(
    VkCommandBuffer commands, uint32_t slot, uint32_t& outInterval)
{
    if (m_IsSupported == false || slot >= m_Slots.size() ||
        m_Slots[slot].Results.size() >= s_MaximumIntervals)
    {
        return nullptr;
    }
    Slot& current = m_Slots[slot];
    outInterval = static_cast<uint32_t>(current.Results.size());
    current.Results.push_back(CreateRef<RHICompletedComputeTimestamp>());
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, current.Pool, outInterval * 2u);
    return current.Results.back();
}

void VulkanTimestampQueries::End(VkCommandBuffer commands, uint32_t slot, uint32_t interval)
{
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        m_Slots[slot].Pool, interval * 2u + 1u);
}

void VulkanTimestampQueries::Shutdown()
{
    for (Slot& slot : m_Slots)
    {
        for (const auto& result : slot.Results)
        {
            result->Complete(false, 0.0);
        }
        if (slot.Pool != VK_NULL_HANDLE)
        {
            vkDestroyQueryPool(m_Device, slot.Pool, nullptr);
        }
    }
    m_Slots.clear();
    m_Device = VK_NULL_HANDLE;
    m_IsSupported = false;
}

} // namespace Raven
