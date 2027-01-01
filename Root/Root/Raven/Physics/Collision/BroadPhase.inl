#pragma once

#include "Raven/Core/Containers/FlatHashSet.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Core/Memory/STLAllocatorAdapter.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
namespace detail
{
// ============================================================================
// Raven Allocator Detection
// ============================================================================
// ComputePairs()は通常のstd::vectorとFrameVectorの両方を受け取れるAPIを維持します。
// STLAllocatorAdapterを使うContainerだけBacking Allocatorを取得し、それ以外の標準Allocatorでは
// nullptrを返して従来どおり通常heapの一時Setへフォールバックします。
template <typename T>
Allocator* GetRavenAllocator(const STLAllocatorAdapter<T>& allocator)
{
    return allocator.GetAllocator();
}

template <typename AllocatorType>
Allocator* GetRavenAllocator(const AllocatorType& allocator)
{
    static_cast<void>(allocator);
    return nullptr;
}
} // namespace detail

template <class PairContainer>
void BroadPhase::ComputePairs(Scene& scene, PairContainer& outPairs)
{
    // Pair出力とBroadPhase内部の一時Setで同じBacking Allocatorを共有します。
    // FrameVector経路ではPhysics FrameAllocatorが返り、通常vectorではnullptrになります。
    Allocator* temporaryAllocator = detail::GetRavenAllocator(outPairs.get_allocator());
    Synchronize(scene, temporaryAllocator);
    outPairs.clear();

    // ========================================================================
    // Previous Pair Count Reserve
    // ========================================================================
    // BroadPhase Pair数は隣接Frameで急変しないことが多いため、直前StepのPair数を
    // 次Stepの初期容量として利用します。
    //
    // FrameAllocatorではvectorがcapacity拡張するたびに新しい領域をArenaから確保し、
    // 古い領域はResetFrame()まで残ります。そのためreserve()で最初から近い容量を確保すると、
    // AllocationCountだけでなくUsedBytes / PeakBytesの増加も抑えられます。
    const std::size_t previousPairCount = m_LastPairs.size();
    if (previousPairCount > 0)
    {
        outPairs.reserve(previousPairCount);
    }

    // ========================================================================
    // Pair Generation
    // ========================================================================
    // 重複除去Setの実装だけを切り替えられるよう、Tree走査処理はlambdaへまとめます。
    // FrameAllocator経路ではFlatHashSetを使い、Slot配列を1つの連続領域として確保します。
    // 通常std::vector経路は互換性維持のためstd::unordered_setへフォールバックします。
    const auto generatePairs =
        [&](auto& emitted)
        {
            // 従来と同じ候補集合を返すため、Static同士の組も含めます。
            m_ProxyBroadPhase.GeneratePairs(
                true,
                emitted,
                [&](ProxyId proxyA, ProxyId proxyB) -> bool
                {
                    const EntityHandle handleA = EntityHandle::FromValue(m_ProxyBroadPhase.GetUserValue(proxyA));
                    const EntityHandle handleB = EntityHandle::FromValue(m_ProxyBroadPhase.GetUserValue(proxyB));
                    if (scene.IsEntityAlive(handleA) == false || scene.IsEntityAlive(handleB) == false)
                    {
                        return false;
                    }

                    // ============================================================
                    // Collision Ignore Pair Filter
                    // ============================================================
                    // Joint接続されたRagdoll BodyなどはAABBが重なりやすいですが、
                    // Narrow Phaseへ渡す前にここで除外します。
                    // Tree Proxy自体は維持するため、RayCast / QueryAABBでは通常通り検索できます。
                    return m_IgnorePairs.empty() == true
                        || m_IgnorePairs.contains(
                            CollisionIgnorePairKey::Create(handleA.Value(), handleB.Value())) == false;
                },
                [&](ProxyId proxyA, ProxyId proxyB, bool)
                {
                    // 組の中の順序は、従来どおりEntityHandleの値の小さい側をAにします。
                    Entity a(EntityHandle::FromValue(m_ProxyBroadPhase.GetUserValue(proxyA)), &scene);
                    Entity b(EntityHandle::FromValue(m_ProxyBroadPhase.GetUserValue(proxyB)), &scene);
                    if (a.GetValue() > b.GetValue())
                    {
                        std::swap(a, b);
                    }
                    outPairs.push_back(BroadPhasePair{ a, b });
                });
        };

    std::size_t emittedCount = 0;
    std::size_t emittedStorageCapacity = 0;

    if (temporaryAllocator != nullptr)
    {
        // ====================================================================
        // FrameAllocator Path: FlatHashSet
        // ====================================================================
        // std::unordered_setではbucket配列とは別に要素ごとのNode allocationが発生していました。
        // FlatHashSetはOpen AddressingでKeyをSlot配列へ直接格納するため、reserve()が十分なら
        // 重複除去Set全体を1 allocationで構築できます。
        FlatHashSet<CollisionIgnorePairKey, CollisionIgnorePairKeyHasher> emitted(
            *temporaryAllocator);

        if (previousPairCount > 0)
        {
            emitted.reserve(previousPairCount);
        }

        generatePairs(emitted);
        emittedCount = emitted.size();
        emittedStorageCapacity = emitted.capacity();
    }
    else
    {
        // Raven Allocatorを持たない呼び出し側は従来どおり標準Setを使用します。
        std::unordered_set<CollisionIgnorePairKey, CollisionIgnorePairKeyHasher> emitted;

        if (previousPairCount > 0)
        {
            emitted.reserve(previousPairCount);
        }

        generatePairs(emitted);
        emittedCount = emitted.size();
        emittedStorageCapacity = emitted.bucket_count();
    }

    // Pair数と重複除去Setの状態をAllocator Counterと同じProfiler frameへ登録します。
    // EmittedStorageCapacityはFrameAllocator経路ではFlatHashSetのSlot数、fallback経路では
    // std::unordered_setのbucket数です。主用途であるPhysics FrameAllocator経路では、
    // AllocationCount / UsedBytesと合わせて連続Slot化の効果を確認できます。
    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.PairCount",
        static_cast<double>(outPairs.size()));
    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.ReservedPairCount",
        static_cast<double>(previousPairCount));
    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.EmittedCount",
        static_cast<double>(emittedCount));
    CPUProfiler::Get().AddCounter(
        "Physics.BroadPhase.EmittedStorageCapacity",
        static_cast<double>(emittedStorageCapacity));

    // 重要:
    // Debug RendererはBroad Phaseを再実行せず、このSnapshotを表示します。
    // FrameAllocator由来のoutPairsはResetFrame()後に無効になるため、診断用Snapshotだけは
    // 通常vectorへコピーしてPhysics Step後も安全に参照できる寿命を確保します。
    m_LastPairs.assign(outPairs.begin(), outPairs.end());
}

