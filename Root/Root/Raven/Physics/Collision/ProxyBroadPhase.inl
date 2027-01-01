#pragma once

#include <utility>

namespace Raven::ph
{

template <class EmittedSet, class Accept, class Emit>
void ProxyBroadPhase::GeneratePairs(bool includeStaticPairs, EmittedSet& emitted, Accept&& accept, Emit&& emit) const
{
    // Pairの順序は接触を解く順序になり、計算結果に影響します。利用側の番号表の列挙順は複製すると
    // 変わり得るため、巻き戻した後も同じ結果になるよう、複製しても変わらないNode番号の順に調べます。
    // 番号の小さい順では、ThermalContactSceneの積んだ箱が落ち着くまでに一度離れるため、大きい順にします。
    for (uint32_t nodeIndex = static_cast<uint32_t>(m_Tree.GetNodes().size()); nodeIndex-- > 0u; )
    {
        if (m_Tree.IsProxy(nodeIndex) == false)
        {
            continue;
        }

        const ProxyRecord& record = m_Records[nodeIndex];
        const ProxyId id{ nodeIndex, record.Generation };

        // 自身のFat AABBで木を問合せ、重なり候補だけを抽出します。
        m_Tree.Query(m_Tree.GetFatAABB(nodeIndex),
            [&](uint64_t, uint32_t otherIndex) -> bool
            {
                if (otherIndex == nodeIndex)
                {
                    return true;
                }

                const ProxyRecord& otherRecord = m_Records[otherIndex];
                if (includeStaticPairs == false
                    && record.Motion == ProxyMotion::Static
                    && otherRecord.Motion == ProxyMotion::Static)
                {
                    return true;
                }
                if (record.Filter.Accepts(otherRecord.Filter) == false)
                {
                    return true;
                }

                const ProxyId otherId{ otherIndex, otherRecord.Generation };
                const ProxyPairKey key = ProxyPairKey::Create(id.Value(), otherId.Value());
                if (m_IgnorePairs.empty() == false && m_IgnorePairs.contains(key) == true)
                {
                    return true;
                }
                if (accept(id, otherId) == false)
                {
                    return true;
                }

                if (emitted.insert(key).second == true)
                {
                    emit(id, otherId, record.IsTrigger || otherRecord.IsTrigger);
                }
                return true;
            });
    }
}

template <class Callback>
void ProxyBroadPhase::QueryAABB(const AABB& queryBounds, const ProxyQueryFilter& filter, Callback&& callback) const
{
    m_Tree.Query(queryBounds,
        [&](uint64_t userValue, uint32_t nodeIndex) -> bool
        {
            if (PassesQueryFilter(nodeIndex, filter) == false)
            {
                return true;
            }
            return callback(ProxyId{ nodeIndex, m_Records[nodeIndex].Generation }, userValue);
        });
}

template <class Callback>
void ProxyBroadPhase::RayCast(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const ProxyQueryFilter& filter,
    Callback&& callback) const
{
    m_Tree.RayCast(
        origin,
        direction,
        maxFraction,
        [&](uint64_t userValue,
            uint32_t nodeIndex,
            float fraction,
            const math::Vec3& normal,
            float currentMaxFraction) -> float
        {
            if (PassesQueryFilter(nodeIndex, filter) == false)
            {
                // 対象外の登録は無視し、現在の最短距離制約をそのまま維持します。
                return currentMaxFraction;
            }
            return callback(
                ProxyId{ nodeIndex, m_Records[nodeIndex].Generation },
                userValue,
                fraction,
                normal,
                currentMaxFraction);
        });
}

} // namespace Raven::ph
