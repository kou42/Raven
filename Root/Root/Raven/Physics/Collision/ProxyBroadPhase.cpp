#include "Raven/Physics/Collision/ProxyBroadPhase.h"

#include <cmath>
#include <type_traits>
#include <utility>

namespace Raven::ph
{
namespace
{
bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
} // namespace

ProxyBroadPhase::ProxyBroadPhase(ProxyBoundsPolicy boundsPolicy)
    : m_BoundsPolicy(boundsPolicy)
{
}

bool ProxyBroadPhase::IsAcceptableBounds(const AABB& bounds) const
{
    // 厚さ0のAABBは、平らな形状の境界として有効です。
    return m_BoundsPolicy == ProxyBoundsPolicy::AllowInvalid
        || (IsFinite(bounds.Min) && IsFinite(bounds.Max) && bounds.IsValid());
}

ProxyId ProxyBroadPhase::CreateProxy(const ProxyDescription& description)
{
    if (IsAcceptableBounds(description.Bounds) == false)
    {
        return ProxyId{};
    }

    // 1回の登録で増えるNodeはLeafと親の最大2つです。Treeを変更する前に確保し、
    // メモリ不足になっても、情報のないProxyがTreeへ残らないようにします。
    constexpr std::size_t maximumAddedNodeCount = 2u;
    if (m_Records.size() < m_Tree.GetNodes().size() + maximumAddedNodeCount)
    {
        m_Records.resize(m_Tree.GetNodes().size() + maximumAddedNodeCount);
    }

    const uint32_t nodeIndex = m_Tree.CreateProxy(description.Bounds, description.UserValue);

    // 世代は前回の削除時に進めてあるため、そのまま使います。
    ProxyRecord& record = m_Records[nodeIndex];
    record.Filter = description.Filter;
    record.Motion = description.Motion;
    record.IsTrigger = description.IsTrigger;
    ++m_ProxyCount;
    return ProxyId{ nodeIndex, record.Generation };
}

bool ProxyBroadPhase::UpdateProxy(ProxyId id, const AABB& bounds, const math::Vec3& displacement)
{
    if (IsAlive(id) == false || IsAcceptableBounds(bounds) == false)
    {
        return false;
    }
    if (m_BoundsPolicy == ProxyBoundsPolicy::RequireValid && IsFinite(displacement) == false)
    {
        return false;
    }

    // Fat AABB内ならTree再挿入は省略されます。再挿入してもNode番号は変わりません。
    m_Tree.MoveProxy(id.Index, bounds, displacement);
    return true;
}

bool ProxyBroadPhase::SetProxyMotion(ProxyId id, ProxyMotion motion)
{
    if (IsAlive(id) == false)
    {
        return false;
    }
    m_Records[id.Index].Motion = motion;
    return true;
}

bool ProxyBroadPhase::SetProxyFilter(ProxyId id, const ProxyFilter& filter)
{
    if (IsAlive(id) == false)
    {
        return false;
    }
    m_Records[id.Index].Filter = filter;
    return true;
}

bool ProxyBroadPhase::SetProxyTrigger(ProxyId id, bool isTrigger)
{
    if (IsAlive(id) == false)
    {
        return false;
    }
    m_Records[id.Index].IsTrigger = isTrigger;
    return true;
}

bool ProxyBroadPhase::DestroyProxy(ProxyId id)
{
    if (IsAlive(id) == false)
    {
        return false;
    }

    std::erase_if(m_IgnorePairs,
        [value = id.Value()](const ProxyPairKey& key)
        {
            return key.A == value || key.B == value;
        });

    m_Tree.DestroyProxy(id.Index);
    uint32_t& generation = m_Records[id.Index].Generation;
    ++generation;
    if (generation == 0u)
    {
        // 0は無効なIDを表すため、一周した場合は1から続けます。
        generation = 1u;
    }
    --m_ProxyCount;
    return true;
}

void ProxyBroadPhase::Clear()
{
    m_IgnorePairs.clear();
    for (uint32_t nodeIndex = 0u; nodeIndex < m_Tree.GetNodes().size(); ++nodeIndex)
    {
        DestroyProxy(GetProxyId(nodeIndex));
    }
}

bool ProxyBroadPhase::IsAlive(ProxyId id) const
{
    // Node番号はTree内部の分岐としても再利用されるため、登録中のLeafかどうかも確認します。
    return id.Index < m_Records.size()
        && m_Records[id.Index].Generation == id.Generation
        && m_Tree.IsProxy(id.Index) == true;
}

ProxyId ProxyBroadPhase::GetProxyId(uint32_t nodeIndex) const
{
    if (m_Tree.IsProxy(nodeIndex) == false)
    {
        return ProxyId{};
    }
    return ProxyId{ nodeIndex, m_Records[nodeIndex].Generation };
}

uint64_t ProxyBroadPhase::GetUserValue(ProxyId id) const
{
    return m_Tree.GetUserValue(id.Index);
}

const AABB& ProxyBroadPhase::GetFatAABB(ProxyId id) const
{
    return m_Tree.GetFatAABB(id.Index);
}

bool ProxyBroadPhase::AddIgnorePair(ProxyId a, ProxyId b)
{
    if (a == b || IsAlive(a) == false || IsAlive(b) == false)
    {
        return false;
    }
    m_IgnorePairs.insert(ProxyPairKey::Create(a.Value(), b.Value()));
    return true;
}

bool ProxyBroadPhase::RemoveIgnorePair(ProxyId a, ProxyId b)
{
    return m_IgnorePairs.erase(ProxyPairKey::Create(a.Value(), b.Value())) != 0u;
}

bool ProxyBroadPhase::IsPairIgnored(ProxyId a, ProxyId b) const
{
    return m_IgnorePairs.contains(ProxyPairKey::Create(a.Value(), b.Value()));
}

void ProxyBroadPhase::ComputePairs(std::vector<ProxyPair>& outPairs, bool includeStaticPairs) const
{
    outPairs.clear();
    std::unordered_set<ProxyPairKey, ProxyPairKeyHasher> emitted;
    GeneratePairs(
        includeStaticPairs,
        emitted,
        [](ProxyId, ProxyId) { return true; },
        [&](ProxyId a, ProxyId b, bool isTrigger)
        {
            if (a.Value() > b.Value())
            {
                std::swap(a, b);
            }
            outPairs.push_back(ProxyPair{ a, b, isTrigger });
        });
}

bool ProxyBroadPhase::PassesQueryFilter(uint32_t nodeIndex, const ProxyQueryFilter& filter) const
{
    const ProxyRecord& record = m_Records[nodeIndex];
    if ((record.Filter.Layer & filter.LayerMask) == 0u)
    {
        return false;
    }
    if (record.IsTrigger == true && filter.IncludeTriggers == false)
    {
        return false;
    }
    return record.Motion == ProxyMotion::Static ? filter.IncludeStatic : filter.IncludeDynamic;
}

void ProxyBroadPhase::Swap(ProxyBroadPhase& other) noexcept
{
    static_assert(std::is_nothrow_swappable_v<DynamicAABBTree>);
    std::swap(m_Tree, other.m_Tree);
    m_Records.swap(other.m_Records);
    // unordered_setの移動構築は実装によって確保を行うため、std::swapではなくメンバー関数で交換します。
    m_IgnorePairs.swap(other.m_IgnorePairs);
    std::swap(m_ProxyCount, other.m_ProxyCount);
    std::swap(m_BoundsPolicy, other.m_BoundsPolicy);
}

std::size_t ProxyBroadPhase::GetAllocatedBytes() const
{
    // unordered系のNodeの大きさは実装で異なるため、要素とPointer 2つ分として見積もります。
    return m_Tree.GetAllocatedBytes()
        + m_Records.capacity() * sizeof(ProxyRecord)
        + m_IgnorePairs.size() * (sizeof(ProxyPairKey) + 2u * sizeof(void*))
        + m_IgnorePairs.bucket_count() * sizeof(void*);
}

} // namespace Raven::ph
