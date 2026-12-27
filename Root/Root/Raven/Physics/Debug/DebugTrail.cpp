#include "Raven/Physics/Debug/DebugTrail.h"

#include <algorithm>

#include "Raven/Renderer/Renderer.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{
DebugTrail::DebugTrail(std::size_t bodyCount, std::size_t capacity)
    : m_BodyCount(bodyCount), m_Capacity(std::max<std::size_t>(capacity, 1u)), m_Points(bodyCount * m_Capacity)
{
}

void DebugTrail::Clear()
{
    // 中身ではなく件数を戻し、前の点を読み出し対象から外します。
    m_Next = 0u;
    m_Count = 0u;
}

void DebugTrail::Record(std::span<const math::Vec3> positions)
{
    if (positions.size() != m_BodyCount)
    {
        return;
    }
    for (std::size_t body = 0u; body < m_BodyCount; ++body)
    {
        m_Points[body * m_Capacity + m_Next] = positions[body];
    }
    m_Next = (m_Next + 1u) % m_Capacity;
    m_Count = std::min(m_Count + 1u, m_Capacity);
}

const math::Vec3& DebugTrail::GetPoint(std::size_t body, std::size_t age) const
{
    return m_Points[body * m_Capacity + (m_Next + m_Capacity - 1u - age) % m_Capacity];
}

void DebugTrail::Draw(std::size_t body, const Ref<Mesh>& mesh, const Ref<Material>& material, float pointSize) const
{
    TransformComponent transform{};
    for (std::size_t age = 0u; age < m_Count; ++age)
    {
        const float fade = 1.0f - 0.7f * static_cast<float>(age) / static_cast<float>(m_Capacity);
        const float size = pointSize * fade;
        transform.Position = GetPoint(body, age);
        transform.Scale = { size, size, size };
        Renderer::Draw(mesh, material, transform.GetTransform());
    }
}
}
