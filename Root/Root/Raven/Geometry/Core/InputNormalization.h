#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG01: 点群入力の検証と正規化です。
//
// 規約:
// - 座標は Raven::math::Vector<T, N>（float / double）で、単位は変換しません。
// - 非有限値（NaN / ±∞）を 1 つでも含む入力は失敗です。黙って除外すると後続の点番号がずれ、呼び出し側の属性と対応しなくなるためです。
// - 重複点は「全成分が == で等しい」点です（-0 と +0 は等しい扱い）。許容値による近接点の統合はここでは行いません。
//   固定 epsilon による統合は位相を壊すことがあり、必要なら用途ごとに明示的に行う方針です（ロードマップ 3 章）。
// - 結果は入力順序だけで決まり（ハッシュ順や乱数に依存しない）、同じ入力に対して常に同じ出力になります。
//   一意な点の並びは「各点が最初に現れた順」です。
namespace Raven::geometry
{
template<std::floating_point T, std::size_t N>
struct AxisAlignedBounds
{
    Raven::math::Vector<T, N> m_Min{};
    Raven::math::Vector<T, N> m_Max{};
};

template<std::floating_point T, std::size_t N>
struct NormalizedPointSet
{
    // 重複を除いた点です。並びは各点の初出順です。
    std::vector<Raven::math::Vector<T, N>> m_Points;
    // 入力の各点が m_Points のどれになったかです（入力と同じ個数）。属性の付け替えに使います。
    std::vector<VertexIndex> m_InputToUnique;
    // m_Points の各点が最初に現れた入力上の位置です。
    std::vector<std::uint32_t> m_UniqueToInput;
    // 統合された（取り除かれた）入力点の数です。0 なら m_Completeness は Complete です。
    std::uint32_t m_DuplicateCount = 0;
    Completeness m_Completeness = Completeness::Complete;
    // 入力全体の軸平行境界ボックスです。入力が空ならゼロです。
    AxisAlignedBounds<T, N> m_Bounds;
};

// 全座標が有限か検証します。失敗時は NonFiniteInput（m_Element は最初の非有限な点の添字）、
// 点数が Index の上限以上なら CapacityExceeded です。空の入力は成功です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] GeometryResult<void> ValidateFinitePoints(std::span<const Raven::math::Vector<T, N>> points);

// 軸平行境界ボックスです。空の入力は EmptyInput、非有限値は NonFiniteInput です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] GeometryResult<AxisAlignedBounds<T, N>> ComputeBounds(std::span<const Raven::math::Vector<T, N>> points);

// 非有限値を拒否し、完全に一致する重複点を統合します。空の入力は空の結果（Complete）です。
// 計算量は O(n log n)（座標の辞書式ソート）です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] GeometryResult<NormalizedPointSet<T, N>> NormalizePoints(std::span<const Raven::math::Vector<T, N>> points);
}

#include "Raven/Geometry/Core/InputNormalization.inl"
