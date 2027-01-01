#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>

#include "Raven/Physics/Collision/Geometry/AABBGeometry.h"

namespace Raven::ph
{

// ============================================================================
// ProxyId
// ============================================================================
// ProxyBroadPhaseへ登録した形状を指す番号です。Scene Entityとは無関係です。
// IndexはTreeのNode番号で、削除後に別の登録へ再利用されます。Generationは削除のたびに進むため、
// 削除前に受け取ったIDは、同じIndexが再利用されても無効と判定できます。
// IDは発行したProxyBroadPhaseの中だけで意味を持ちます。
struct ProxyId
{
    static constexpr uint32_t InvalidIndex = std::numeric_limits<uint32_t>::max();

    uint32_t Index = InvalidIndex;
    uint32_t Generation = 0;

    // 値の形式だけの確認です。登録中かどうかはProxyBroadPhase::IsAlive()で確認します。
    constexpr bool IsValid() const
    {
        return Index != InvalidIndex && Generation != 0;
    }

    constexpr uint64_t Value() const
    {
        return (static_cast<uint64_t>(Generation) << 32u) | Index;
    }

    constexpr bool operator==(const ProxyId& other) const
    {
        return Index == other.Index && Generation == other.Generation;
    }
};

// 動かない形状か、動く形状かの分類です。Kinematicは動くためDynamicとして登録します。
enum class ProxyMotion : uint8_t
{
    Static,
    Dynamic
};

// 衝突候補にする相手をbitで選びます。両方のMaskが相手のLayerを含む場合だけ候補になります。
struct ProxyFilter
{
    uint32_t Layer = 1u;
    uint32_t Mask = std::numeric_limits<uint32_t>::max();

    constexpr bool Accepts(const ProxyFilter& other) const
    {
        return (Mask & other.Layer) != 0u && (other.Mask & Layer) != 0u;
    }
};

// 登録内容です。UserValueは利用側の番号（Scene AdapterではEntityHandleの値）で、解釈せずに返します。
struct ProxyDescription
{
    AABB Bounds{};
    uint64_t UserValue = 0;
    ProxyMotion Motion = ProxyMotion::Dynamic;
    ProxyFilter Filter{};
    bool IsTrigger = false;
};

// Ray / AABB Queryの対象を絞る条件です。既定値は全登録を対象にします。
struct ProxyQueryFilter
{
    uint32_t LayerMask = std::numeric_limits<uint32_t>::max();
    bool IncludeStatic = true;
    bool IncludeDynamic = true;
    bool IncludeTriggers = true;
};

// 衝突候補の組です。AはBよりValue()が小さい側です。
// IsTriggerは、どちらか片方でもTriggerとして登録されていればtrueです。
struct ProxyPair
{
    ProxyId A{};
    ProxyId B{};
    bool IsTrigger = false;
};

// ============================================================================
// ProxyPairKey
// ============================================================================
// 世代を含む64bit値を小さい順に並べた、順序非依存の組のキーです。
// 世代もキーへ含まれるため、Indexが再利用されても古い除外設定が
// 新しい登録へ誤って引き継がれません。
struct ProxyPairKey
{
    uint64_t A = 0;
    uint64_t B = 0;

    static constexpr ProxyPairKey Create(uint64_t a, uint64_t b)
    {
        return a <= b ? ProxyPairKey{ a, b } : ProxyPairKey{ b, a };
    }

    bool operator==(const ProxyPairKey& rhs) const
    {
        return A == rhs.A && B == rhs.B;
    }
};

struct ProxyPairKeyHasher
{
    std::size_t operator()(const ProxyPairKey& key) const noexcept
    {
        std::size_t seed = std::hash<uint64_t>{}(key.A);
        seed ^= std::hash<uint64_t>{}(key.B)
            + static_cast<std::size_t>(0x9e3779b97f4a7c15ull)
            + (seed << 6) + (seed >> 2);
        return seed;
    }
};

} // namespace Raven::ph
