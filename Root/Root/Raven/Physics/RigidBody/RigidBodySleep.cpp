#include "Raven/Physics/RigidBody/RigidBodySleep.h"

#include <algorithm>

namespace Raven::ph
{
namespace
{
// Sleepした直後のStepだけで許す貫通量の増加 [m] です。
// 前のStepの位置補正で接触点がわずかに動くため、完全な一致は求められません。
constexpr float FirstStepPenetrationTolerance = 0.01f;

float GetMaxPenetration(const ContactConstraintData& contact)
{
    float penetration = 0.0f;
    for (std::size_t index = 0; index < contact.PointCount; ++index)
    {
        penetration = std::max(penetration, contact.Points[index].Penetration);
    }
    return penetration;
}
} // namespace

void RigidBodySleepIslands::Reset(std::size_t bodyCount)
{
    m_Nodes.assign(bodyCount, Node{});
    for (std::size_t index = 0; index < bodyCount; ++index)
    {
        m_Nodes[index].Parent = static_cast<std::uint32_t>(index);
    }
}

void RigidBodySleepIslands::SetBody(std::uint32_t index, RigidBodyState& state)
{
    m_Nodes[index].pState = &state;
}

void RigidBodySleepIslands::Connect(std::uint32_t a, std::uint32_t b)
{
    const bool isDynamicA = FindDynamic(a) != nullptr;
    const bool isDynamicB = FindDynamic(b) != nullptr;
    if (isDynamicA == true && isDynamicB == true)
    {
        // 番号の小さい側を代表にし、つなぐ順序によらず同じ代表にします。
        const std::uint32_t rootA = FindRoot(a);
        const std::uint32_t rootB = FindRoot(b);
        m_Nodes[std::max(rootA, rootB)].Parent = std::min(rootA, rootB);
        return;
    }
    if (isDynamicA == false && isDynamicB == false)
    {
        return;
    }

    const std::uint32_t dynamic = isDynamicA ? a : b;
    const std::uint32_t other = isDynamicA ? b : a;
    const RigidBodyState* pOther = other < m_Nodes.size() ? m_Nodes[other].pState : nullptr;
    if (pOther != nullptr && pOther->Type == BodyType::Kinematic
        && (pOther->LinearVelocity.LengthSq() > 0.0f || pOther->AngularVelocity.LengthSq() > 0.0f))
    {
        m_Nodes[dynamic].IsCarried = true;
    }
}

void RigidBodySleepIslands::Disturb(std::uint32_t index)
{
    if (FindDynamic(index) != nullptr)
    {
        m_Nodes[index].IsDisturbed = true;
    }
}

void RigidBodySleepIslands::WakeDisturbedIslands()
{
    if (HasSleepingBody() == false)
    {
        return;
    }
    ClearFlags();
    for (std::uint32_t index = 0; index < m_Nodes.size(); ++index)
    {
        const Node& node = m_Nodes[index];
        if (IsAwake(index) == true || node.IsDisturbed == true || node.IsCarried == true)
        {
            m_Nodes[FindRoot(index)].IsFlagged = true;
        }
    }
    for (std::uint32_t index = 0; index < m_Nodes.size(); ++index)
    {
        if (IsSleeping(index) == true && m_Nodes[FindRoot(index)].IsFlagged == true)
        {
            WakeRigidBody(*m_Nodes[index].pState);
        }
    }
}

void RigidBodySleepIslands::UpdateSleep(float dt)
{
    // ここでの印は、組の中にまだSleepにできない剛体があることを表します。
    ClearFlags();
    for (std::uint32_t index = 0; index < m_Nodes.size(); ++index)
    {
        if (FindDynamic(index) != nullptr
            && (UpdateRigidBodySleepTimer(*m_Nodes[index].pState, dt) == false || m_Nodes[index].IsCarried == true))
        {
            m_Nodes[FindRoot(index)].IsFlagged = true;
        }
    }
    for (std::uint32_t index = 0; index < m_Nodes.size(); ++index)
    {
        if (FindDynamic(index) != nullptr && m_Nodes[FindRoot(index)].IsFlagged == false)
        {
            PutRigidBodyToSleep(*m_Nodes[index].pState);
        }
    }
}

bool RigidBodySleepIslands::HasSleepingBody() const
{
    return std::any_of(m_Nodes.begin(), m_Nodes.end(), [](const Node& node)
        { return node.pState != nullptr && node.pState->Type == BodyType::Dynamic && node.pState->IsSleeping; });
}

bool RigidBodySleepIslands::IsSleeping(std::uint32_t index) const
{
    const RigidBodyState* pState = FindDynamic(index);
    return pState != nullptr && pState->IsSleeping == true;
}

bool RigidBodySleepIslands::IsAwake(std::uint32_t index) const
{
    const RigidBodyState* pState = FindDynamic(index);
    return pState != nullptr && pState->IsSleeping == false;
}

std::size_t RigidBodySleepIslands::GetAllocatedBytes() const
{
    return m_Nodes.capacity() * sizeof(Node);
}

const RigidBodyState* RigidBodySleepIslands::FindDynamic(std::uint32_t index) const
{
    if (index >= m_Nodes.size() || m_Nodes[index].pState == nullptr
        || m_Nodes[index].pState->Type != BodyType::Dynamic)
    {
        return nullptr;
    }
    return m_Nodes[index].pState;
}

std::uint32_t RigidBodySleepIslands::FindRoot(std::uint32_t index)
{
    while (m_Nodes[index].Parent != index)
    {
        // 次に探す距離を短くするため、親の親へつなぎ直します。
        m_Nodes[index].Parent = m_Nodes[m_Nodes[index].Parent].Parent;
        index = m_Nodes[index].Parent;
    }
    return index;
}

void RigidBodySleepIslands::ClearFlags()
{
    for (Node& node : m_Nodes)
    {
        node.IsFlagged = false;
    }
}

bool HasSleepingContactChanged(
    const ContactConstraintData& current,
    const ContactConstraintData& previous,
    bool isSameOrder)
{
    if (previous.IsSleeping == false || isSameOrder == false)
    {
        return GetMaxPenetration(current) > GetMaxPenetration(previous) + FirstStepPenetrationTolerance;
    }

    // 前のStepから両側とも動いていなければ、同じ計算から同じ接触が得られます。
    // 許容値を設けると、少しずつ動く支えを見逃すため、完全に一致するかを調べます。
    if ((current.Normal == previous.Normal) == false || current.PointCount != previous.PointCount)
    {
        return true;
    }
    for (std::size_t index = 0; index < current.PointCount; ++index)
    {
        if ((current.Points[index].Position == previous.Points[index].Position) == false
            || current.Points[index].Penetration != previous.Points[index].Penetration)
        {
            return true;
        }
    }
    return false;
}

} // namespace Raven::ph
