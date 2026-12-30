#include "Raven/Lab/Core/LabToolDescriptor.h"

#include <array>

namespace Raven::lab
{
namespace
{
constexpr std::array<LabToolDescriptor, 1> ToolDescriptors
{{
    { LabToolId::Geometry, "Geometry" }
}};
}

std::span<const LabToolDescriptor> GetLabToolDescriptors()
{
    return ToolDescriptors;
}

const LabToolDescriptor* FindLabToolDescriptor(LabToolId id)
{
    for (const LabToolDescriptor& descriptor : ToolDescriptors)
    {
        if (descriptor.m_Id == id)
        {
            return &descriptor;
        }
    }
    return nullptr;
}

}
