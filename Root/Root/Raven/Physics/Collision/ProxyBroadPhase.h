#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <vector>

#include "Raven/Physics/Collision/CollisionProxy.h"
#include "Raven/Physics/Collision/DynamicAABBTree.h"

namespace Raven::ph
{

// 登録するAABBの検査方法です。
enum class ProxyBoundsPolicy : uint8_t
{
    // 非有限値やMin > Maxを含むAABBを拒否します。
    RequireValid,
    // 検査せずに登録します。従来のScene Adapterと同じ候補を返すために使います。
    AllowInvalid
};

// ============================================================================
// ProxyBroadPhase
// ============================================================================
// Sceneを使わずに、登録したAABBから衝突候補の組・Ray候補・範囲Query候補を求めます。
// Treeの更新と組の生成は、従来のBroadPhaseと同じDynamicAABBTreeと走査順を使います。
//
// Tree内のAABBは登録値より広いFat AABBです。返す結果は候補であり、実形状では離れている場合があります。
// 1つのインスタンスを複数Threadから同時に更新することはできません。更新がない間の読み取りは同時に行えます。
// QueryやRayのcallback、組の生成のacceptとemitの中では、このインスタンスを更新しないでください。
// 複製すると世代も同じ値になるため、複製元と複製先のIDは区別できません。
class ProxyBroadPhase
{
public:
    explicit ProxyBroadPhase(ProxyBoundsPolicy boundsPolicy = ProxyBoundsPolicy::RequireValid);

    // 検査で拒否した場合は、IsValid()がfalseのIDを返し、状態を変更しません。
    ProxyId CreateProxy(const ProxyDescription& description);

    // displacementは前回からの移動量で、Fat AABBを移動方向へ広げるために使います。
    // 失効したIDと、検査で拒否したAABBではfalseを返し、状態を変更しません。
    bool UpdateProxy(ProxyId id, const AABB& bounds, const math::Vec3& displacement = math::Vec3{});

    // 分類・Filter・Triggerだけを変更します。失効したIDではfalseを返します。
    bool SetProxyMotion(ProxyId id, ProxyMotion motion);
    bool SetProxyFilter(ProxyId id, const ProxyFilter& filter);
    bool SetProxyTrigger(ProxyId id, bool isTrigger);

    // 登録と、そのIDを含む除外設定を消します。失効したIDではfalseを返します。
    bool DestroyProxy(ProxyId id);

    // 全登録と全除外設定を消します。世代は進めたまま残すため、以前のIDは失効します。
    void Clear();

    bool IsAlive(ProxyId id) const;
    std::size_t GetProxyCount() const { return m_ProxyCount; }

    // TreeのNode番号から、登録中のIDを求めます。登録中のProxyを指さない番号では無効なIDを返します。
    ProxyId GetProxyId(uint32_t nodeIndex) const;

    // idが登録中であることが前提です。
    uint64_t GetUserValue(ProxyId id) const;
    const AABB& GetFatAABB(ProxyId id) const;

    // 候補の組から除外します。順序は問いません。Ray / AABB Queryには影響しません。
    // 失効したIDまたは同じIDの組ではfalseを返します。
    bool AddIgnorePair(ProxyId a, ProxyId b);
    bool RemoveIgnorePair(ProxyId a, ProxyId b);
    bool IsPairIgnored(ProxyId a, ProxyId b) const;

    // Fat AABBが重なる組を重複なしで求めます。outPairsは最初に空にします。
    // 順序はTreeのNode番号の大きい順の走査で決まり、同じ操作列からは同じ順序になります。
    // includeStaticPairsがfalseなら、両方がStaticの組を除きます。
    void ComputePairs(std::vector<ProxyPair>& outPairs, bool includeStaticPairs = false) const;

    // 組の生成本体です。重複除去に使うSetと、追加の採否、受け取り方を呼び出し側が選べます。
    //   emitted : ProxyPairKeyを格納し、insert(key).secondが新規追加を表すSet
    //   accept(ProxyId a, ProxyId b) -> bool : falseの組を除外します（見つかるたびに呼びます）
    //   emit(ProxyId a, ProxyId b, bool isTrigger) : 新しい組ごとに1回呼びます
    // aは走査中の登録、bは見つかった相手で、値の大小順とは限りません。
    template <class EmittedSet, class Accept, class Emit>
    void GeneratePairs(bool includeStaticPairs, EmittedSet& emitted, Accept&& accept, Emit&& emit) const;

    // queryBoundsとFat AABBが重なる登録を列挙します。
    // callback(ProxyId, uint64_t userValue) -> bool がfalseを返すと終了します。
    template <class Callback>
    void QueryAABB(const AABB& queryBounds, const ProxyQueryFilter& filter, Callback&& callback) const;

    // RayとFat AABBが交わる登録を列挙します。
    // callback(ProxyId, uint64_t userValue, float fraction, const Vec3& normal, float currentMax) -> float
    // は次の探索上限を返します。意味はDynamicAABBTree::RayCast()と同じです。
    template <class Callback>
    void RayCast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        float maxFraction,
        const ProxyQueryFilter& filter,
        Callback&& callback) const;

    // 例外を出さずに全状態を交換します。
    void Swap(ProxyBroadPhase& other) noexcept;

    // 確保済みの領域の概算byte数です。
    std::size_t GetAllocatedBytes() const;

    const DynamicAABBTree& GetTree() const { return m_Tree; }

private:
    // Node番号と同じ添字に置く、登録ごとの情報です。
    // Treeの探索結果から、別の番号表を引かずに直接読めます。
    struct ProxyRecord
    {
        uint32_t Generation = 1;
        ProxyFilter Filter{};
        ProxyMotion Motion = ProxyMotion::Dynamic;
        bool IsTrigger = false;
    };

    bool IsAcceptableBounds(const AABB& bounds) const;
    bool PassesQueryFilter(uint32_t nodeIndex, const ProxyQueryFilter& filter) const;

private:
    DynamicAABBTree m_Tree;
    std::vector<ProxyRecord> m_Records;
    std::unordered_set<ProxyPairKey, ProxyPairKeyHasher> m_IgnorePairs;
    std::size_t m_ProxyCount = 0;
    ProxyBoundsPolicy m_BoundsPolicy = ProxyBoundsPolicy::RequireValid;
};

} // namespace Raven::ph

#include "Raven/Physics/Collision/ProxyBroadPhase.inl"
