#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Geometry/Core/PolygonList.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG06: 凸多角形の半平面クリッピングと、凸多面体の平面による切断です。
// 2D は Sutherland–Hodgman（I. E. Sutherland, G. W. Hodgman, "Reentrant Polygon Clipping", CACM 17(1), 1974）、
// 3D は同じ考え方を面ごとに適用し、切り口に cap 面を生成します。
//
// 規約:
// - 半平面・平面は点で定義します（2D は直線上の 2 点、3D は平面上の 3 点）。各頂点がどちら側にあるかは厳密な Orient2D / Orient3D で
//   判定し、固定 epsilon は使いません。平面上（Orient = 0）の頂点は残る側に含め、そのまま出力します（重複頂点を作らない）。
// - 新しい交点の座標だけは近似値（double で計算し T へ丸め）です。そのため出力の頂点は平面からわずかにずれ得ます。
//   どの頂点・面が残るか（組合せ）は厳密な判定だけで決まります。
// - 入力は凸であることが前提で、凸性は検査しません。凸でない入力では 3D の cap が 1 つの輪にならず BrokenConnectivity になることがあります。
// - 2D の残る側は直線 start → end の左側（Orient2D(start, end, p) >= 0）です。
// - 3D の残る側は Orient3D(a, b, c, p) <= 0 の側です。すなわち (a, b, c) が反時計回りに見える側（法線側）を切り落とします。
//   cap 面の法線は切り落とした側を向き（外向き）、cap は外側から見て反時計回りです。
namespace Raven::geometry
{
// 凸多角形（反時計回り）を半平面で切り取ります。入力が 3 頂点未満なら DegenerateElement、start と end が一致すれば InvalidArgument、
// 非有限値は NonFiniteInput です。結果の面積が 0（頂点・辺で接するだけ、または全体が外側）なら空の頂点列を返します。
// 結果の頂点は入力の巡回順を保ち、連続する完全一致の重複頂点は 1 つにまとめます。
template<std::floating_point T>
[[nodiscard]] GeometryResult<std::vector<Raven::math::Vector<T, 2>>> ClipConvexPolygonByHalfPlane(
    std::span<const Raven::math::Vector<T, 2>> polygon, const Raven::math::Vector<T, 2>& lineStart, const Raven::math::Vector<T, 2>& lineEnd);

// 凸多角形を凸多角形 clipper（反時計回り）の内側で切り取ります（clipper の各辺の左側の半平面で順に切ります）。
// clipper が 3 頂点未満または面積 0 なら DegenerateElement です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<std::vector<Raven::math::Vector<T, 2>>> ClipConvexPolygonByConvexPolygon(
    std::span<const Raven::math::Vector<T, 2>> polygon, std::span<const Raven::math::Vector<T, 2>> clipper);

// 凸多面体です。面は外側から見て反時計回り（外向き）です。
template<std::floating_point T>
struct ConvexPolyhedron
{
    std::vector<Raven::math::Vector<T, 3>> m_Vertices;
    PolygonList m_Faces;
};

// cap 面の出所を表す値です（FaceSource に入ります）。
inline constexpr std::uint32_t CapFaceSource = FaceIndex::InvalidValue;

template<std::floating_point T>
struct ConvexPolyhedronClipResult
{
    // 残った凸多面体です。全体が切り落とされた場合（体積 0 で接するだけの場合を含む）は頂点・面とも空です。
    ConvexPolyhedron<T> m_Polyhedron;
    // 出力の各面の出所: 入力の面番号、または CapFaceSource（切り口）です。破片の面 ID の引き継ぎに使います。
    std::vector<std::uint32_t> m_FaceSource;
    // 出力の各頂点の出所: 入力の頂点番号、または新しく作った交点なら無効値です。
    std::vector<std::uint32_t> m_VertexSource;
    // 平面が多面体を横切り、実際に切断された（cap を作った）場合に true です。
    bool m_HasCap = false;
};

// 凸多面体を平面 (a, b, c) で切断し、Orient3D(a, b, c, p) <= 0 の側を残します。
// 失敗: 頂点・平面の点の非有限値は NonFiniteInput、a, b, c が同一直線上なら DegenerateElement、面の検証は ValidatePolygonList と同じ、
// cap 辺が 1 つの単純な輪にならなければ BrokenConnectivity（入力が凸でない場合など）。
// 入力全体（面に使われる頂点）が残る側にあれば入力をそのまま返します（m_HasCap = false）。面に使われない頂点は切断時の出力から除きます。
template<std::floating_point T>
[[nodiscard]] GeometryResult<ConvexPolyhedronClipResult<T>> ClipConvexPolyhedron(
    const ConvexPolyhedron<T>& polyhedron, const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c);
}

#include "Raven/Geometry/ConvexHull/ConvexClipping.inl"
