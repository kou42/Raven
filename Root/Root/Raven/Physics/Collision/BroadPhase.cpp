#include "Raven/Physics/Collision/BroadPhase.h"

#include "Raven/Core/Containers/FlatHashSet.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Scene/Scene.h"

#include <type_traits>
#include <utility>

namespace Raven::ph
{
namespace
{
// std::unordered_setとFlatHashSetではfind()の戻り値が異なるため、
// Synchronize本体から実装差を隠す小さなAdapterを用意します。
bool ContainsSeen(const FlatHashSet<uint64_t>& seen, uint64_t entityValue)
{
    return seen.contains(entityValue);
}

template<typename SetType>
bool ContainsSeen(const SetType& seen, uint64_t entityValue)
{
    return seen.find(entityValue) != seen.end();
}
} // namespace

void BroadPhase::Swap(BroadPhase& other) noexcept
{
    m_ProxyBroadPhase.Swap(other.m_ProxyBroadPhase);
    std::swap(m_pScene, other.m_pScene);
    // unordered_mapの移動構築は実装によって確保を行うため、std::swapではなくメンバー関数で交換します。
    m_Proxies.swap(other.m_Proxies);
    m_PreviousCenters.swap(other.m_PreviousCenters);
    m_IgnorePairs.swap(other.m_IgnorePairs);
    m_LastPairs.swap(other.m_LastPairs);
}

std::size_t BroadPhase::GetAllocatedBytes() const
{
    // unordered系のNodeの大きさは実装で異なるため、要素とPointer 2つ分として見積もります。
    const auto estimate = [](const auto& container)
    {
        using ValueType = typename std::remove_cvref_t<decltype(container)>::value_type;
        return container.size() * (sizeof(ValueType) + 2u * sizeof(void*))
            + container.bucket_count() * sizeof(void*);
    };
    return m_ProxyBroadPhase.GetAllocatedBytes() + estimate(m_Proxies) + estimate(m_PreviousCenters)
        + estimate(m_IgnorePairs) + m_LastPairs.capacity() * sizeof(BroadPhasePair);
}

CollisionIgnorePairKey BroadPhase::MakeIgnorePairKey(Entity a, Entity b)
{
    return CollisionIgnorePairKey::Create(a.GetValue(), b.GetValue());
}

void BroadPhase::BindScene(const Scene* pScene)
{
    if (m_pScene == pScene)
    {
        return;
    }

    if (m_pScene != nullptr)
    {
        m_ProxyBroadPhase.Clear();
        m_Proxies.clear();
        m_PreviousCenters.clear();
        m_IgnorePairs.clear();
        m_LastPairs.clear();
    }
    m_pScene = pScene;
}

void BroadPhase::AddIgnorePair(Entity a, Entity b)
{
    // 同一Entity同士や無効Handleは衝突候補として意味を持たないため登録しません。
    // EntityHandle::Value()にはGenerationも含まれるため、Index再利用にも安全です。
    if (static_cast<bool>(a) == false
        || static_cast<bool>(b) == false
        || a.GetValue() == b.GetValue())
    {
        return;
    }

    BindScene(a.GetScene());
    m_IgnorePairs.insert(MakeIgnorePairKey(a, b));
}

void BroadPhase::RemoveIgnorePair(Entity a, Entity b)
{
    if (static_cast<bool>(a) == false || static_cast<bool>(b) == false)
    {
        return;
    }

    m_IgnorePairs.erase(MakeIgnorePairKey(a, b));
}

void BroadPhase::RemoveIgnorePairsForEntity(Entity entity)
{
    if (static_cast<bool>(entity) == false)
    {
        return;
    }

    const uint64_t entityValue = entity.GetValue();
    for (auto iterator = m_IgnorePairs.begin(); iterator != m_IgnorePairs.end(); )
    {
        if (iterator->A == entityValue || iterator->B == entityValue)
        {
            iterator = m_IgnorePairs.erase(iterator);
            continue;
        }

        ++iterator;
    }
}

bool BroadPhase::IsPairIgnored(Entity a, Entity b) const
{
    if (static_cast<bool>(a) == false || static_cast<bool>(b) == false)
    {
        return false;
    }

    return m_IgnorePairs.find(MakeIgnorePairKey(a, b)) != m_IgnorePairs.end();
}

void BroadPhase::ClearIgnorePairs()
{
    m_IgnorePairs.clear();
}

void BroadPhase::Synchronize(Scene& scene, Allocator* temporaryAllocator)
{
    // ========================================================================
    // Synchronize Call Counter
    // ========================================================================
    // ComputePairs / QueryAABB / RayCastはそれぞれ同期を要求できます。
    // 同じApplication frame内で何度呼ばれているかを観測し、Allocator最適化後に
    // 「同期そのものの重複実行」を削減する価値があるか判断できるようにします。
    CPUProfiler::Get().AddCounter("Physics.BroadPhase.SynchronizeCallCount", 1.0);

    BindScene(&scene);

    // 実際のScene同期処理はSet実装に依存しないようlambdaへまとめます。
    // FrameAllocator経路ではFlatHashSet、Allocatorを持たないQuery系では
    // 従来どおりstd::unordered_setを使用します。
    const auto synchronizeWithSeen =
        [&](auto& seen)
        {
            for (auto [entity, transform, collider]
                : scene.View<TransformComponent, ColliderComponent>())
            {
                AABB tightBounds{};
                if (ComputeColliderAABB(transform, collider, tightBounds) == false)
                {
                    continue;
                }

                const uint64_t entityValue = entity.GetValue();
                seen.insert(entityValue);

                const auto found = m_Proxies.find(entityValue);
                if (found == m_Proxies.end())
                {
                    // 新規Entityはプロキシ作成。次フレームの移動量計算用に中心も保存します。
                    ProxyDescription description{};
                    description.Bounds = tightBounds;
                    description.UserValue = entityValue;
                    const ProxyId proxy = m_ProxyBroadPhase.CreateProxy(description);
                    m_Proxies.emplace(entityValue, proxy.Index);
                    m_PreviousCenters[entityValue] = tightBounds.GetCenter();
                    continue;
                }

                const math::Vec3 center = tightBounds.GetCenter();
                const math::Vec3 previousCenter = m_PreviousCenters[entityValue];
                const math::Vec3 displacement = center - previousCenter;

                // 既存Entityはtight AABBと移動量で更新。Fat AABB内ならTree再挿入は省略されます。
                m_ProxyBroadPhase.UpdateProxy(
                    m_ProxyBroadPhase.GetProxyId(found->second),
                    tightBounds,
                    displacement);
                m_PreviousCenters[entityValue] = center;
            }

            // Sceneから消えたEntityのプロキシを破棄し、孤立ノードを残さないようにします。
            // 破棄の順序はTreeの形と空きNodeの順序を決めます。m_Proxiesの列挙順は複製すると変わり得るため、
            // 複製しても変わらないNode番号の順に処理します。DestroyProxyはNodeの追加と番号の変更をしません。
            for (uint32_t nodeIndex = 0u; nodeIndex < GetTree().GetNodes().size(); ++nodeIndex)
            {
                const ProxyId proxyId = m_ProxyBroadPhase.GetProxyId(nodeIndex);
                if (proxyId.IsValid() == false)
                {
                    continue;
                }

                const uint64_t entityValue = m_ProxyBroadPhase.GetUserValue(proxyId);
                if (ContainsSeen(seen, entityValue) == true)
                {
                    continue;
                }

                m_ProxyBroadPhase.DestroyProxy(proxyId);
                m_PreviousCenters.erase(entityValue);
                m_Proxies.erase(entityValue);
            }
        };

    std::size_t seenCount = 0;
    std::size_t seenStorageCapacity = 0;

    if (temporaryAllocator != nullptr)
    {
        // ====================================================================
        // Physics FrameAllocator Path
        // ====================================================================
        // m_Proxies.size()は直前同期時のCollider数なので、次回のseen要素数の予測値として
        // 利用します。大きなScene変化がなければSlot配列を1 allocationで確保できます。
        FlatHashSet<uint64_t> seen(*temporaryAllocator);
        const std::size_t previousProxyCount = m_Proxies.size();
        if (previousProxyCount > 0)
        {
            seen.reserve(previousProxyCount);
        }

        synchronizeWithSeen(seen);
        seenCount = seen.size();
        seenStorageCapacity = seen.capacity();
    }
    else
    {
        // QueryAABB / RayCastなど、Physics FrameAllocatorを明示的に受け取らない経路は
        // 互換性を優先して従来の標準Setを使用します。
        std::unordered_set<uint64_t> seen;
        const std::size_t previousProxyCount = m_Proxies.size();
        if (previousProxyCount > 0)
        {
            seen.reserve(previousProxyCount);
        }

        synchronizeWithSeen(seen);
        seenCount = seen.size();
        seenStorageCapacity = seen.bucket_count();
    }

    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.SynchronizeSeenCount",
        static_cast<double>(seenCount));
    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.SynchronizeSeenStorageCapacity",
        static_cast<double>(seenStorageCapacity));

    // Entity破棄後にIgnore Pairだけが残り続けないよう、Generation込みHandleで生存確認します。
    for (auto iterator = m_IgnorePairs.begin(); iterator != m_IgnorePairs.end(); )
    {
        const bool aliveA = scene.IsEntityAlive(EntityHandle::FromValue(iterator->A));
        const bool aliveB = scene.IsEntityAlive(EntityHandle::FromValue(iterator->B));
        if (aliveA == false || aliveB == false)
        {
            iterator = m_IgnorePairs.erase(iterator);
            continue;
        }

        ++iterator;
    }
}

} // namespace Raven::ph