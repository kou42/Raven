#pragma once
#include <compare>
#include <cstdint>
#include <limits>

// Computational Geometry ロードマップ CG01: 頂点・辺・面などの要素を指す型付き Index と、世代付き Handle です。
//
// 規約:
// - Index は配列上の位置（32 ビット符号なし整数）です。種類ごとに別の型にして、頂点番号を面番号として渡すような取り違えを
//   コンパイル時に防ぎます。値の比較・並べ替えはできますが、算術演算は意図的に提供しません。
// - 無効値は InvalidValue（UINT32_MAX）です。既定構築した Index は無効です。境界の半辺の「面なし」なども無効値で表します。
// - 要素数の上限は InvalidValue - 1 個です。これを超える入力は構築関数が GeometryStatus::CapacityExceeded で失敗します。
// - Index は「その配列が変更されない間だけ」有効です。削除・再利用のある構造（QuadEdgeMesh）では世代付きの Handle を使い、
//   削除後に古い Handle を使った参照を検出します。ポインタの安定性は仮定しません（要素は std::vector に格納され、追加で再配置され得ます）。
namespace Raven::geometry
{
template<class TTag>
struct Index
{
    static constexpr std::uint32_t InvalidValue = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t m_Value = InvalidValue;

    constexpr Index() noexcept = default;
    constexpr explicit Index(std::uint32_t value) noexcept : m_Value(value) {}

    [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Value != InvalidValue; }
    [[nodiscard]] static constexpr Index Invalid() noexcept { return Index{}; }

    friend constexpr auto operator<=>(const Index&, const Index&) noexcept = default;
};

struct VertexTag;
struct HalfEdgeTag;
struct EdgeTag;
struct FaceTag;

using VertexIndex = Index<VertexTag>;
using HalfEdgeIndex = Index<HalfEdgeTag>;
using EdgeIndex = Index<EdgeTag>;
using FaceIndex = Index<FaceTag>;

// 削除と再利用がある配列の要素を指す Handle です。m_Generation はスロットが解放されるたびに増え、
// 解放前に作られた Handle は世代が一致しなくなるため、所有側の Resolve / IsAlive で無効と判定できます。
template<class TTag>
struct Handle
{
    Index<TTag> m_Index;
    std::uint32_t m_Generation = 0;

    [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Index.IsValid(); }

    friend constexpr auto operator<=>(const Handle&, const Handle&) noexcept = default;
};
}
