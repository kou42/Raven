#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG03: 自己交差の「候補」となる面の組を列挙します。
// ここでは軸平行境界ボックス（AABB）の重なりだけを調べ、実際に交差するかは判定しません（偽陽性を含み、偽陰性はありません）。
// 厳密な交差判定は CG19（線分配置）・CG56（Mesh Boolean）で厳密述語を使って行います。
//
// 規約:
// - AABB は閉区間で、接するだけ（境界が一致）でも重なりとみなします。取りこぼしを防ぐためです。
// - 頂点を共有する面の組は、AABB が必ず重なるため既定では除外します。共有頂点があっても折れ曲がって交差する場合があるので、
//   それも調べる場合は m_IncludeFacesSharingVertex を true にしてください（m_SharedVertexCount で区別できます）。
// - 結果は (m_First, m_Second) の辞書式昇順、m_First < m_Second です。
// - 計算量は x 軸方向の掃引で O(F log F + K) です（K は x 区間が重なる面の組の数。細長い形状では F² に近づきます）。
namespace Raven::geometry
{
struct FaceCandidatePair
{
    FaceIndex m_First;
    FaceIndex m_Second;
    std::uint32_t m_SharedVertexCount = 0;
};

struct SelfIntersectionCandidateOptions
{
    bool m_IncludeFacesSharingVertex = false;
};

// positions の個数を頂点数として PolygonList を検証し（ValidatePolygonList と同じエラー）、座標の非有限値は NonFiniteInput です。
template<std::floating_point T, std::size_t N>
    requires(N == 2 || N == 3)
[[nodiscard]] GeometryResult<std::vector<FaceCandidatePair>> FindSelfIntersectionCandidates(
    std::span<const Raven::math::Vector<T, N>> positions, const PolygonList& polygons, const SelfIntersectionCandidateOptions& options = {});
}

#include "Raven/Geometry/Topology/SelfIntersectionCandidates.inl"
