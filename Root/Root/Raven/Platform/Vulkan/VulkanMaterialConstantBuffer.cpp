#include "VulkanMaterialConstantBuffer.h"

#include "VulkanDevice.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace Raven
{

VulkanMaterialConstantBuffer::~VulkanMaterialConstantBuffer()
{
    Shutdown();
}

bool VulkanMaterialConstantBuffer::CreateSetLayout(VkDevice device, VkDescriptorSetLayout& outLayout)
{
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = 1;
    info.pBindings = &binding;
    return vkCreateDescriptorSetLayout(device, &info, nullptr, &outLayout) == VK_SUCCESS;
}

bool VulkanMaterialConstantBuffer::BeginFrame(
    const VulkanDevice& device, uint32_t slot, uint32_t slotCount, uint32_t drawCount)
{
    if (slot < m_Slots.size())
    {
        m_Slots[slot].Used = 0;
        m_Slots[slot].Reserved = 0;
    }
    if (drawCount == 0)
    {
        return true;
    }
    if (m_Slots.empty() == true && Init(device, slotCount) == false)
    {
        Shutdown();
        return false;
    }
    if (slot >= m_Slots.size())
    {
        return false;
    }
    if (drawCount > m_Slots[slot].Capacity && Allocate(m_Slots[slot], drawCount) == false)
    {
        return false;
    }
    m_Slots[slot].Reserved = drawCount;
    return true;
}

bool VulkanMaterialConstantBuffer::Init(const VulkanDevice& device, uint32_t slotCount)
{
    if (device.IsValid() == false || slotCount == 0)
    {
        return false;
    }
    m_Device = device.GetHandle();
    m_PhysicalDevice = device.GetPhysicalDeviceHandle();

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(m_PhysicalDevice, &properties);
    const VkDeviceSize alignment =
        std::max<VkDeviceSize>(properties.limits.minUniformBufferOffsetAlignment, 1);
    const VkDeviceSize stride =
        (sizeof(RHISceneMaterialConstants) + alignment - 1) / alignment * alignment;
    if (stride > std::numeric_limits<uint32_t>::max() ||
        CreateSetLayout(m_Device, m_SetLayout) == false)
    {
        return false;
    }
    m_Stride = static_cast<uint32_t>(stride);

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    poolSize.descriptorCount = slotCount;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = slotCount;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(m_Device, &poolInfo, nullptr, &m_DescriptorPool) != VK_SUCCESS)
    {
        return false;
    }

    const std::vector<VkDescriptorSetLayout> layouts(slotCount, m_SetLayout);
    std::vector<VkDescriptorSet> descriptorSets(slotCount, VK_NULL_HANDLE);
    VkDescriptorSetAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocation.descriptorPool = m_DescriptorPool;
    allocation.descriptorSetCount = slotCount;
    allocation.pSetLayouts = layouts.data();
    if (vkAllocateDescriptorSets(m_Device, &allocation, descriptorSets.data()) != VK_SUCCESS)
    {
        return false;
    }
    m_Slots.resize(slotCount);
    for (uint32_t index = 0; index < slotCount; ++index)
    {
        m_Slots[index].DescriptorSet = descriptorSets[index];
    }
    return true;
}

bool VulkanMaterialConstantBuffer::Allocate(Slot& slot, uint32_t drawCount)
{
    // 件数が少しずつ増えるSceneで毎Frame再確保しないよう、倍単位で拡張します。
    // Dynamic Offsetはuint32_tなので、全件の位置を表せる範囲に制限します。
    const uint32_t maxCount = std::numeric_limits<uint32_t>::max() / m_Stride;
    if (drawCount > maxCount)
    {
        return false;
    }
    const uint32_t doubled = slot.Capacity > maxCount / 2 ? maxCount : slot.Capacity * 2;
    const uint32_t capacity = std::max(drawCount, doubled);
    Release(slot);

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = static_cast<VkDeviceSize>(capacity) * m_Stride;
    bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(m_Device, &bufferInfo, nullptr, &slot.Buffer) != VK_SUCCESS)
    {
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(m_Device, slot.Buffer, &requirements);
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(m_PhysicalDevice, &memoryProperties);
    // VulkanSceneBufferと同じく、明示Flushが不要なHost Coherent Memoryだけを使います。
    const VkMemoryPropertyFlags requiredFlags =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t memoryTypeIndex = UINT32_MAX;
    for (uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index)
    {
        if ((requirements.memoryTypeBits & (1u << index)) != 0 &&
            (memoryProperties.memoryTypes[index].propertyFlags & requiredFlags) == requiredFlags)
        {
            memoryTypeIndex = index;
            break;
        }
    }

    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryTypeIndex;
    void* pMapped = nullptr;
    if (memoryTypeIndex == UINT32_MAX ||
        vkAllocateMemory(m_Device, &allocation, nullptr, &slot.Memory) != VK_SUCCESS ||
        vkBindBufferMemory(m_Device, slot.Buffer, slot.Memory, 0) != VK_SUCCESS ||
        vkMapMemory(m_Device, slot.Memory, 0, VK_WHOLE_SIZE, 0, &pMapped) != VK_SUCCESS)
    {
        Release(slot);
        return false;
    }
    slot.pMapped = static_cast<std::uint8_t*>(pMapped);
    slot.Capacity = capacity;

    VkDescriptorBufferInfo range{};
    range.buffer = slot.Buffer;
    range.offset = 0;
    range.range = sizeof(RHISceneMaterialConstants);
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = slot.DescriptorSet;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write.pBufferInfo = &range;
    vkUpdateDescriptorSets(m_Device, 1, &write, 0, nullptr);
    return true;
}

bool VulkanMaterialConstantBuffer::Write(uint32_t slot, const RHISceneMaterialConstants& constants,
    VkDescriptorSet& outDescriptorSet, uint32_t& outOffset)
{
    if (slot >= m_Slots.size() || m_Slots[slot].Used >= m_Slots[slot].Reserved)
    {
        return false;
    }
    Slot& target = m_Slots[slot];
    outOffset = target.Used * m_Stride;
    outDescriptorSet = target.DescriptorSet;
    std::memcpy(target.pMapped + outOffset, &constants, sizeof(constants));
    ++target.Used;
    return true;
}

void VulkanMaterialConstantBuffer::Release(Slot& slot)
{
    // vkFreeMemoryはMap済みMemoryのUnmapも行います。Descriptor SetはPoolが所有するため残します。
    if (slot.Buffer != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(m_Device, slot.Buffer, nullptr);
    }
    if (slot.Memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(m_Device, slot.Memory, nullptr);
    }
    slot.Buffer = VK_NULL_HANDLE;
    slot.Memory = VK_NULL_HANDLE;
    slot.pMapped = nullptr;
    slot.Capacity = 0;
    slot.Reserved = 0;
    slot.Used = 0;
}

void VulkanMaterialConstantBuffer::Shutdown()
{
    for (Slot& slot : m_Slots)
    {
        Release(slot);
    }
    m_Slots.clear();
    if (m_DescriptorPool != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(m_Device, m_DescriptorPool, nullptr);
    }
    if (m_SetLayout != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorSetLayout(m_Device, m_SetLayout, nullptr);
    }
    m_DescriptorPool = VK_NULL_HANDLE;
    m_SetLayout = VK_NULL_HANDLE;
    m_Device = VK_NULL_HANDLE;
    m_PhysicalDevice = VK_NULL_HANDLE;
    m_Stride = 0;
}

} // namespace Raven