template <class Callback>
void BroadPhase::QueryAABB(Scene& scene, const AABB& queryBounds, Callback&& callback)
{
    // Query前にScene同期を必ず実行し、古いProxy状態での取りこぼしを防ぎます。
    // このAPIはPhysicsWorldのFrameAllocatorを引数で受け取らないため、同期用Setは
    // 現段階では標準Allocatorへフォールバックします。呼び出し頻度はProfiler Counterで観測します。
    Synchronize(scene, nullptr);
    m_ProxyBroadPhase.QueryAABB(queryBounds, ProxyQueryFilter{},
        [&](ProxyId proxyId, uint64_t entityValue) -> bool
        {
            const Entity entity(EntityHandle::FromValue(entityValue), &scene);
            if (scene.IsEntityAlive(entity) == false)
            {
                // 破棄済みEntityは結果に含めず探索だけ継続します。
                return true;
            }
            return callback(entity, proxyId.Index);
        });
}

template <class Callback>
void BroadPhase::RayCast(
    Scene& scene,
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    Callback&& callback)
{
    // RayCastでも同期を先に行い、AABB Treeの状態とScene実体を一致させます。
    // QueryAABBと同様、現段階では同期用Setは標準Allocator経路です。
    Synchronize(scene, nullptr);
    m_ProxyBroadPhase.RayCast(
        origin,
        direction,
        maxFraction,
        ProxyQueryFilter{},
        [&](ProxyId proxyId,
            uint64_t entityValue,
            float fraction,
            const math::Vec3& normal,
            float currentMaxFraction) -> float
        {
            const Entity entity(EntityHandle::FromValue(entityValue), &scene);
            if (scene.IsEntityAlive(entity) == false)
            {
                // 無効Entityは無視し、現在の最短距離制約をそのまま維持します。
                return currentMaxFraction;
            }

            // callbackの戻り値で探索上限距離を更新し、早期枝刈りに利用します。
            return callback(
                entity,
                proxyId.Index,
                fraction,
                normal,
                currentMaxFraction);
        });
}

} // namespace Raven::ph