#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Raven/Physics/Collision/AABB.h"
#include "Raven/Physics/Collision/DynamicAABBTree.h"
#include "Raven/Physics/Collision/ProxyBroadPhase.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{
class Allocator;
class Scene;
}

namespace Raven::ph
{

struct BroadPhasePair
{
    Entity A{};
    Entity B{};
};

// ============================================================================
// CollisionIgnorePairKey
// ============================================================================
// EntityHandle::Value()を小さい順に並べた、順序非依存の衝突除外キーです。
// GenerationもValue()へ含まれるため、Entity Indexが再利用されても古い除外設定が
// 新しいEntityへ誤って引き継がれません。
using CollisionIgnorePairKey = ProxyPairKey;
using CollisionIgnorePairKeyHasher = ProxyPairKeyHasher;

// ============================================================================
// BroadPhase
// ============================================================================
// Scene内Colliderの追加・移動・削除をProxyへ同期するScene Adapterです。
// Treeの更新と候補の生成はSceneに依存しないProxyBroadPhaseが行い、ここでは
// Entity（世代を含むHandleの値）とProxyの対応、Entityで指定した衝突除外、計測だけを扱います。
//
// 候補を絞る条件は従来どおりです。Static同士の組も返し、Layer / Triggerでは絞りません。
// Static / Dynamicの判定とTriggerの扱いは、Narrow Phase以降とPhysicsWorldのQuery Filterが行います。
//
// 以前のSweep-and-PruneはComputePairs()ごとに全Colliderを収集・sortしていました。
// Dynamic TreeではFat AABB内の微小移動ならTree構造を変更せず、必要なLeafだけを
// 再挿入します。
class BroadPhase
{
public:
    // Broad Phase主処理:
    // Sceneとの同期後にFat AABB同士の候補ペアを収集し、Narrow Phaseへ渡す
    // 重複なしのPair列を生成します。
    //
    // 出力Containerは clear() / reserve() / push_back() / begin() / end() /
    // get_allocator() を満たすvector互換Containerを想定します。
    // 通常のstd::vectorでは標準heapを使用し、STLAllocatorAdapterを持つFrameVectorでは
    // Pair配列とBroadPhase内の一時Setを同じPhysics FrameAllocatorへ集約します。
    //
    // reserve()は前回StepのPair数を初期容量として使うために必要です。
    // Linear/FrameAllocatorではvector拡張前の古いbufferを個別回収しないため、
    // 事前reserveで再allocation回数とArena消費量の両方を抑えます。
    //
    // 重要:
    // この関数はSceneのメンバ関数を使用するため、定義はScene型が完全型になる
    // BroadPhase.inl側へ置きます。BroadPhase.hでは前方宣言だけに留め、
    // Scene.h <-> PhysicsWorld.h <-> BroadPhase.h の循環includeを避けます。
    template <class PairContainer>
    void ComputePairs(Scene& scene, PairContainer& outPairs);

    // ========================================================================
    // Collision Ignore Pair
    // ========================================================================
    // Jointで接続されたRagdoll Bodyなど、「形状は重なっても衝突応答させたくない」
    // Entityペアを登録します。A/Bの順序は問いません。
    void AddIgnorePair(Entity a, Entity b);
    void RemoveIgnorePair(Entity a, Entity b);
    void RemoveIgnorePairsForEntity(Entity entity);
    bool IsPairIgnored(Entity a, Entity b) const;
    void ClearIgnorePairs();

    // 直近のComputePairs()がSimulationへ返した候補Pairを保持します。
    // Debug描画のためにComputePairs()を再実行するとTreeの同期タイミングが変わるため、
    // OverlayはこのSnapshotを読み取ります。
    const std::vector<BroadPhasePair>& GetLastPairs() const { return m_LastPairs; }

    // ------------------------------------------------------------------------
    // QueryAABB
    // ------------------------------------------------------------------------
    // Dynamic TreeからqueryBoundsと重なる「候補Leaf」を列挙します。
    // Fat AABBを検索しているため、この段階ではfalse positiveを許容します。
    // PhysicsWorld側でtight AABB / 実Colliderを使って最終判定してください。
    template <class Callback>
    void QueryAABB(Scene& scene, const AABB& queryBounds, Callback&& callback);

    // ------------------------------------------------------------------------
    // RayCast
    // ------------------------------------------------------------------------
    // Dynamic TreeのFat AABBに対してRay traversalを行い、候補Leafだけを通知します。
    // callbackが返すfractionを縮めることで、より遠いBranchを早期枝刈りできます。
    template <class Callback>
    void RayCast(
        Scene& scene,
        const math::Vec3& origin,
        const math::Vec3& direction,
        float maxFraction,
        Callback&& callback);

    // 例外を出さずに全状態を交換します。復元の途中で失敗しないようにするために使います。
    void Swap(BroadPhase& other) noexcept;

    // 確保済みの領域の概算byte数です。
    std::size_t GetAllocatedBytes() const;

    const DynamicAABBTree& GetTree() const { return m_ProxyBroadPhase.GetTree(); }

private:
    static CollisionIgnorePairKey MakeIgnorePairKey(Entity a, Entity b);

    // 対象のSceneを決めます。別のSceneへ切り替わった場合は、Handleの値が同じ別のEntityへ
    // 古い対応と除外設定を引き継がないよう、すべて消してから切り替えます。
    void BindScene(const Scene* pScene);

    // Scene -> Dynamic AABB Treeの同期処理です。
    // ComputePairs()から呼ぶ場合はPhysics FrameAllocatorを渡し、同期用seen Setも
    // FlatHashSetの連続領域へ集約します。Query/RayCastなどAllocatorを持たない経路は
    // nullptrを渡し、従来のstd::unordered_setへフォールバックします。
    void Synchronize(Scene& scene, Allocator* temporaryAllocator);

private:
    // ColliderのAABBが非有限になった場合も従来と同じ候補を返すため、登録時の検査を行いません。
    ProxyBroadPhase m_ProxyBroadPhase{ ProxyBoundsPolicy::AllowInvalid };
    const Scene* m_pScene = nullptr;

    // EntityHandle::Value()から、TreeのNode番号（ProxyId::Index）への対応です。
    std::unordered_map<uint64_t, uint32_t> m_Proxies;
    std::unordered_map<uint64_t, math::Vec3> m_PreviousCenters;

    // Ignore PairはBroad Phase候補をNarrow Phaseへ渡す直前に適用します。
    // Tree自体からProxyを消す方式ではないため、RayCast / QueryAABBには影響しません。
    std::unordered_set<CollisionIgnorePairKey, CollisionIgnorePairKeyHasher> m_IgnorePairs;

    // Simulationで最後に生成されたPairの診断用Snapshotです。
    // FrameAllocatorのReset後もDebug Overlayから参照するため、ここは永続vectorです。
    std::vector<BroadPhasePair> m_LastPairs;
};

} // namespace Raven::ph